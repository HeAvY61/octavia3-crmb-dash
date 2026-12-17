#pragma once

#include <stdint.h>
#include <string.h>

#include "../screen_shot.h"

/*
 * Which files of the card are already on the PC: the text file /LOG/COPIED.TXT, one line for each
 * copy, "LOG/20261216_115000.csv 123456". A file counts as copied only while its size stays the
 * same: a name like LOG00007.csv can come again on an empty card, and a log can still grow.
 *
 * The file only grows; in memory are its last ENTRIES lines. Without it nothing counts as copied,
 * so nothing is deleted by itself. No Arduino dependency: tests/test_log_reader.cpp.
 */
namespace sdlog {

constexpr char COPIED_PATH[] = "/LOG/COPIED.TXT";

class CopiedList {
public:
    static constexpr size_t ENTRIES = 1024;
    static constexpr size_t LINE_SIZE = SHOT_NAME_SIZE + 22;
    struct Entry {
        char name[SHOT_NAME_SIZE];
        uint64_t bytes;
    };

    void begin(Entry *memory) { entries_ = memory; } // ENTRIES of them
    void clear() { next_ = used_ = 0; length_ = 0; }
    // A part of the file, wherever it is cut. A line that is not whole or not good is skipped.
    void read(const char *text, size_t size) {
        for (; size > 0; ++text, --size) {
            if (*text != '\n') {
                if (length_ < sizeof(line_)) line_[length_] = *text;
                ++length_;
                continue;
            }
            if (length_ > 0 && length_ <= sizeof(line_) && line_[length_ - 1] == '\r') --length_;
            if (length_ < sizeof(line_)) readLine();
            length_ = 0;
        }
    }
    // name: "LOG/..." or "SHOT/...", without the first "/".
    void add(const char *name, uint64_t bytes) {
        if (entries_ == nullptr || strlen(name) >= SHOT_NAME_SIZE) return;
        Entry &entry = entries_[next_];
        strcpy(entry.name, name);
        entry.bytes = bytes;
        next_ = (next_ + 1) % ENTRIES;
        if (used_ < ENTRIES) ++used_;
    }
    bool has(const char *name, uint64_t bytes) const {
        for (size_t i = 0; i < used_; ++i)
            if (entries_[i].bytes == bytes && strcmp(entries_[i].name, name) == 0) return true;
        return false;
    }

private:
    void readLine() {
        line_[length_] = '\0';
        char *space = strchr(line_, ' ');
        if (space == nullptr || space == line_ || space[1] == '\0') return;
        *space = '\0';
        uint64_t bytes = 0;
        for (const char *c = space + 1; *c != '\0'; ++c) {
            if (*c < '0' || *c > '9') return;
            bytes = bytes * 10 + static_cast<uint64_t>(*c - '0');
        }
        add(line_, bytes);
    }

    Entry *entries_ = nullptr;
    size_t next_ = 0, used_ = 0;
    char line_[LINE_SIZE] = "";
    size_t length_ = 0; // also counts what did not fit
};

} // namespace sdlog
