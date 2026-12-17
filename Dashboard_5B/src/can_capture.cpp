#include "can_capture.h"

#include <initializer_list>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/idf_additions.h>
namespace {
portMUX_TYPE captureMux = portMUX_INITIALIZER_UNLOCKED;
struct CaptureLock {
    CaptureLock() { portENTER_CRITICAL(&captureMux); }
    ~CaptureLock() { portEXIT_CRITICAL(&captureMux); }
};
} // namespace
#else
#include <mutex>
namespace {
std::mutex captureMutex;
struct CaptureLock {
    CaptureLock() { captureMutex.lock(); }
    ~CaptureLock() { captureMutex.unlock(); }
};
} // namespace
#endif

CanCapture canCapture;
UsbWriter usbWriter;
UsbLog usbLog;

namespace {

constexpr uint8_t KIND_FRAME = 0, KIND_MARKER = 1;
constexpr uint8_t FLAG_SENT = 1, FLAG_EXTENDED = 2, FLAG_REMOTE = 4;
constexpr char HEX_DIGITS[] = "0123456789ABCDEF";

// CRC-16/CCITT-FALSE, one step for each byte: every record is formatted twice.
struct CrcTable {
    uint16_t value[256];
    constexpr CrcTable() : value() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t crc = i << 8;
            for (uint8_t bit = 0; bit < 8; ++bit) crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
            value[i] = static_cast<uint16_t>(crc);
        }
    }
};
constexpr CrcTable CRC_TABLE;

size_t putHex(char *out, uint64_t value) {
    char digits[16];
    size_t count = 0;
    do { digits[count++] = HEX_DIGITS[value & 15]; value >>= 4; } while (value != 0);
    for (size_t i = 0; i < count; ++i) out[i] = digits[count - 1 - i];
    return count;
}

size_t putStart(char *out, char kind, uint32_t sequence, int64_t timeUs) {
    size_t n = 0;
    out[n++] = '$';
    out[n++] = kind;
    out[n++] = ',';
    n += putHex(out + n, sequence);
    out[n++] = ',';
    n += putHex(out + n, static_cast<uint64_t>(timeUs));
    out[n++] = ',';
    return n;
}

size_t putEnd(char *out, size_t n) {
    const uint16_t crc = captureCrc(out + 1, n - 1);
    out[n++] = '*';
    for (int shift = 12; shift >= 0; shift -= 4) out[n++] = HEX_DIGITS[crc >> shift & 15];
    out[n++] = '\n';
    out[n] = '\0';
    return n;
}

bool securityService(uint8_t service) {
    return service == 0x27 || service == 0x67 || service == 0x29 || service == 0x69;
}

} // namespace

uint16_t captureCrc(const char *text, size_t length) {
    uint16_t crc = 0xFFFF;
    while (length-- > 0)
        crc = static_cast<uint16_t>(crc << 8 ^ CRC_TABLE.value[(crc >> 8 ^ static_cast<uint8_t>(*text++)) & 255]);
    return crc;
}

size_t formatCaptureFrame(char *out, uint32_t sequence, int64_t timeUs, const CaptureFrame &frame) {
    size_t n = putStart(out, 'F', sequence, timeUs);
    out[n++] = frame.sent ? 'T' : 'R';
    if (frame.remote) out[n++] = 'r';
    out[n++] = ',';
    for (int shift = frame.extended ? 28 : 8; shift >= 0; shift -= 4) out[n++] = HEX_DIGITS[frame.id >> shift & 15];
    out[n++] = ',';
    const uint8_t length = frame.length < 8 ? frame.length : 8;
    out[n++] = static_cast<char>('0' + length);
    out[n++] = ',';
    for (uint8_t i = 0; i < length && !frame.remote; ++i) {
        const bool hidden = (frame.mask >> i & 1) != 0;
        out[n++] = hidden ? 'X' : HEX_DIGITS[frame.data[i] >> 4];
        out[n++] = hidden ? 'X' : HEX_DIGITS[frame.data[i] & 15];
    }
    return putEnd(out, n);
}

size_t formatCaptureMarker(char *out, uint32_t sequence, int64_t timeUs, const char *body) {
    const size_t n = putStart(out, 'M', sequence, timeUs);
    size_t length = strlen(body);
    if (length > CAPTURE_BODY_SIZE - 1) length = CAPTURE_BODY_SIZE - 1;
    memcpy(out + n, body, length);
    return putEnd(out, n + length);
}

// ---- Security bytes --------------------------------------------------------

