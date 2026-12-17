#pragma once

#include <atomic>
#include <stdio.h>
#include <string.h>

#include "../log_format.h"
#include "../screen_shot.h"
#include "../sd_logger.h"
#include "copied_list.h"
#include "log_card.h"

/*
 * What the network or the USB cable asks of the card. Only the card task touches the card: the other leaves
 * one request here and takes the answer in two blocks of memory, in turn. The card task fills a
 * free block at each of its turns, between its own writes.
 *
 * Only names this program writes are accepted, only from /LOG and /SHOT.
 * No Arduino dependency: tests/test_log_reader.cpp.
 */
namespace sdlog {

enum class ReadWant : uint8_t { List, File, Copied };
enum class ReadEnd : uint8_t { Done, NotFound, Busy, Size, Card };
enum class ReadNext : uint8_t { Wait, Block, End };

// One of our files, by its full path or by "LOG/name", "SHOT/name".
struct KnownFile {
    SdFiles kind = SdFiles::Count;
    LogFileInfo info; // only for logs
    const char *word = ""; // for the PC
};
inline bool knownFile(const char *path, KnownFile &file) {
    if (*path == '/') ++path;
    if (strncmp(path, "SHOT/", 5) == 0) {
        if (!isShotFileName(path + 5)) return false;
        file.kind = SdFiles::Shots;
        file.word = "shot";
        return true;
    }
    if (strncmp(path, "LOG/", 4) != 0) return false;
    if (parseLogFileName(path + 4, file.info)) {
        file.kind = SdFiles::Logs;
        file.word = file.info.events ? "events" : "log";
        return true;
    }
    if (!isCaptureFileName(path + 4)) return false;
    file.kind = SdFiles::Captures;
    file.word = "capture";
    return true;
}

class LogReader {
public:
    static constexpr size_t BLOCK_BYTES = 16384;
    static constexpr size_t MEMORY_BYTES = 2 * BLOCK_BYTES;

    // The other parts of the card task.
    class Owner {
    public:
        virtual bool inUse(const char *path, const KnownFile &file) = 0; // being written
        virtual bool takeList() = 0; // false: another listing is open
        virtual void leaveList() = 0;
        virtual CopiedList &copiedList() = 0;

    protected:
        ~Owner() = default;
    };

    void begin(char *memory) { memory_ = memory; }

    // One asks at a time: the network or the USB cable (src/usb_files.h).
    bool claim() { return !claimed_.exchange(true); }
    void leave() { claimed_ = false; }
    bool claimed() const { return claimed_; }

    // ---- The network task. false: the one before has not ended yet.
    // number: File: the first byte; Copied: the size the PC has.
    bool ask(ReadWant want, const char *name, uint64_t number);
    ReadNext next(const char *&data, size_t &size);
    void release(); // the block given by next()
    ReadEnd ended() const { return end_; }
    void close(); // at any moment; also after the end

    // ---- The card task.
    bool hungry() const; // there is something to do now
    bool uses(const char *path) const { return step_ == Step::File && strcmp(path, path_) == 0; }
    // false: the card has failed.
    bool poll(LogCard &card, Owner &owner);
    // Ends what is going on: the card is gone, or the files are about to be deleted.
    void stop(LogCard &card, Owner &owner, ReadEnd why);

private:
    enum class State : uint8_t { Idle, Asked, Working, Ended };
    enum class Step : uint8_t { None, List, File };

    bool active() const { const State now = state_; return now == State::Asked || now == State::Working; }
    void finish(LogCard &card, Owner &owner, ReadEnd why);
    bool start(LogCard &card, Owner &owner);
    bool listStep(LogCard &card, Owner &owner);
    void put(const char *text, size_t size);
    char *block() { return memory_ + (filling_ % 2) * BLOCK_BYTES; }
    void give(); // the block being filled is ready

