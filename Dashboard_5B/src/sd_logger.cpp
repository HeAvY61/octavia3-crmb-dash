#include "sd_logger.h"
#include "can_capture.h"

#if DASH_SD_LOG

#include <atomic>
#include <initializer_list>
#include <stdio.h>
#include <string.h>

#include "sd/log_writer.h"

/*
 * Two parts:
 *  - LogWriter, in src/sd/log_writer.h: what is written and when.
 *  - here: SdCard, the task and the queue, only on the board.
 */
using namespace sdlog;

#ifdef ARDUINO

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <dirent.h>
#include <driver/gpio.h>
#include <errno.h>
#include <esp_heap_caps.h>
#include <esp_vfs_fat.h>
#include <fcntl.h>
#include <freertos/idf_additions.h>
#include <new>
#include <sys/stat.h>
#include <type_traits>
#include <unistd.h>
#include <variant>

namespace {

constexpr int8_t PIN_SCK = 12;
constexpr int8_t PIN_MISO = 13;
constexpr int8_t PIN_MOSI = 11;
// Nonexistent pin: pinMode and digitalWrite in core 3.3.12 ignore it.
constexpr uint8_t NO_CS_PIN = 255;
constexpr uint32_t CLOCK_HZ = 10000000;
constexpr uint32_t SLOW_CLOCK_HZ = 4000000;
constexpr const char *MOUNT_POINT = "/sd";

constexpr UBaseType_t QUEUE_LENGTH = 256; // 25 s at the maximum rate of the VCDS events
constexpr size_t BUFFER_BYTES = 64 * 1024; // for each file, in PSRAM
constexpr uint32_t TASK_STACK = 6144;      // FatFs keeps long names on the stack
constexpr UBaseType_t TASK_PRIORITY = 1;
constexpr BaseType_t TASK_CORE = 0;

/*
 * Mounting is done by the SD library, but the files are written directly
 * through POSIX: File::flush() does not tell whether the write succeeded.
 */
class SdCard final : public LogCard {
public:
    bool mount(bool slow) override {
        if (!spiReady_) {
            spiReady_ = spi_.begin(PIN_SCK, PIN_MISO, PIN_MOSI, -1);
            if (!spiReady_) return false;
            // With no card, the line stays high and the commands fail quickly.
            gpio_pullup_en(static_cast<gpio_num_t>(PIN_MISO));
        }
        finishTransfer();
        if (!SD.begin(NO_CS_PIN, spi_, slow ? SLOW_CLOCK_HZ : CLOCK_HZ, MOUNT_POINT, OPEN_FILES)) return false;
        if (SD.mkdir("/LOG")) { // also true if it exists
            SD.mkdir("/SHOT"); // if it fails, only the pictures fail
            return true;
        }
        SD.end();
        return false;
    }
    void unmount() override {
        listClose();
        readClose();
        close(ROWS);
        close(EVENTS);
        close(RAW);
        close(SHOT);
        SD.end();
    }
    bool alive() override { return exists("/LOG"); }
    bool fileBytes(const char *path, uint64_t &bytes) override {
        Path full(path);
        struct stat info;
        if (stat(full.text, &info) != 0) return false;
        bytes = static_cast<uint64_t>(info.st_size);
        return true;
    }
    bool freeBytes(uint64_t &bytes, uint64_t &total) override {
        return esp_vfs_fat_info(MOUNT_POINT, &total, &bytes) == ESP_OK;
    }
    bool highestNumber(uint32_t &number) override {
        number = 0;
        DIR *folder = opendir("/sd/LOG");
        if (folder == nullptr) return false;
        while (const dirent *entry = readdir(folder)) {
            uint32_t found = 0;
            if (parseLogFileNumber(entry->d_name, found) && found > number) number = found;
        }
        closedir(folder);
        return true;
    }
    bool exists(const char *path) override {
        Path full(path);
        struct stat info;
        return stat(full.text, &info) == 0;
    }
    bool create(LogFile file, const char *path) override {
        Path full(path);
        files_[file] = open(full.text, O_WRONLY | O_CREAT | O_EXCL, 0666);
        return files_[file] >= 0;
    }
    bool append(LogFile file, const char *data, size_t size, bool sync) override {
        // The task runs at priority 0 (see logTask), where FreeRTOS gives every second
        // tick of this core to the idle task: the card would work at half speed. The
        // large files are written one priority higher, one block at a time.
        const bool large = file == RAW || file == SHOT;
        const size_t limit = large ? 32 * 1024 : 4096;
        if (large) vTaskPrioritySet(nullptr, TASK_PRIORITY);
        bool good = true;
        while (good && size > 0) {
            const size_t part = size < limit ? size : limit;
            good = write(files_[file], data, part) == static_cast<ssize_t>(part);
            data += part;
            size -= part;
            if (large) vTaskDelay(1); // the idle task feeds the watchdog, also with a very slow card
        }
        // f_sync: the data, the FAT and the size in the folder.
        if (good && sync) good = fsync(files_[file]) == 0;
        if (large) vTaskPrioritySet(nullptr, 0);
        return good;
    }
    void close(LogFile file) override {
        if (files_[file] >= 0) ::close(files_[file]);
        files_[file] = -1;
    }
    bool listOpen(const char *folder) override {
        listClose();
        Path full(folder);
        folder_ = opendir(full.text);
        return folder_ != nullptr;
    }
    LogList listNext(char *name, size_t size) override {
        if (folder_ == nullptr) return LogList::Failed;
        errno = 0;
        const dirent *entry = readdir(folder_);
        if (entry == nullptr) return errno == 0 ? LogList::End : LogList::Failed;
        const size_t length = strlen(entry->d_name);
        if (entry->d_type == DT_DIR || length >= size) name[0] = '\0';
        else memcpy(name, entry->d_name, length + 1);
        return LogList::Name;
    }
    void listClose() override {
        if (folder_ != nullptr) closedir(folder_);
        folder_ = nullptr;
    }
    bool removeFile(const char *path) override {
        Path full(path);
        return unlink(full.text) == 0;
    }
    bool readOpen(const char *path, uint64_t from) override {
        readClose();
        Path full(path);
        reading_ = open(full.text, O_RDONLY);
        return reading_ >= 0 && lseek(reading_, static_cast<off_t>(from), SEEK_SET) == static_cast<off_t>(from);
    }
    int32_t read(char *out, size_t size) override { // raised as in append()
        vTaskPrioritySet(nullptr, TASK_PRIORITY);
        const ssize_t got = ::read(reading_, out, size);
        vTaskDelay(1);
        vTaskPrioritySet(nullptr, 0);
        return static_cast<int32_t>(got);
    }
    void readClose() override {
        if (reading_ >= 0) ::close(reading_);
        reading_ = -1;
    }
    bool addText(const char *path, const char *text, size_t size) override {
        Path full(path);
        const int file = open(full.text, O_WRONLY | O_CREAT | O_APPEND, 0666);
        if (file < 0) return false;
        const bool good = write(file, text, size) == static_cast<ssize_t>(size) && fsync(file) == 0;
        return ::close(file) == 0 && good;
    }

private:
    struct Path {
        explicit Path(const char *path) { snprintf(text, sizeof(text), "%s%s", MOUNT_POINT, path); }
        char text[(LOG_NAME_SIZE > SHOT_NAME_SIZE ? LOG_NAME_SIZE : SHOT_NAME_SIZE) + 4];
    };