bool SecurityMask::marked(uint32_t id, bool extended) const {
    if (!extended) return (standard_[(id & 0x7FF) >> 5] >> (id & 31) & 1) != 0;
    if (extendedFull_) return true;
    for (uint8_t i = 0; i < extendedCount_; ++i) if (extended_[i] == id) return true;
    return false;
}

void SecurityMask::mark(uint32_t id, bool extended, bool on) {
    if (!extended) {
        const uint32_t bit = static_cast<uint32_t>(1) << (id & 31);
        uint32_t &word = standard_[(id & 0x7FF) >> 5];
        word = on ? word | bit : word & ~bit;
        return;
    }
    for (uint8_t i = 0; i < extendedCount_; ++i) {
        if (extended_[i] != id) continue;
        if (!on) extended_[i] = extended_[--extendedCount_];
        return;
    }
    if (!on) return;
    if (extendedCount_ < EXTENDED_SLOTS) extended_[extendedCount_++] = id;
    else extendedFull_ = true; // hiding too much is safe, forgetting a mark is not
}

void SecurityMask::apply(CaptureFrame &frame) {
    frame.mask = 0;
    if (frame.remote || frame.length == 0) return;
    uint8_t first = 8;
    switch (frame.data[0] >> 4) {
        case 0:
            mark(frame.id, frame.extended, false);
            if (frame.length > 1 && securityService(frame.data[1])) first = 3;
            break;
        case 1: {
            const bool secret = frame.length > 2 && securityService(frame.data[2]);
            // V13.9: the answers that hold the VIN, 49 02 and 62 F190, whoever asked.
            const bool vin = frame.length > 4 && ((frame.data[2] == 0x49 && frame.data[3] == 0x02) ||
                                                  (frame.data[2] == 0x62 && frame.data[3] == 0xF1 && frame.data[4] == 0x90));
            mark(frame.id, frame.extended, secret || vin);
            if (secret) first = 4;
            else if (vin) first = 5;
            break;
        }
        case 2:
            if (marked(frame.id, frame.extended)) first = 1;
            break;
        default: break;
    }
    for (uint8_t i = first; i < frame.length && i < 8; ++i) {
        frame.mask = static_cast<uint8_t>(frame.mask | 1u << i);
        frame.data[i] = 0;
    }
}

// ---- Ring --------------------------------------------------------------------

bool CaptureRing::push(const CaptureCell &head, const char *text) {
    const uint32_t count = 1u + (head.kind == KIND_MARKER ? head.length : 0u);
    const uint32_t at = head_.load(std::memory_order_relaxed);
    const uint32_t used = at - tail_.load(std::memory_order_acquire);
    if (capacity_ - used < count) {
        maxPercent_ = 100;
        return false;
    }
    cells_[at & (capacity_ - 1)] = head;
    for (uint32_t i = 1; i < count; ++i)
        memcpy(&cells_[(at + i) & (capacity_ - 1)], text + (i - 1) * sizeof(CaptureCell), sizeof(CaptureCell));
    head_.store(at + count, std::memory_order_release);
    const uint8_t percent = static_cast<uint8_t>(static_cast<uint64_t>(used + count) * 100 / capacity_);
    if (percent > maxPercent_) maxPercent_ = percent;
    return true;
}

size_t CaptureRing::peek(char *out) const {
    if (empty()) return 0;
    const uint32_t at = tail_.load(std::memory_order_relaxed);
    const CaptureCell &cell = cells_[at & (capacity_ - 1)];
    if (cell.kind == KIND_MARKER) {
        char body[CAPTURE_BODY_SIZE + sizeof(CaptureCell)];
        for (uint32_t i = 0; i < cell.length; ++i)
            memcpy(body + i * sizeof(CaptureCell), &cells_[(at + 1 + i) & (capacity_ - 1)], sizeof(CaptureCell));
        body[cell.id] = '\0';
        return formatCaptureMarker(out, cell.sequence, cell.timeUs, body);
    }
    CaptureFrame frame;
    frame.id = cell.id;
    frame.length = cell.length;
    frame.mask = cell.mask;
    frame.sent = (cell.flags & FLAG_SENT) != 0;
    frame.extended = (cell.flags & FLAG_EXTENDED) != 0;
    frame.remote = (cell.flags & FLAG_REMOTE) != 0;
    memcpy(frame.data, cell.data, sizeof(frame.data));
    return formatCaptureFrame(out, cell.sequence, cell.timeUs, frame);
}

