#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>

/*
 * CAN capture stream, format version 1 (pc_app/docs/FORMAT_EN.md).
 *
 * Producers: the CAN receive task (received frames, MODE, STAT, TXFAIL) and
 * loop() (sent frames, START, INFO, RTC). Each record gets its sequence number
 * and time in one short critical section and is copied to the USB ring and, while they
 * are on, to the card ring and to the network ring. A full ring drops the new record and
 * counts it; a producer never waits.
 *
 * Consumers: the USB task (UsbWriter, the only user of Serial), the card task (sd_logger)
 * and the live answer of src/net/api.cpp. Text is formatted only there.
 *
 * Security access bytes (services 27/67/29/69) are overwritten before a record
 * is stored, so they are never in the rings, on USB, on the card or in the network.
 *
 * If the card or the network is too slow and its ring is more than half full, identical
 * frames in a row are replaced, only there, by one frame and a REPEAT marker with their
 * number. Nothing is hidden: what is neither written nor counted there is in sd_drop or
 * net_drop.
 *
 * The logic has no Arduino dependency: tests/test_can_capture.cpp.
 */

constexpr size_t CAPTURE_LINE_SIZE = 259; // longest marker line, "\n" and final zero
constexpr size_t CAPTURE_BODY_SIZE = 224; // marker text: "NAME,key=value;..."
constexpr size_t CAPTURE_TEXT_SIZE = 256; // ordinary text line, "\n" and final zero
constexpr uint32_t CAPTURE_RING_CELLS = 16384; // 512 KB for each ring, in PSRAM
constexpr uint32_t CAPTURE_LIVE_CELLS = 4096;  // 128 KB
constexpr size_t CAPTURE_TEXT_BYTES = 16384;

struct CaptureFrame {
    uint32_t id = 0;
    uint8_t length = 0;
    uint8_t mask = 0; // bit i: byte i is written as XX
    bool extended = false;
    bool remote = false;
    bool sent = false;
    uint8_t data[8] = {};
};

uint16_t captureCrc(const char *text, size_t length);
// Both return the length with "\n"; out needs CAPTURE_LINE_SIZE.
size_t formatCaptureFrame(char *out, uint32_t sequence, int64_t timeUs, const CaptureFrame &frame);
size_t formatCaptureMarker(char *out, uint32_t sequence, int64_t timeUs, const char *body);

// Rules of FORMAT.md section 5 for one direction. One instance per producer.
class SecurityMask {
public:
    // Sets frame.mask and clears the hidden bytes.
    void apply(CaptureFrame &frame);

private:
    static constexpr uint8_t EXTENDED_SLOTS = 32;
    bool marked(uint32_t id, bool extended) const;
    void mark(uint32_t id, bool extended, bool on);

    uint32_t standard_[64] = {}; // one bit per 11-bit identifier
    uint32_t extended_[EXTENDED_SLOTS] = {};
    uint8_t extendedCount_ = 0;
    bool extendedFull_ = false; // no slot left: every extended continuation is hidden
};

// One frame, or the head of a marker followed by `length` cells of text.
struct CaptureCell {
    int64_t timeUs;
    uint32_t sequence;
    uint32_t id;    // marker: text length
    uint8_t kind;   // 0 frame, 1 marker
    uint8_t flags;  // 1 sent, 2 extended, 4 remote
    uint8_t length; // marker: number of text cells
    uint8_t mask;
    uint8_t data[8];
};
static_assert(sizeof(CaptureCell) == 32, "Ring memory is planned for 32-byte cells");

// Single consumer; producers are serialized by the caller's lock.
class CaptureRing {
public:
    // capacity must be a power of two.
    void begin(CaptureCell *cells, uint32_t capacity) { cells_ = cells; capacity_ = capacity; }
    bool push(const CaptureCell &head, const char *text);
    // Consumer side. peek() formats the oldest record without removing it; 0 = empty.
    size_t peek(char *out) const;
    bool atMarker(const char *name) const; // the oldest record is this marker
    void pop();
    uint32_t clear(); // returns the number of records removed
    bool empty() const { return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_relaxed); }
    uint8_t maxPercent() const { return maxPercent_; }
    bool halfFull() const { // producer side
        return head_.load(std::memory_order_relaxed) - tail_.load(std::memory_order_acquire) >= capacity_ / 2;
    }

private:
    CaptureCell *cells_ = nullptr;
    uint32_t capacity_ = 0;
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
    std::atomic<uint8_t> maxPercent_{0};
};

// The ring of a reader that can be slow, with the REPEAT rule. It starts with the next INFO
// marker, so that what is read starts with it. All but ring() and wanted(): under the lock.
class CompactRing {
public:
    CompactRing(std::atomic<uint32_t> &dropped, std::atomic<uint32_t> &repeated) : dropped_(dropped), repeated_(repeated) {}
    void want(bool on); // what is already in the ring can still be read
    bool wanted() const { return wanted_; }
    void store(const CaptureCell &head, const char *text);
    CaptureRing &ring() { return ring_; }

private:
    void endRepeat();