    // CS stays low, so it cannot cancel an interrupted transfer (a reset or an error
    // during a write). Finish the block already started (512 bytes and CRC) and the
    // multiple write (0xFD). A card that has just been powered ignores these bytes.
    void finishTransfer() {
        spi_.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
        for (uint16_t i = 0; i < 520; ++i) spi_.transfer(0xFF);
        spi_.transfer(0xFD);
        for (uint8_t i = 0; i < 16; ++i) spi_.transfer(0xFF);
        spi_.endTransaction();
    }

    SPIClass spi_{HSPI}; // SPI3; the flash and PSRAM use SPI0/1, the screen LCD_CAM
    bool spiReady_ = false;
    DIR *folder_ = nullptr;
    int files_[CARD_FILES] = {-1, -1, -1, -1};
    int reading_ = -1;
    static constexpr uint8_t OPEN_FILES = CARD_FILES + 2; // also the one being read and the list of the copied ones
};

struct LogEvent {
    LogTime time;
    char type[LOG_EVENT_TYPE];
    char text[LOG_EVENT_TEXT];
    bool first; // also at the start of every later file
};
struct LogClock {
    LogTime now;
    bool trusted;
};
struct LogWake {}; // only ends the waiting
using LogEntry = std::variant<LogRow, LogEvent, LogClock, LogWake>;
static_assert(std::is_trivially_copyable<LogEntry>::value, "A FreeRTOS queue copies bytes");

class CaptureSource final : public RawSource {
public:
    bool wanted() override { return canCapture.cardOn(); }
    bool empty() override { return canCapture.card().empty(); }
    bool atInfo() override { return canCapture.card().atMarker("INFO,"); }
    size_t next(char *out) override {
        const size_t length = canCapture.card().peek(out);
        if (length > 0) canCapture.card().pop();
        return length;
    }
    void discard() override { canCapture.counters.cardDropped += canCapture.card().clear(); }
    void lost(uint32_t records) override { canCapture.counters.cardDropped += records; }
};

SdCard card;
CaptureSource captureSource;
LogWriter writer;
QueueHandle_t queue = nullptr;
StaticQueue_t queueControl; // internal RAM; the lines are in PSRAM
LogEntry *received = nullptr;

void takeEntry(uint32_t nowMs) {
    if (const LogRow *row = std::get_if<LogRow>(received)) {
        writer.addRow(*row, nowMs);
    } else if (const LogEvent *event = std::get_if<LogEvent>(received)) {
        if (event->first) writer.setFirstEvent(event->time, event->type, event->text, nowMs);
        else writer.addEvent(event->time, event->type, event->text, nowMs);
    } else if (const LogClock *clock = std::get_if<LogClock>(received)) {
        writer.setClock(clock->now, clock->trusted, nowMs);
    }
}

void logTask(void *) {
    for (;;) {
        // At least one tick, also when there is more to write: the idle task feeds the
        // watchdog then.
        const TickType_t wait = writer.hurry() ? 1 : pdMS_TO_TICKS(canCapture.cardOn() ? 50 : 250);
        if (xQueueReceive(queue, received, wait) == pdTRUE) {
            takeEntry(millis());
            for (UBaseType_t i = 1; i < QUEUE_LENGTH && xQueueReceive(queue, received, 0) == pdTRUE; ++i) {
                takeEntry(millis());
            }
        }
        // The SD driver waits for the card in a loop, without pauses; a FAT without
        // FSINFO takes tens of seconds to read. At priority 0 the IDLE task gets
        // time too, otherwise the watchdog (5 s) would restart the board.
        vTaskPrioritySet(nullptr, 0);
        writer.poll(millis());
        vTaskPrioritySet(nullptr, TASK_PRIORITY);
    }
}

bool send(const LogEntry &entry) {
    if (queue == nullptr) return false;
    if (xQueueSend(queue, &entry, 0) == pdTRUE) return true;
    ++writer.dropped;
    return false;
}

} // namespace