bool CaptureRing::atMarker(const char *name) const {
    if (empty()) return false;
    const uint32_t at = tail_.load(std::memory_order_relaxed);
    const size_t length = strlen(name); // at most 16, so it fits in the first text cell
    return cells_[at & (capacity_ - 1)].kind == KIND_MARKER &&
           memcmp(&cells_[(at + 1) & (capacity_ - 1)], name, length) == 0;
}

void CaptureRing::pop() {
    if (empty()) return;
    const uint32_t at = tail_.load(std::memory_order_relaxed);
    const CaptureCell &cell = cells_[at & (capacity_ - 1)];
    tail_.store(at + 1 + (cell.kind == KIND_MARKER ? cell.length : 0), std::memory_order_release);
}

uint32_t CaptureRing::clear() {
    uint32_t removed = 0;
    const uint32_t end = head_.load(std::memory_order_acquire); // what arrives meanwhile stays
    while (tail_.load(std::memory_order_relaxed) != end) { pop(); ++removed; }
    return removed;
}

// ---- The copy for a slow reader ----------------------------------------------

void CompactRing::want(bool on) {
    if (!on) {
        endRepeat();
        frameValid_ = false;
        on_ = false;
    }
    wanted_ = on;
}

void CompactRing::store(const CaptureCell &head, const char *text) {
    if (!wanted_) return;
    if (!on_ && text != nullptr && strncmp(text, "INFO,", 5) == 0) on_ = true;
    if (!on_) return;
    // Masked bytes look the same even when they were not, so such frames are kept.
    const bool same = frameValid_ && head.kind == KIND_FRAME && head.mask == 0 && frame_.mask == 0 &&
                      head.id == frame_.id && head.flags == frame_.flags && head.length == frame_.length &&
                      memcmp(head.data, frame_.data, sizeof(head.data)) == 0;
    if (same && (repeats_ > 0 || ring_.halfFull())) {
        if (repeats_++ == 0) repeatFirst_ = head.sequence;
        repeatLast_ = head.sequence;
        repeatTimeUs_ = head.timeUs;
        return;
    }
    endRepeat();
    const bool stored = ring_.push(head, text);
    if (!stored) ++dropped_;
    frameValid_ = stored && head.kind == KIND_FRAME;
    if (frameValid_) frame_ = head;
}

// The marker takes the number and the time of the last frame it stands for, so the
// numbers in the file still grow and the USB stream is not affected.
// No printf here: interrupts are off.
void CompactRing::endRepeat() {
    if (repeats_ == 0) return;
    char body[2 * sizeof(CaptureCell)] = "REPEAT,n=";
    size_t size = strlen(body);
    const auto decimal = [&](uint32_t value) {
        char digits[10];
        size_t count = 0;
        do { digits[count++] = static_cast<char>('0' + value % 10); value /= 10; } while (value != 0);
        while (count > 0) body[size++] = digits[--count];
    };
    decimal(repeats_);
    memcpy(body + size, ";from=", 6);
    size += 6;
    decimal(repeatFirst_);
    CaptureCell cell{};
    cell.kind = KIND_MARKER;
    cell.sequence = repeatLast_;
    cell.timeUs = repeatTimeUs_;
    cell.id = static_cast<uint32_t>(size);
    cell.length = static_cast<uint8_t>((size + sizeof(CaptureCell) - 1) / sizeof(CaptureCell));
    if (ring_.push(cell, body)) repeated_ += repeats_;
    else dropped_ += repeats_;
    repeats_ = 0;
    frameValid_ = false;
}

// ---- Producers ---------------------------------------------------------------

void CanCapture::begin(CaptureCell *usb, CaptureCell *card, uint32_t capacity, char *text, size_t textSize, Clock clock) {
    usb_.begin(usb, capacity);
    card_.ring().begin(card, capacity);
    text_ = text;
    textSize_ = textSize;
    clock_ = clock;
}

void CanCapture::beginLive(CaptureCell *cells, uint32_t capacity) {
    live_.ring().begin(cells, capacity);
    liveReady_ = true;
}

void CanCapture::store(CaptureCell &head, const char *text) {
    if (clock_ == nullptr) return;
    CaptureLock lock;
    head.sequence = sequence_++;
    head.timeUs = clock_();
    if (!usb_.push(head, text)) ++counters.usbDropped;
    card_.store(head, text);
    live_.store(head, text);
}

void CanCapture::setCard(bool on) {
    CaptureLock lock;
    card_.want(on);
}

void CanCapture::startLive() {
    if (!liveReady_) return;
    live_.ring().clear();
    CaptureLock lock;
    live_.want(true);
}

void CanCapture::stopLive() {
    CaptureLock lock;
    live_.want(false);
}