    CaptureRing ring_;
    std::atomic<uint32_t> &dropped_, &repeated_;
    std::atomic<bool> wanted_{false};
    bool on_ = false;
    CaptureCell frame_{}; // the last record if it is a frame, and the identical ones after it
    bool frameValid_ = false;
    uint32_t repeats_ = 0, repeatFirst_ = 0, repeatLast_ = 0;
    int64_t repeatTimeUs_ = 0;
};

// Cumulative since power-on, also over driver reinstalls.
struct CaptureCounters {
    std::atomic<uint32_t> received{0};
    std::atomic<uint32_t> sent{0};
    std::atomic<uint32_t> usbDropped{0};
    std::atomic<uint32_t> cardDropped{0};
    std::atomic<uint32_t> cardRepeated{0}; // not written one by one, but counted in REPEAT markers
    std::atomic<uint32_t> liveDropped{0};
    std::atomic<uint32_t> liveRepeated{0};
    std::atomic<uint32_t> textDropped{0};
    std::atomic<uint32_t> driverLost{0}; // these two come from the CAN receive task
    std::atomic<uint32_t> busErrors{0};
};

class CanCapture {
public:
    using Clock = int64_t (*)();

    // Memory and clock come from outside. Call once, before any other use.
    void begin(CaptureCell *usb, CaptureCell *card, uint32_t capacity, char *text, size_t textSize, Clock clock);
    void beginLive(CaptureCell *cells, uint32_t capacity); // without it live stays off
    // Board version: PSRAM rings, esp_timer and the USB task. false: no memory.
    bool beginBoard();

    void received(uint32_t id, bool extended, bool remote, const uint8_t *data, uint8_t length) {
        frame(receivedMask_, false, id, extended, remote, data, length);
    }
    void sent(uint32_t id, bool extended, const uint8_t *data, uint8_t length) {
        frame(sentMask_, true, id, extended, false, data, length);
    }
    void marker(const char *format, ...) __attribute__((format(printf, 2, 3)));
    void stat(); // the STAT marker, from the counters

    // Card copy on or off. It starts with the next INFO marker, so that the file
    // starts with it. What is already in the card ring is still written.
    void setCard(bool on);
    bool cardOn() const { return card_.wanted(); }
    // The same for the network; only its reader calls these. A new start has nothing old.
    void startLive();
    void stopLive();
    bool liveOn() const { return live_.wanted(); }

    // An ordinary text line, from any task. Never waits.
    void text(const char *line);
    size_t nextText(char *out); // USB task; out needs CAPTURE_TEXT_SIZE; 0 = none

    CaptureRing &usb() { return usb_; }
    CaptureRing &card() { return card_.ring(); }
    CaptureRing &live() { return live_.ring(); }
    CaptureCounters counters;

private:
    void frame(SecurityMask &mask, bool sent, uint32_t id, bool extended, bool remote,
               const uint8_t *data, uint8_t length);
    void store(CaptureCell &head, const char *text);

    CaptureRing usb_;
    CompactRing card_{counters.cardDropped, counters.cardRepeated};
    CompactRing live_{counters.liveDropped, counters.liveRepeated};
    bool liveReady_ = false;
    SecurityMask receivedMask_;
    SecurityMask sentMask_;
    Clock clock_ = nullptr;
    uint32_t sequence_ = 0;
    char *text_ = nullptr;
    size_t textSize_ = 0;
    size_t textHead_ = 0, textUsed_ = 0;
};

extern CanCapture canCapture;

// The command SHOT from USB: such a line saves the screen to the card. Those for files are
// in src/usb_files.h; anything else is ignored. Returns true at the end of such a line.
class UsbCommand {
public:
    bool feed(char c);

private:
    uint8_t matched_ = 0; // letters; NO_MATCH until the next line
};
extern std::atomic<bool> usbShotRequest;

// What UsbWriter needs from the serial port. None of the calls may wait.
class CapturePort {
public:
    virtual bool connected() = 0;
    virtual size_t room() = 0;
    virtual size_t write(const char *data, size_t size) = 0;

protected:
    ~CapturePort() = default;
};

// Lines written by others in the room that the capture leaves: src/usb_files.h.
class UsbGuest {
public:
    virtual void feed(char c, uint32_t nowMs) = 0;
    virtual bool poll(CapturePort &port, uint32_t nowMs) = 0;

protected:
    ~UsbGuest() = default;
};
extern std::atomic<UsbGuest *> usbGuest; // set once, from setup()

class UsbWriter {
public:
    static constexpr uint32_t STALL_MS = 2000;
    // Writes whole lines while there is room. After STALL_MS without progress
    // the old records are dropped and counted, so a PC connected later
    // starts with fresh data. Returns true if something was written.
    bool poll(CanCapture &capture, CapturePort &port, uint32_t nowMs);
    // The host took data within the last STALL_MS.
    bool flowing() const { return flowing_; }
    bool connected() const { return connected_; }

private:
    uint32_t progressMs_ = 0;
    std::atomic<bool> flowing_{false};
    std::atomic<bool> connected_{false};
    char batch_[2048];
};

extern UsbWriter usbWriter;

// Replaces Serial in all project code: one call is one whole line, queued for
// the USB task. Serial itself belongs to that task.
struct UsbLog {
    void printf(const char *format, ...) __attribute__((format(printf, 2, 3)));
    void println(const char *line = "") { canCapture.text(line); }
};
extern UsbLog usbLog;
