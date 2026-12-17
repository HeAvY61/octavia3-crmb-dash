// A simulated card, for tests/test_log_format.cpp and tests/test_log_reader.cpp. Included after
// src/sd_logger.cpp.
#pragma once
#include <algorithm>
#include <map>
#include <set>
#include <string>

// A simulated card. Data disappears if it was not synchronised, as on FAT.
struct FakeCard final : LogCard {
    bool present = true, failAppend = false, failCreate = false;
    uint64_t free = 8ULL * 1024 * 1024 * 1024;
    std::map<std::string, std::string> files;
    std::string open[CARD_FILES];
    int mounts = 0, freeCalls = 0;
    bool mounted = false, lastSlow = false, misuse = false;
    size_t failAfter = SIZE_MAX; // successful writes until the first error
    bool listing = false, failList = false, noShots = false;
    std::string cursor;               // the last name given by listNext
    std::set<std::string> failRemove; // paths that cannot be deleted
    int lists = 0, listed = 0, removes = 0;
    uint64_t freedPerRemove = 0;
    bool allCopied = false;    // COPIED.TXT has every file of the card
    std::string reading;       // what is open for reading
    size_t readAt = 0, readError = SIZE_MAX; // the place where reading fails
    int reads = 0;

    bool mount(bool slow) override {
        ++mounts; lastSlow = slow;
        if (mounted) misuse = true;
        mounted = present;
        return present;
    }
    void unmount() override {
        if (!mounted || listing) misuse = true;
        mounted = false; listing = false; open[ROWS].clear(); open[EVENTS].clear(); open[RAW].clear(); open[SHOT].clear();
        if (!reading.empty()) misuse = true; // the reader has to close it
    }
    std::string folder;
    bool listOpen(const char *path) override {
        if (!mounted || listing) misuse = true;
        if (!present || failList) return false;
        if (noShots && !strcmp(path, "/SHOT")) return false;
        folder = std::string(path) + "/"; listing = true; cursor = folder; ++lists;
        return true;
    }
    LogList listNext(char *name, size_t size) override {
        if (!mounted || !listing) misuse = true;
        if (!present || failList) return LogList::Failed;
        const auto next = files.upper_bound(cursor);
        if (next == files.end() || next->first.compare(0, folder.size(), folder) != 0) return LogList::End;
        cursor = next->first; ++listed;
        const std::string plain = cursor.substr(folder.size());
        if (plain.size() < size) strcpy(name, plain.c_str());
        else name[0] = '\0';
        return LogList::Name;
    }
    void listClose() override { if (!listing) misuse = true; listing = false; }
    bool removeFile(const char *path) override {
        if (!mounted || open[ROWS] == path || open[EVENTS] == path || open[RAW] == path || open[SHOT] == path) misuse = true;
        if (strncmp(path, "/LOG/", 5) != 0 && strncmp(path, "/SHOT/", 6) != 0) misuse = true;
        if (reading == path) misuse = true;
        ++removes;
        if (!present || failRemove.count(path) != 0 || files.erase(path) == 0) return false;
        free += freedPerRemove;
        return true;
    }
    bool alive() override { return present; }
    bool freeBytes(uint64_t &bytes, uint64_t &total) override { ++freeCalls; bytes = free; total = 32ULL << 30; return present; }
    bool fileBytes(const char *path, uint64_t &bytes) override { if (!mounted || !files.count(path)) return false; bytes = files[path].size(); return true; }
    bool highestNumber(uint32_t &number) override {
        number = 0;
        for (const auto &file : files) {
            uint32_t n = 0;
            if (parseLogFileNumber(file.first.substr(5).c_str(), n) && n > number) number = n;
        }
        return present;
    }
    bool exists(const char *path) override { return present && (files.count(path) != 0 || (allCopied && !strcmp(path, COPIED_PATH))); }
    bool create(LogFile file, const char *path) override {
        if (!mounted || !open[file].empty()) misuse = true;
        if (!present || failCreate || files.count(path) != 0) return false;
        files[path] = ""; open[file] = path;
        return true;
    }
    int syncs = 0, splitBlocks = 0, rawWrites = 0; size_t unsynced = 0;
    bool append(LogFile file, const char *data, size_t size, bool sync) override {
        if (sync) { ++syncs; unsynced = 0; } else if (file == RAW || file == SHOT) unsynced += size; else misuse = true;
        if (file == RAW && size > 0) { ++rawWrites; if (!sync && (files[open[file]].size() + size) % LogWriter::RAW_BLOCK_BYTES != 0) ++splitBlocks; }
        if (!mounted || open[file].empty()) misuse = true;
        if (!present || failAppend || failAfter == 0) return false;
        if (failAfter != SIZE_MAX) --failAfter;
        files[open[file]].append(data, size); free -= size;
        return true;
    }
    void close(LogFile file) override { if (open[file].empty()) misuse = true; open[file].clear(); }
    bool readOpen(const char *path, uint64_t from) override {
        if (!mounted || !reading.empty()) misuse = true;
        for (const std::string &name : open) if (name == path) misuse = true;
        if (!present || !exists(path)) return false;
        if (allCopied) {
            files.erase(COPIED_PATH); std::string text;
            for (const auto &file : files) text += file.first.substr(1) + " " + std::to_string(file.second.size()) + "\n";
            if (!strcmp(path, COPIED_PATH)) list = text;
        }
        reading = path; readAt = static_cast<size_t>(from); return true;
    }
    int32_t read(char *out, size_t size) override {
        if (!mounted || reading.empty()) misuse = true;
        ++reads;
        if (!present || readAt >= readError) return -1;
        const std::string &text = allCopied && reading == COPIED_PATH ? list : files[reading];
        const size_t part = std::min(size, text.size() - std::min(readAt, text.size()));
        memcpy(out, text.data() + readAt, part); readAt += part;
        return static_cast<int32_t>(part);
    }
    void readClose() override { if (reading.empty()) misuse = true; reading.clear(); }
    bool addText(const char *path, const char *text, size_t size) override {
        if (!mounted) misuse = true;
        if (!present || failAppend) return false;
        files[path].append(text, size); return true;
    }
    std::string list;
    std::string all(const char *suffix) const { // the content of all files of one kind
        std::string text;
        for (const auto &file : files) {
            const bool events = file.first.find("_EV") != std::string::npos;
            if (events == (strcmp(suffix, "EV") == 0)) text += file.second;
        }
        return text;
    }
};