void CanCapture::frame(SecurityMask &mask, bool sent, uint32_t id, bool extended, bool remote,
                       const uint8_t *data, uint8_t length) {
    CaptureFrame frame;
    frame.id = id;
    frame.length = length < 8 ? length : 8;
    frame.extended = extended;
    frame.remote = remote;
    if (!remote && data != nullptr) memcpy(frame.data, data, frame.length);
    mask.apply(frame);
    CaptureCell cell{};
    cell.kind = KIND_FRAME;
    cell.id = id;
    cell.length = frame.length;
    cell.mask = frame.mask;
    cell.flags = static_cast<uint8_t>((sent ? FLAG_SENT : 0) | (extended ? FLAG_EXTENDED : 0) | (remote ? FLAG_REMOTE : 0));
    memcpy(cell.data, frame.data, sizeof(cell.data));
    ++(sent ? counters.sent : counters.received);
    store(cell, nullptr);
}

void CanCapture::marker(const char *format, ...) {
    char body[CAPTURE_BODY_SIZE + sizeof(CaptureCell)] = "";
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(body, CAPTURE_BODY_SIZE, format, arguments);
    va_end(arguments);
    CaptureCell cell{};
    cell.kind = KIND_MARKER;
    cell.id = static_cast<uint32_t>(strlen(body));
    cell.length = static_cast<uint8_t>((cell.id + sizeof(CaptureCell) - 1) / sizeof(CaptureCell));
    store(cell, body);
}

void CanCapture::stat() {
    const auto n = [](const std::atomic<uint32_t> &value) { return static_cast<unsigned long>(value.load()); };
    marker("STAT,rx=%lu;tx=%lu;twai_lost=%lu;usb_drop=%lu;sd_drop=%lu;bus_err=%lu;usb_max=%u;sd_max=%u;txt_drop=%lu;sd_rep=%lu;net_drop=%lu;net_rep=%lu",
           n(counters.received), n(counters.sent), n(counters.driverLost), n(counters.usbDropped),
           n(counters.cardDropped), n(counters.busErrors), static_cast<unsigned>(usb_.maxPercent()),
           static_cast<unsigned>(card_.ring().maxPercent()), n(counters.textDropped), n(counters.cardRepeated),
           n(counters.liveDropped), n(counters.liveRepeated));
}

// ---- Text lines --------------------------------------------------------------

void CanCapture::text(const char *line) {
    char clean[CAPTURE_TEXT_SIZE];
    size_t length = 0, end = strlen(line);
    while (end > 0 && (line[end - 1] == '\n' || line[end - 1] == '\r')) --end; // added back below
    for (size_t i = 0; i < end && length < sizeof(clean) - 2; ++i)
        clean[length++] = line[i] == '\n' || line[i] == '\r' ? ' ' : line[i];
    clean[length] = '\0';
    // Text must not look like a record or like a line written by the PC.
    for (const char *mark : {"$F,", "$M,", "$L,"})
        for (char *at = strstr(clean, mark); at != nullptr; at = strstr(at, mark)) *at = '_';
    if (strncmp(clean, "#PC,", 4) == 0) clean[0] = '_';
    clean[length++] = '\n';

    CaptureLock lock;
    if (textSize_ - textUsed_ < length) {
        ++counters.textDropped;
        return;
    }
    for (size_t i = 0; i < length; ++i) text_[(textHead_ + textUsed_ + i) % textSize_] = clean[i];
    textUsed_ += length;
}

size_t CanCapture::nextText(char *out) {
    CaptureLock lock;
    size_t length = 0;
    while (length < textUsed_) {
        const char c = text_[(textHead_ + length) % textSize_];
        out[length++] = c;
        if (c == '\n') break;
    }
    if (length > 0) {
        textHead_ = (textHead_ + length) % textSize_;
        textUsed_ -= length;
    }
    out[length] = '\0';
    return length;
}

void UsbLog::printf(const char *format, ...) {
    char line[CAPTURE_TEXT_SIZE];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    canCapture.text(line);
}

// ---- USB ---------------------------------------------------------------------

std::atomic<bool> usbShotRequest{false};
std::atomic<UsbGuest *> usbGuest{nullptr};

bool UsbCommand::feed(char c) {
    constexpr char COMMAND[] = "SHOT";
    constexpr uint8_t LETTERS = sizeof(COMMAND) - 1, NO_MATCH = 0xFF;
    if (c == '\n' || c == '\r') {
        const bool complete = matched_ == LETTERS;
        matched_ = 0;
        return complete;
    }
    matched_ = matched_ < LETTERS && c == COMMAND[matched_] ? static_cast<uint8_t>(matched_ + 1) : NO_MATCH;
    return false;
}

