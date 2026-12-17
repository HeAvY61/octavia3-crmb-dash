#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * What the log needs from the card and from the raw capture. On the board they are made
 * in src/sd_logger.cpp; tests/test_log_format.cpp gives simulated ones.
 */
namespace sdlog {

enum LogFile : uint8_t { ROWS, EVENTS, FILE_COUNT, RAW = FILE_COUNT, SHOT, CARD_FILES };

enum class LogList : uint8_t { Name, End, Failed };

// What LogWriter asks of the card. Any "false" means a card error, except
// during cleanup (listOpen, removeFile), where an error only stops or skips it.
class LogCard {
public:
    virtual bool mount(bool slow) = 0; // mounts and creates /LOG and /SHOT
    virtual void unmount() = 0;        // also closes any files left open
    virtual bool alive() = 0;          // the mounted card still responds
    virtual bool freeBytes(uint64_t &bytes, uint64_t &total) = 0;
    virtual bool fileBytes(const char *path, uint64_t &bytes) = 0;
    virtual bool highestNumber(uint32_t &number) = 0; // 0 = no LOGnnnnn.csv
    virtual bool exists(const char *path) = 0;
    virtual bool create(LogFile file, const char *path) = 0;
    // Writes and waits until the data and the file size are on the card.
    // Without sync the data may still be in memory; size 0 with sync only syncs.
    virtual bool append(LogFile file, const char *data, size_t size, bool sync) = 0;
    virtual void close(LogFile file) = 0;
    // The names in the folder (/LOG or /SHOT), one by one; only one listing open at
    // a time. A name that does not fit in "size" comes back empty, never truncated.
    virtual bool listOpen(const char *folder) = 0;
    virtual LogList listNext(char *name, size_t size) = 0;
    virtual void listClose() = 0;
    virtual bool removeFile(const char *path) = 0;
    // One file open for reading at a time. read: the bytes received, 0 at the end, -1 = card error.
    virtual bool readOpen(const char *path, uint64_t from) = 0;
    virtual int32_t read(char *out, size_t size) = 0;
    virtual void readClose() = 0;
    // Adds to the end of a small file, made if missing, and waits until it is on the card.
    virtual bool addText(const char *path, const char *text, size_t size) = 0;

protected:
    ~LogCard() = default;
};

// Where the raw capture comes from: the card ring of can_capture.
class RawSource {
public:
    virtual bool wanted() = 0;
    virtual bool empty() = 0;
    virtual bool atInfo() = 0;                        // the next record is INFO
    virtual size_t next(char *out) = 0;               // one line; out: CAPTURE_LINE_SIZE
    virtual void discard() = 0;                       // drops and counts everything
    virtual void lost(uint32_t records) = 0;          // taken with next(), not written

protected:
    ~RawSource() = default;
};

} // namespace sdlog