    char *memory_ = nullptr;
    std::atomic<bool> claimed_{false};
    std::atomic<State> state_{State::Idle};
    std::atomic<bool> cancel_{false};
    std::atomic<uint32_t> ready_[2] = {{0}, {0}}; // bytes in the block; 0 = free
    ReadEnd end_ = ReadEnd::Done;
    // The request.
    ReadWant want_ = ReadWant::List;
    char path_[SHOT_NAME_SIZE + 2] = "";
    uint64_t number_ = 0;
    uint32_t taken_ = 0; // blocks, the network task
    // The card task.
    Step step_ = Step::None;
    uint32_t filling_ = 0;
    size_t size_ = 0;
    bool open_ = false, shots_ = false, first_ = true; // the listing
};

// ---- The network task --------------------------------------------------------

inline bool LogReader::ask(ReadWant want, const char *name, uint64_t number) {
    if (memory_ == nullptr) return false;
    State now = state_;
    if (now == State::Ended && cancel_) now = State::Idle; // ended just when it was given up
    if (now != State::Idle) return false;
    cancel_ = false;
    end_ = ReadEnd::Done;
    want_ = want;
    snprintf(path_, sizeof(path_), "/%s", name);
    number_ = number;
    ready_[0] = ready_[1] = 0;
    taken_ = 0;
    state_ = State::Asked;
    return true;
}

inline ReadNext LogReader::next(const char *&data, size_t &size) {
    const bool ended = state_ == State::Ended; // before the block: nothing comes after the end
    size = ready_[taken_ % 2];
    data = memory_ + (taken_ % 2) * BLOCK_BYTES;
    return size > 0 ? ReadNext::Block : ended ? ReadNext::End : ReadNext::Wait;
}

inline void LogReader::release() {
    ready_[taken_ % 2] = 0;
    ++taken_;
}

inline void LogReader::close() {
    cancel_ = true;
    if (state_ == State::Ended) state_ = State::Idle;
}

// ---- The card task -----------------------------------------------------------

inline bool LogReader::hungry() const {
    const State now = state_;
    return now == State::Asked || (now == State::Working && (cancel_ || ready_[filling_ % 2] == 0));
}

inline void LogReader::give() {
    if (size_ == 0) return;
    ready_[filling_ % 2] = static_cast<uint32_t>(size_);
    ++filling_;
    size_ = 0;
}

inline void LogReader::finish(LogCard &card, Owner &owner, ReadEnd why) {
    if (step_ == Step::File) card.readClose();
    if (step_ == Step::List) {
        if (open_) card.listClose();
        open_ = false;
        owner.leaveList();
    }
    step_ = Step::None;
    end_ = why;
    state_ = cancel_ ? State::Idle : State::Ended;
}

inline void LogReader::stop(LogCard &card, Owner &owner, ReadEnd why) {
    if (active()) finish(card, owner, why);
}

inline void LogReader::put(const char *text, size_t size) {
    memcpy(block() + size_, text, size);
    size_ += size;
}

// The first turn of a request.
inline bool LogReader::start(LogCard &card, Owner &owner) {
    KnownFile file;
    if (want_ == ReadWant::List) {
        if (!owner.takeList()) return true; // at one of the next turns
        step_ = Step::List;
        filling_ = 0;
        size_ = 0;
        shots_ = false;
        first_ = true;
        put("{\"files\":[", 10);
        state_ = State::Working;
        return open_ = card.listOpen("/LOG");
    }
    uint64_t bytes = 0;
    state_ = State::Working;
    if (!knownFile(path_, file) || !card.fileBytes(path_, bytes)) {
        finish(card, owner, ReadEnd::NotFound);
        return true;
    }
    if (want_ == ReadWant::File && owner.inUse(path_, file)) {
        finish(card, owner, ReadEnd::Busy);
        return true;
    }
    if (want_ == ReadWant::Copied) {
        if (bytes != number_) {
            finish(card, owner, ReadEnd::Size);
            return true;
        }
        if (!owner.copiedList().has(path_ + 1, bytes)) {
            char line[CopiedList::LINE_SIZE];
            const int size = snprintf(line, sizeof(line), "%s %llu\n", path_ + 1, static_cast<unsigned long long>(bytes));
            if (!card.addText(COPIED_PATH, line, static_cast<size_t>(size))) return false;
            owner.copiedList().add(path_ + 1, bytes);
        }
        finish(card, owner, ReadEnd::Done);
        return true;
    }
    if (number_ > bytes) {
        finish(card, owner, ReadEnd::Size);
        return true;
    }
    if (!card.readOpen(path_, number_)) return false;
    step_ = Step::File;
    filling_ = 0;
    size_ = 0;
    return true;
}

inline bool LogReader::poll(LogCard &card, Owner &owner) {
    if (!active()) return true;
    if (cancel_) {
        finish(card, owner, ReadEnd::Done);
        return true;
    }
    if (state_ == State::Asked && !start(card, owner)) return false;
    if (step_ == Step::None || ready_[filling_ % 2] != 0) return true;
    if (step_ == Step::List) return listStep(card, owner);
    const int32_t got = card.read(block(), BLOCK_BYTES);
    if (got < 0) return false;
    size_ = static_cast<size_t>(got);
    give();
    if (got == 0) finish(card, owner, ReadEnd::Done);
    return true;
}

inline bool LogReader::listStep(LogCard &card, Owner &owner) {
    constexpr uint8_t SIZES = 8; // each one is a search in the folder
    constexpr uint8_t NAMES = 32;
    for (uint8_t i = 0, sizes = 0; i < NAMES && sizes < SIZES; ++i) {
        char name[SHOT_NAME_SIZE], path[SHOT_NAME_SIZE + 6];
        const LogList got = card.listNext(name, sizeof(name));
        if (got == LogList::Failed) return false;
        if (got == LogList::End) {
            card.listClose();
            open_ = !shots_ && card.listOpen("/SHOT"); // without it there are simply no pictures
            if (open_) {
                shots_ = true;
                return true;
            }
            put("]}", 2);
            give();
            finish(card, owner, ReadEnd::Done);
            return true;
        }
        KnownFile file;
        uint64_t bytes = 0;
        snprintf(path, sizeof(path), "%s/%s", shots_ ? "/SHOT" : "/LOG", name);
        if (!knownFile(path, file)) continue;
        ++sizes;
        if (!card.fileBytes(path, bytes)) continue; // deleted meanwhile
        char text[160];
        const int size = snprintf(text, sizeof(text), "%s{\"name\":\"%s\",\"kind\":\"%s\",\"bytes\":%llu,\"busy\":%s,\"copied\":%s}",
                                  first_ ? "" : ",", path + 1, file.word, static_cast<unsigned long long>(bytes),
                                  owner.inUse(path, file) ? "true" : "false",
                                  owner.copiedList().has(path + 1, bytes) ? "true" : "false");
        first_ = false;
        put(text, static_cast<size_t>(size));
        if (size_ + sizeof(text) + 2 > BLOCK_BYTES) { // room for the next one and for the end
            give();
            return true;
        }
    }
    return true;
}

} // namespace sdlog