bool UsbWriter::poll(CanCapture &capture, CapturePort &port, uint32_t nowMs) {
    const bool isConnected = port.connected();
    connected_ = isConnected;
    if (isConnected) {
        const size_t room = port.room();
        const size_t limit = room < sizeof(batch_) ? room : sizeof(batch_);
        size_t size = 0;
        uint32_t texts = 0, records = 0;
        while (limit >= size + CAPTURE_TEXT_SIZE) {
            const size_t length = capture.nextText(batch_ + size);
            if (length == 0) break;
            size += length;
            ++texts;
        }
        while (limit >= size + CAPTURE_LINE_SIZE) {
            const size_t length = capture.usb().peek(batch_ + size);
            if (length == 0) break;
            capture.usb().pop();
            size += length;
            ++records;
        }
        if (size > 0) {
            const size_t written = port.write(batch_, size);
            if (written < size) {
                // Should not happen: the room was checked and nobody else writes.
                uint32_t whole = 0;
                for (size_t i = 0; i < written; ++i) if (batch_[i] == '\n') ++whole;
                capture.counters.usbDropped += records - (whole > texts ? whole - texts : 0);
            }
            if (written > 0) {
                progressMs_ = nowMs;
                flowing_ = true;
                return true;
            }
        } else if (capture.usb().empty()) {
            progressMs_ = nowMs; // nothing to send is not a stall
            return false;
        }
    }
    if (static_cast<uint32_t>(nowMs - progressMs_) >= STALL_MS) {
        capture.counters.usbDropped += capture.usb().clear();
        progressMs_ = nowMs;
        flowing_ = false;
    }
    return false;
}

#ifdef ARDUINO

namespace {

constexpr size_t USB_BUFFER_BYTES = 4096;
constexpr uint32_t USB_STACK = 4096;
constexpr UBaseType_t USB_PRIORITY = 2; // over the card task, under the CAN task
constexpr BaseType_t USB_CORE = 0;      // CPU1 belongs to LVGL and the RGB screen

class SerialPort final : public CapturePort {
public:
    bool connected() override { return static_cast<bool>(Serial); }
    size_t room() override {
        const int room = Serial.availableForWrite();
        return room > 0 ? static_cast<size_t>(room) : 0;
    }
    size_t write(const char *data, size_t size) override {
        return Serial.write(reinterpret_cast<const uint8_t *>(data), size);
    }
};

void usbTask(void *) {
    // Opened here, so the interrupt of the USB port stays on this core.
    Serial.setTxBufferSize(USB_BUFFER_BYTES);
    Serial.setTxTimeoutMs(0); // never wait for the host
    Serial.begin(115200);
    static SerialPort port;
    UsbCommand command;
    for (;;) {
        UsbGuest *const guest = usbGuest;
        for (uint8_t i = 0; i < 64 && Serial.available() > 0; ++i) {
            const char c = static_cast<char>(Serial.read());
            if (command.feed(c)) usbShotRequest = true;
            if (guest != nullptr) guest->feed(c, millis());
        }
        bool wrote = usbWriter.poll(canCapture, port, millis());
        if (guest != nullptr && guest->poll(port, millis())) wrote = true;
        vTaskDelay(pdMS_TO_TICKS(wrote ? 1 : 4));
    }
}

} // namespace

bool CanCapture::beginBoard() {
    constexpr size_t RING_BYTES = CAPTURE_RING_CELLS * sizeof(CaptureCell), LIVE_BYTES = CAPTURE_LIVE_CELLS * sizeof(CaptureCell);
    auto *memory = static_cast<char *>(heap_caps_aligned_alloc(32, 2 * RING_BYTES + LIVE_BYTES + CAPTURE_TEXT_BYTES,
                                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (memory == nullptr) return false;
    begin(reinterpret_cast<CaptureCell *>(memory), reinterpret_cast<CaptureCell *>(memory + RING_BYTES),
          CAPTURE_RING_CELLS, memory + 2 * RING_BYTES + LIVE_BYTES, CAPTURE_TEXT_BYTES, esp_timer_get_time);
    beginLive(reinterpret_cast<CaptureCell *>(memory + 2 * RING_BYTES), CAPTURE_LIVE_CELLS);
    // The stack is in the PSRAM: this task never writes in the flash, and the Wi-Fi needs the internal memory.
    return xTaskCreatePinnedToCoreWithCaps(usbTask, "usb_out", USB_STACK, nullptr, USB_PRIORITY, nullptr, USB_CORE,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

#endif