bool SdLogger::begin(uint32_t boot) {
    if (queue != nullptr) return true;
    constexpr size_t QUEUE_BYTES = QUEUE_LENGTH * sizeof(LogEntry);
    auto *memory = static_cast<char *>(heap_caps_malloc(QUEUE_BYTES + sizeof(LogEntry) + 2 * BUFFER_BYTES + LogWriter::RAW_CHUNK_BYTES +
                                                        LogWriter::SHOT_CHUNK_BYTES,
                                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (memory == nullptr) return false;
    received = new (memory + QUEUE_BYTES) LogEntry;
    char *lines = memory + QUEUE_BYTES + sizeof(LogEntry);
    writer.begin(card, lines, lines + BUFFER_BYTES, BUFFER_BYTES);
    writer.setRaw(captureSource, lines + 2 * BUFFER_BYTES, boot);
    writer.setShotMemory(lines + 2 * BUFFER_BYTES + LogWriter::RAW_CHUNK_BYTES);
    // Without this memory only the network finds no files.
    auto *blocks = static_cast<char *>(heap_caps_malloc(LogReader::MEMORY_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *copied = static_cast<CopiedList::Entry *>(heap_caps_calloc(CopiedList::ENTRIES, sizeof(CopiedList::Entry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (blocks != nullptr && copied != nullptr) writer.setReader(blocks, copied);
    queue = xQueueCreateStatic(QUEUE_LENGTH, sizeof(LogEntry), reinterpret_cast<uint8_t *>(memory), &queueControl);
    // The stack is in the PSRAM: this task never writes in the flash, and the Wi-Fi needs the internal memory.
    if (xTaskCreatePinnedToCoreWithCaps(logTask, "sd_log", TASK_STACK, nullptr, TASK_PRIORITY, nullptr, TASK_CORE,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS) {
        return true;
    }
    vQueueDelete(queue);
    queue = nullptr;
    writer.status = SdLogStatus::Disabled;
    heap_caps_free(memory);
    return false;
}

bool SdLogger::row(const LogRow &row) { return send(LogEntry(row)); }

namespace {
bool sendEvent(const LogTime &time, const char *type, const char *text, bool first) {
    LogEvent event{};
    event.time = time;
    event.first = first;
    strlcpy(event.type, type == nullptr ? "" : type, sizeof(event.type));
    strlcpy(event.text, text == nullptr ? "" : text, sizeof(event.text));
    return send(LogEntry(event));
}
} // namespace

bool SdLogger::event(const LogTime &time, const char *type, const char *text) { return sendEvent(time, type, text, false); }
bool SdLogger::firstEvent(const LogTime &time, const char *type, const char *text) { return sendEvent(time, type, text, true); }

bool SdLogger::setClock(const LogTime &now, bool trusted) {
    // A lost time update does not matter: another one comes a second later.
    if (queue == nullptr) return false;
    const LogEntry entry(LogClock{now, trusted});
    return xQueueSend(queue, &entry, 0) == pdTRUE;
}

SdLogStatus SdLogger::status() const { return writer.status; }
const char *SdLogger::fileName() const { return writer.name; }
uint32_t SdLogger::linesWritten() const { return writer.written; }
uint32_t SdLogger::linesDropped() const { return writer.dropped; }
uint32_t SdLogger::freeMegabytes() const { return writer.freeMb; }
SdCaptureStatus SdLogger::captureStatus() const { return writer.rawStatus; }
const char *SdLogger::captureFile() const { return writer.rawName; }
uint32_t SdLogger::captureKilobytes() const { return writer.rawKb; }
bool SdLogger::saveShot(const uint16_t *pixels, uint16_t width, uint16_t height, const char *page, const LogTime &time) {
    return queue != nullptr && width <= 1024 && writer.startShot(pixels, width, height, page, time);
}
SdShotStatus SdLogger::shotStatus() const { return writer.shotStatus; }
const char *SdLogger::shotFile() const { return writer.shotName; }
bool SdLogger::countFiles() { return queue != nullptr && writer.startFiles(SdFiles::Logs, nullptr); }
bool SdLogger::deleteFiles(SdFiles kind, const SdFileTotals &confirmed) {
    return queue != nullptr && kind < SdFiles::Count && writer.startFiles(kind, &confirmed);
}
SdFilesStatus SdLogger::filesStatus() const { return writer.filesStatus; }
SdFileTotals SdLogger::fileTotals(SdFiles kind) const { return writer.totals[static_cast<size_t>(kind)]; }
SdDeleteResult SdLogger::deleteResult() const { return writer.deleteResult; }
uint32_t SdLogger::deletedFiles() const { return writer.deleted; }
uint32_t SdLogger::totalMegabytes() const { return writer.totalMb; }
sdlog::LogReader &SdLogger::reader() { return writer.reader; }
void SdLogger::wake() {
    const LogEntry entry{LogWake()};
    if (queue != nullptr) xQueueSend(queue, &entry, 0); // full: the task is not waiting
}

#endif // ARDUINO

#else // DASH_SD_LOG

#include "sd/log_reader.h"

bool SdLogger::begin(uint32_t) { return false; }
bool SdLogger::row(const LogRow &) { return false; }
bool SdLogger::event(const LogTime &, const char *, const char *) { return false; }
bool SdLogger::firstEvent(const LogTime &, const char *, const char *) { return false; }
bool SdLogger::setClock(const LogTime &, bool) { return false; }
SdLogStatus SdLogger::status() const { return SdLogStatus::Disabled; }
const char *SdLogger::fileName() const { return "-"; }
uint32_t SdLogger::linesWritten() const { return 0; }
uint32_t SdLogger::linesDropped() const { return 0; }
uint32_t SdLogger::freeMegabytes() const { return 0; }
SdCaptureStatus SdLogger::captureStatus() const { return SdCaptureStatus::Off; }
const char *SdLogger::captureFile() const { return "-"; }
uint32_t SdLogger::captureKilobytes() const { return 0; }
bool SdLogger::saveShot(const uint16_t *, uint16_t, uint16_t, const char *, const LogTime &) { return false; }
SdShotStatus SdLogger::shotStatus() const { return SdShotStatus::None; }
const char *SdLogger::shotFile() const { return "-"; }
bool SdLogger::countFiles() { return false; }
bool SdLogger::deleteFiles(SdFiles, const SdFileTotals &) { return false; }
SdFilesStatus SdLogger::filesStatus() const { return SdFilesStatus::Unknown; }
SdFileTotals SdLogger::fileTotals(SdFiles) const { return SdFileTotals(); }
SdDeleteResult SdLogger::deleteResult() const { return SdDeleteResult::None; }
uint32_t SdLogger::deletedFiles() const { return 0; }
uint32_t SdLogger::totalMegabytes() const { return 0; }
sdlog::LogReader &SdLogger::reader() {
    static sdlog::LogReader none; // without memory: it refuses every request
    return none;
}
void SdLogger::wake() {}

#endif

SdLogger sdLogger;
