#pragma once

#include <atomic>
#include <initializer_list>
#include <stdio.h>
#include <string.h>

#include "../can_capture.h"
#include "../sd_logger.h"
#include "copied_list.h"
#include "log_card.h"
#include "log_reader.h"

/*
 * When to mount, which file to open, when to write, what happens on errors, what is deleted.
 * No Arduino: tests/test_log_format.cpp includes it through src/sd_logger.cpp and gives it a
 * simulated card.
 */
namespace sdlog {

// Whole lines, in order. When there is no more room the oldest are lost.
class LineBuffer {
public:
    void begin(char *data, size_t capacity) { data_ = data; capacity_ = capacity; clear(); }
    // Returns how many lines were lost.
    uint32_t add(const char *line, size_t length, uint32_t nowMs) {
        if (length == 0 || length > capacity_) return 1;
        uint32_t lost = 0;
        if (size_ + length > capacity_) {
            // Frees a little more, so that the move is not repeated on every line.
            const size_t wanted = size_ + length - capacity_ + capacity_ / 8;
            size_t cut = 0;
            while (cut < size_ && cut < wanted) {
                cut = static_cast<const char *>(memchr(data_ + cut, '\n', size_ - cut)) - data_ + 1;
                ++lost;
            }
            size_ -= cut;
            lines_ -= lost;
            memmove(data_, data_ + cut, size_);
        }
        if (size_ == 0) sinceMs_ = nowMs;
        memcpy(data_ + size_, line, length);
        size_ += length;
        ++lines_;
        return lost;
    }
    void clear() { size_ = 0; lines_ = 0; }
    const char *data() const { return data_; }
    size_t size() const { return size_; }
    uint32_t lines() const { return lines_; }
    uint32_t ageMs(uint32_t nowMs) const { return nowMs - sinceMs_; }

private:
    char *data_ = nullptr;
    size_t capacity_ = 0;
    size_t size_ = 0;
    uint32_t lines_ = 0;
    uint32_t sinceMs_ = 0; // the oldest unwritten line
};

class LogWriter : LogReader::Owner {
    enum class Cleanup : uint8_t { Waiting, Counting, Removing, Done };

public:
    static constexpr uint32_t RETRY_MS = 30000;       // no card, card full, repeated errors
    static constexpr uint32_t FIRST_RETRY_MS = 5000;  // after an isolated error
    static constexpr uint32_t ERROR_MEMORY_MS = 60000;
    static constexpr uint32_t FLUSH_MS = 5000;
    static constexpr uint32_t EVENTS_ALONE_MS = 60000; // events without any row
    static constexpr uint32_t PROBE_MS = 10000;        // card removed while nothing is being written
    static constexpr size_t FLUSH_BYTES = 4096;
    static constexpr uint64_t MAX_FILE_BYTES = 50ULL * 1024 * 1024;
    static constexpr uint64_t MIN_FREE_BYTES = 20ULL * 1024 * 1024;
    // Raw capture: a full bus gives about 230 KB/s, the usual diagnosis 25 KB/s.
    static constexpr uint64_t RAW_MAX_FILE_BYTES = 256ULL * 1024 * 1024;
    static constexpr uint64_t RAW_MIN_FREE_BYTES = 200ULL * 1024 * 1024;
    // Each write ends at a multiple of this in the file, except once a second, before a
    // sync. So the card gets long runs of whole sectors and no sector is written twice.
    static constexpr size_t RAW_BLOCK_BYTES = 32 * 1024;
    static constexpr size_t RAW_CHUNK_BYTES = RAW_BLOCK_BYTES + CAPTURE_LINE_SIZE;
    static constexpr uint32_t RAW_BYTES_PER_POLL = 64 * 1024; // the normal log waits at most this long
    static constexpr uint32_t RAW_SYNC_MS = 1000;
    static constexpr uint8_t SHOT_ROWS_PER_POLL = 20;
    static constexpr size_t SHOT_CHUNK_BYTES = SHOT_ROWS_PER_POLL * 2 * 1024; // up to 1024 pixels wide
    // The cleanup goes in small steps, so that writing does not wait long.
    static constexpr uint8_t LIST_PER_POLL = 16;
    static constexpr uint8_t REMOVE_PER_POLL = 2;
    static constexpr uint8_t SIZES_PER_POLL = 4;
    static constexpr size_t KINDS = static_cast<size_t>(SdFiles::Count);
    static constexpr uint8_t KEEP_DATED = 10;
    static constexpr uint8_t KEEP_NUMBERED = 20;
    static constexpr int64_t MAX_AGE_SECONDS = 7 * 24 * 3600;

    // Read from other tasks.
    std::atomic<SdLogStatus> status{SdLogStatus::Disabled};
    std::atomic<const char *> name{"-"};
    std::atomic<uint32_t> written{0};
    std::atomic<uint32_t> dropped{0};
    std::atomic<uint32_t> freeMb{0};
    std::atomic<SdCaptureStatus> rawStatus{SdCaptureStatus::Off};
    std::atomic<const char *> rawName{"-"};
    std::atomic<uint32_t> rawKb{0};
    std::atomic<SdShotStatus> shotStatus{SdShotStatus::None};
    std::atomic<const char *> shotName{"-"};
    std::atomic<uint32_t> totalMb{0};
    std::atomic<SdFilesStatus> filesStatus{SdFilesStatus::Unknown};
    std::atomic<SdDeleteResult> deleteResult{SdDeleteResult::None};
    std::atomic<uint32_t> deleted{0};
    SdFileTotals totals[KINDS]; // written by the card task, read only when Ready

    void begin(LogCard &card, char *rows, char *events, size_t capacity) {
        card_ = &card;
        buffers_[ROWS].begin(rows, capacity);
        buffers_[EVENTS].begin(events, capacity);
        status = SdLogStatus::NoCard;
        setBuildDate(__DATE__);
    }

    void setRaw(RawSource &source, char *chunk, uint32_t boot) { // chunk: RAW_CHUNK_BYTES
        raw_ = &source;
        rawChunk_ = chunk;
        boot_ = boot;
    }
    void setShotMemory(char *chunk) { shotChunk_ = chunk; } // SHOT_CHUNK_BYTES
    // For the network: LogReader::MEMORY_BYTES and CopiedList::ENTRIES.
    void setReader(char *blocks, CopiedList::Entry *copied) {
        reader.begin(blocks);
        copied_.begin(copied);
    }
    LogReader reader; // the network task asks it directly

    // The caller task. The status is the lock: Busy belongs to the card task.
    bool startShot(const uint16_t *pixels, uint16_t width, uint16_t height, const char *page, const LogTime &time) {
        if (shotStatus == SdShotStatus::Busy) return false;
        shotPixels_ = pixels;
        shotWidth_ = width;
        shotHeight_ = height;
        size_t letters = 0;
        for (; *page != 0 && letters + 1 < sizeof(shotPage_); ++page) // the titles also have arrows and spaces
            if ((*page >= 'A' && *page <= 'Z') || (*page >= 'a' && *page <= 'z')) shotPage_[letters++] = *page;
        shotPage_[letters] = 0;
        shotTime_ = time;
        shotStatus = SdShotStatus::Busy;
        return true;
    }
    // There is more to write now, so the task should not wait for new log lines.
    bool hurry() const { return rawMore_ || shotStatus == SdShotStatus::Busy || filesBusy() || reader.hungry(); }

    // The caller task. As for the picture, the busy status is the lock.
    // confirmed == nullptr: only count.
    bool startFiles(SdFiles kind, const SdFileTotals *confirmed) {
        if (filesBusy()) return false;
        filesKind_ = kind;
        filesDelete_ = confirmed != nullptr;
        if (filesDelete_) {
            confirmed_ = *confirmed;
            deleted = 0;
        }
        filesMount_ = true;
        deleteResult = SdDeleteResult::None;
        filesStatus = filesDelete_ ? SdFilesStatus::Deleting : SdFilesStatus::Counting;
        return true;
    }
    bool filesBusy() const {
        const SdFilesStatus now = filesStatus;
        return now == SdFilesStatus::Counting || now == SdFilesStatus::Deleting;
    }

    // A time older than the build shows a wrong clock.
    void setBuildDate(const char *date) {
        LogTime built;
        buildSeconds_ = parseBuildDate(date, built) ? logTimeSeconds(built) : INT64_MAX;
    }
    void setClock(const LogTime &time, bool trusted, uint32_t nowMs) {
        clockOk_ = trusted && logTimeIsReal(time) && logTimeSeconds(time) >= buildSeconds_;
        if (!clockOk_) return;
        clock_ = time;
        clock_.uptimeMs = nowMs;
        // Card found full before the time arrived: try now, not in 30 s.
        if (!hadClock_ && !mounted_ && status == SdLogStatus::Full) tried_ = false;
        hadClock_ = true;
    }

    void addRow(const LogRow &row, uint32_t nowMs) {
        add(ROWS, row.time, formatLogRow(row, line_, sizeof(line_)), nowMs);
    }
    void addEvent(const LogTime &time, const char *type, const char *text, uint32_t nowMs) {
        add(EVENTS, time, formatLogEvent(time, type, text, line_, sizeof(line_)), nowMs);
    }
    // An event that every later events file begins with too: who the car is (V13.9).
    void setFirstEvent(const LogTime &time, const char *type, const char *text, uint32_t nowMs) {
        snprintf(firstType_, sizeof(firstType_), "%s", type == nullptr ? "" : type);
        snprintf(firstText_, sizeof(firstText_), "%s", text == nullptr ? "" : text);
        addEvent(time, type, text, nowMs);
        firstTold_ = true; // it goes into the file that is open now, or into the next one
    }

    // The only place that reaches the card. It can
    // take long: call it only from the logger task.
    void poll(uint32_t nowMs) {
        pollLog(nowMs);
        pollShot(nowMs);
        pollFiles(nowMs);
        if (raw_ != nullptr) pollRaw(nowMs);
        pollReader(nowMs);
    }

private:
    void pollLog(uint32_t nowMs) {
        if (!mounted_) {
            if (tried_ && nowMs - triedMs_ < waitMs_ && !(filesBusy() && filesMount_)) return;
            filesMount_ = false;
            mount(nowMs);
            return; // the write comes on the next call; meanwhile the queue is emptied
        }
        cleanupStep(nowMs);
        if (!mounted_) return;
        // Until the first row, the events are collected: if the ECU never
        // replies, the identifiers read by VCDS still reach the card.
        const bool eventsAlone = !open_[ROWS] && !open_[EVENTS] && buffers_[ROWS].lines() == 0;
        bool wrote = false;
        for (LogFile file : {ROWS, EVENTS}) {
            const LineBuffer &buffer = buffers_[file];
            const uint32_t limitMs = eventsAlone ? EVENTS_ALONE_MS : FLUSH_MS;
            if (buffer.lines() == 0 || (buffer.size() < FLUSH_BYTES && buffer.ageMs(nowMs) < limitMs)) continue;
            if (freeBytes_ < MIN_FREE_BYTES) {
                if (cleanupWanted() || filesBusy()) break; // make room first
                return leave(SdLogStatus::Full, RETRY_MS, nowMs);
            }
            if (!flush(file)) return failed(nowMs);
            wrote = true;
        }
        if (wrote) {
            checkedMs_ = nowMs;
            if (bytes_[ROWS] >= MAX_FILE_BYTES || bytes_[EVENTS] >= MAX_FILE_BYTES) closeFiles();
        } else if (nowMs - checkedMs_ >= PROBE_MS) {
            checkedMs_ = nowMs;
            if (!card_->alive()) leave(SdLogStatus::NoCard, FIRST_RETRY_MS, nowMs);
        }
    }

    static constexpr uint8_t NAME_SLOTS = 8;

    // ---- Raw capture. An error remounts the card, as for the other files.
    void pollRaw(uint32_t nowMs) {
        const bool wanted = raw_->wanted(); // before empty(): nothing comes after "off"
        rawMore_ = false;
        if (!rawOpen_) {
            if (!wanted && !mounted_) raw_->discard(); // no card came in the meantime
            rawStatus = wanted ? SdCaptureStatus::Waiting : SdCaptureStatus::Off;
            if (!mounted_ || raw_->empty()) return; // without a card the ring keeps the oldest records
            if (freeBytes_ < RAW_MIN_FREE_BYTES) return rawFull();
            if (!openRaw(nowMs)) return failed(nowMs);
        }
        size_t total = 0;
        while (total < RAW_BYTES_PER_POLL && rawOpen_) {
            // The text in memory sits at the same place in its block as in the file.
            const size_t start = static_cast<size_t>(rawBytes_ % RAW_BLOCK_BYTES);
            bool rotate = false;
            while (start + rawSize_ < RAW_BLOCK_BYTES) {
                rotate = rawBytes_ + rawSize_ >= RAW_MAX_FILE_BYTES && raw_->atInfo();
                const size_t length = rotate ? 0 : raw_->next(rawChunk_ + start + rawSize_);
                if (length == 0) break;
                rawSize_ += length;
                ++rawRecords_;
            }
            const bool block = start + rawSize_ >= RAW_BLOCK_BYTES;
            const bool ended = raw_->empty() && !wanted;
            const bool full = freeBytes_ < RAW_MIN_FREE_BYTES + rawSize_;
            const bool sync = rotate || ended || full || static_cast<uint32_t>(nowMs - rawSyncMs_) >= RAW_SYNC_MS;
            if (!block && !sync) break; // kept for the next call
            const size_t size = block && !(ended || full) ? RAW_BLOCK_BYTES - start : rawSize_;
            if (!card_->append(RAW, rawChunk_ + start, size, sync)) return failed(nowMs);
            if (sync) rawSyncMs_ = nowMs;
            checkedMs_ = nowMs;
            rawBytes_ += size;
            rawSize_ -= size;
            rawRecords_ = rawSize_ > 0 ? 1 : 0; // the line cut by the end of the block
            memmove(rawChunk_, rawChunk_ + start + size, rawSize_);
            rawKb = static_cast<uint32_t>(rawBytes_ / 1024);
            freeBytes_ = freeBytes_ > size ? freeBytes_ - size : 0;
            showFree();
            total += size;
            if (rotate) {
                closeRaw();
                if (!openRaw(nowMs)) return failed(nowMs);
            } else if (ended) {
                closeRaw();
                rawStatus = SdCaptureStatus::Off;
            } else if (full) {
                closeRaw();
                return rawFull();
            } else if (!block) {
                break;
            }
        }
        rawMore_ = rawOpen_ && total >= RAW_BYTES_PER_POLL;
    }
    void rawFull() {
        raw_->discard();
        rawStatus = raw_->wanted() ? SdCaptureStatus::Full : SdCaptureStatus::Off;
    }
    bool openRaw(uint32_t nowMs) {
        char path[LOG_NAME_SIZE];
        LogTime time;
        if (clockOk_) time = clock_;
        formatCaptureFileName(time, boot_, rawNumber_, path, sizeof(path));
        while (card_->exists(path)) {
            if (++rawNumber_ > 999) return false;
            formatCaptureFileName(LogTime(), boot_, rawNumber_, path, sizeof(path));
        }
        if (!card_->create(RAW, path)) return false;
        rawOpen_ = true;
        rawBytes_ = 0;
        rawKb = 0;
        rawSyncMs_ = nowMs;
        char *slot = names_[nameSlot_++ % NAME_SLOTS];
        memcpy(slot, path, sizeof(path));
        rawName = slot;
        rawStatus = SdCaptureStatus::Writing;
        return true;
    }
    void closeRaw() {
        if (rawOpen_) card_->close(RAW);
        rawOpen_ = false;
        if (rawRecords_ > 0) raw_->lost(rawRecords_); // only after an error
        rawSize_ = 0;
        rawRecords_ = 0;
        rawMore_ = false;
    }

    // ---- What the network asks: see log_reader.h.
    void pollReader(uint32_t nowMs) {
        if (!mounted_) {
            if (tried_) reader.stop(*card_, *this, ReadEnd::Card);
            return;
        }
        if (!reader.hungry()) return;
        loadCopied();
        checkedMs_ = nowMs;
        if (!reader.poll(*card_, *this)) failed(nowMs);
    }
    bool inUse(const char *path, const KnownFile &file) override {
        return beingWritten(file.kind, path, file.info) || filesPhase_ == FilesPhase::Remove;
    }
    bool takeList() override {
        if (listing_ || filesPhase_ != FilesPhase::Idle || shotOpen_ || shotCounted_) return false;
        return listing_ = true;
    }
    void leaveList() override { listing_ = false; }
    CopiedList &copiedList() override { return copied_; }
    // Once for each mount, when it is needed. A list that cannot be read only means "not copied".
    void loadCopied() {
        if (copiedLoaded_) return;
        copiedLoaded_ = true;
        copied_.clear();
        if (!card_->exists(COPIED_PATH) || !card_->readOpen(COPIED_PATH, 0)) return;
        char part[256];
        for (int32_t got; (got = card_->read(part, sizeof(part))) > 0;) copied_.read(part, static_cast<size_t>(got));
        card_->readClose();
    }
    bool copied(const char *path, uint64_t bytes) const { return copied_.has(path + 1, bytes); }

    // ---- Files on the card: counted, and deleted only when the user asked.
    // Count everything; for a deletion compare with what was confirmed, delete, count
    // again. The user may free space on a full card, so it stays mounted meanwhile.
    enum class FilesPhase : uint8_t { Idle, Count, Remove, Recount };

    void pollFiles(uint32_t nowMs) {
        if (!filesBusy()) return;
        if (!mounted_) {
            if (filesMount_) return; // pollLog() tries once at the next call
            return endFiles(status == SdLogStatus::Error ? SdFilesStatus::Error : SdFilesStatus::NoCard);
        }
        if (filesPhase_ == FilesPhase::Idle) {
            if (listing_ || shotOpen_ || shotCounted_) return; // after the cleanup or the picture
            filesMount_ = false;
            loadCopied();
            if (!startCount(FilesPhase::Count)) return failed(nowMs);
        }
        uint8_t sizes = 0, removes = 0;
        for (uint8_t i = 0; i < LIST_PER_POLL && sizes < SIZES_PER_POLL && removes < REMOVE_PER_POLL; ++i) {
            char file[SHOT_NAME_SIZE];
            const LogList got = card_->listNext(file, sizeof(file));
            if (got == LogList::Failed) return failed(nowMs);
            if (got == LogList::End) return folderEnd(nowMs);
            char path[SHOT_NAME_SIZE + 6];
            snprintf(path, sizeof(path), "%s/%s", filesShots_ ? "/SHOT" : "/LOG", file);
            KnownFile known;
            if (!knownFile(path, known)) continue;
            const SdFiles kind = known.kind;
            const LogFileInfo &info = known.info;
            if (filesPhase_ == FilesPhase::Remove) {
                if (kind != filesKind_ || keepFile(kind, path, info) || reader.uses(path)) continue;
                ++removes;
                if (card_->removeFile(path)) ++deleted;
                else ++notDeleted_;
                continue;
            }
            ++sizes;
            uint64_t bytes = 0;
            if (!card_->fileBytes(path, bytes)) bytes = 0;
            Sum &sum = sums_[static_cast<size_t>(kind)];
            ++sum.files;
            sum.bytes += bytes;
            if (beingWritten(kind, path, info)) continue;
            ++sum.freeFiles;
            sum.freeBytes += bytes;
            if (copied(path, bytes)) continue;
            ++sum.newFiles;
            sum.newBytes += bytes;
        }
        checkedMs_ = nowMs;
    }

    bool openFolder(bool shots) {
        filesShots_ = shots;
        listing_ = card_->listOpen(shots ? "/SHOT" : "/LOG");
        return listing_;
    }
    bool startCount(FilesPhase phase) {
        for (Sum &sum : sums_) sum = Sum();
        filesPhase_ = phase;
        return openFolder(false);
    }
    void folderEnd(uint32_t nowMs) {
        closeList();
        if (filesPhase_ == FilesPhase::Remove) {
            if (!startCount(FilesPhase::Recount)) failed(nowMs);
            return;
        }
        // Without /SHOT there are simply no pictures.
        if (!filesShots_ && openFolder(true)) return;
        for (size_t i = 0; i < KINDS; ++i) {
            totals[i].files = sums_[i].files;
            totals[i].freeFiles = sums_[i].freeFiles;
            totals[i].kilobytes = static_cast<uint32_t>((sums_[i].bytes + 1023) / 1024);
            totals[i].freeKilobytes = static_cast<uint32_t>((sums_[i].freeBytes + 1023) / 1024);
            totals[i].newFiles = sums_[i].newFiles;
            totals[i].newKilobytes = static_cast<uint32_t>((sums_[i].newBytes + 1023) / 1024);
        }
        if (filesPhase_ == FilesPhase::Count && filesDelete_) {
            const SdFileTotals &now = totals[static_cast<size_t>(filesKind_)];
            if (now.freeFiles == confirmed_.freeFiles && now.freeKilobytes == confirmed_.freeKilobytes) {
                notDeleted_ = 0;
                keepNamed_ = named_;
                keepTime_ = nameTime_;
                keepNumber_ = nameNumber_;
                keepRaw_ = rawOpen_ ? rawName.load() : "";
                keepSlot_ = nameSlot_;
                filesPhase_ = FilesPhase::Remove;
                if (!openFolder(filesKind_ == SdFiles::Shots)) failed(nowMs);
                return;
            }
            deleteResult = SdDeleteResult::Changed;
        }
        if (filesPhase_ == FilesPhase::Recount) {
            static const char *const names[KINDS] = {"jurnale", "capturi CAN", "poze"};
            char text[80];
            snprintf(text, sizeof(text), "sterse de utilizator: %lu fisiere (%s)", static_cast<unsigned long>(deleted.load()),
                     names[static_cast<size_t>(filesKind_)]);
            LogTime time = clock_;
            time.uptimeMs = nowMs;
            addEvent(time, "SD", text, nowMs);
            deleteResult = notDeleted_ == 0 ? SdDeleteResult::Done : SdDeleteResult::Partial;
            if (!readFree()) return failed(nowMs);
        }
        endFiles(SdFilesStatus::Ready);
        if (freeBytes_ >= MIN_FREE_BYTES) {
            if (status == SdLogStatus::Full) status = SdLogStatus::Ready;
        } else if (!cleanupWanted()) {
            leave(SdLogStatus::Full, RETRY_MS, nowMs);
        }
    }
    void endFiles(SdFilesStatus result) {
        if (filesDelete_ && result != SdFilesStatus::Ready) deleteResult = SdDeleteResult::Partial;
        filesPhase_ = FilesPhase::Idle;
        filesStatus = result; // the last one: from here on the caller may ask again
    }

    bool beingWritten(SdFiles kind, const char *path, const LogFileInfo &info) const {
        if (kind == SdFiles::Logs) return inUse(info);
        return kind == SdFiles::Captures && rawOpen_ && sameFileName(path, rawName.load());
    }
    // During a deletion also what was being written when it started, and what was opened
    // since: the user has not confirmed those.
    bool keepFile(SdFiles kind, const char *path, const LogFileInfo &info) const {
        if (beingWritten(kind, path, info)) return true;
        if (kind == SdFiles::Logs && keepNamed_ && sameSession(info, keepTime_, keepNumber_)) return true;
        if (kind == SdFiles::Captures && sameFileName(path, keepRaw_)) return true;
        for (uint8_t slot = keepSlot_, i = 0; slot != nameSlot_ && i < NAME_SLOTS; ++slot, ++i)
            if (sameFileName(path, names_[slot % NAME_SLOTS])) return true;
        return false;
    }

    // ---- Picture of the screen: some rows at each call.
    void pollShot(uint32_t nowMs) {
        if (shotStatus != SdShotStatus::Busy) return;
        if (!mounted_) {
            if (!tried_) return; // the first mount comes at the next call
            shotStatus = status == SdLogStatus::Full ? SdShotStatus::Full :
                         status == SdLogStatus::Error ? SdShotStatus::Error : SdShotStatus::NoCard;
            return;
        }
        if (!shotOpen_) {
            if (freeBytes_ < MIN_FREE_BYTES + BMP_HEADER_SIZE + 2ULL * shotWidth_ * shotHeight_) {
                if (shotListing_) closeList(); // the space ran out while counting
                shotCounted_ = false;
                shotStatus = SdShotStatus::Full;
                return;
            }
            if (!shotCounted_) return countShots(nowMs);
            shotCounted_ = false;
            if (shotCount_ >= MAX_SHOTS) {
                shotStatus = SdShotStatus::Limit;
                return;
            }
            char path[SHOT_NAME_SIZE];
            uint32_t number = 0;
            do {
                if (number > 99 || formatShotFileName(shotPage_, shotTime_, boot_, number, path, sizeof(path)) == 0) {
                    shotStatus = SdShotStatus::Error;
                    return;
                }
                number = number == 0 && logTimeHasDate(shotTime_) ? 2 : number == 0 ? 1 : number + 1;
            } while (card_->exists(path));
            uint8_t header[BMP_HEADER_SIZE];
            formatBmpHeader(header, shotWidth_, shotHeight_);
            if (!card_->create(SHOT, path)) { // for example no /SHOT folder: the log goes on
                shotStatus = SdShotStatus::Error;
                return;
            }
            shotOpen_ = true;
            shotRow_ = shotHeight_;
            char *slot = shotNames_[shotSlot_++ % 2];
            memcpy(slot, path, sizeof(path));
            shotName = slot;
            if (!appendShot(reinterpret_cast<const char *>(header), sizeof(header), false)) return failed(nowMs);
        }
        size_t size = 0;
        for (uint8_t i = 0; i < SHOT_ROWS_PER_POLL && shotRow_ > 0; ++i) {
            --shotRow_; // from the lowest row up
            // The panel and the file have the same pixels, low byte first.
            memcpy(shotChunk_ + size, shotPixels_ + static_cast<size_t>(shotRow_) * shotWidth_, 2u * shotWidth_);
            size += 2u * shotWidth_;
        }
        if (!appendShot(shotChunk_, size, shotRow_ == 0)) return failed(nowMs);
        checkedMs_ = nowMs;
        if (shotRow_ > 0) return;
        card_->close(SHOT);
        shotOpen_ = false;
        shotStatus = SdShotStatus::Saved;
    }
    bool appendShot(const char *data, size_t size, bool sync) {
        if (!card_->append(SHOT, data, size, sync)) return false;
        freeBytes_ = freeBytes_ > size ? freeBytes_ - size : 0;
        showFree();
        return true;
    }
    // The pictures on the card, a few names at each call.
    void countShots(uint32_t nowMs) {
        if (listing_ && !shotListing_) return; // one listing at a time
        if (!shotListing_) {
            if (filesPhase_ != FilesPhase::Idle) return;
            shotCount_ = 0;
            listing_ = shotListing_ = card_->listOpen("/SHOT");
            if (!listing_) {
                shotStatus = SdShotStatus::Error; // only the picture fails
                return;
            }
        }
        for (uint8_t i = 0; i < LIST_PER_POLL; ++i) {
            char file[SHOT_NAME_SIZE];
            const LogList got = card_->listNext(file, sizeof(file));
            if (got == LogList::Failed) return failed(nowMs);
            if (got == LogList::End) {
                closeList();
                shotCounted_ = true;
                return;
            }
            if (isShotFileName(file)) ++shotCount_;
        }
    }
    void dropShot() {
        shotCounted_ = false;
        if (!shotOpen_) return;
        card_->close(SHOT);
        shotOpen_ = false;
        shotStatus = SdShotStatus::Error; // the file on the card is not complete
    }

    void add(LogFile file, const LogTime &time, size_t length, uint32_t nowMs) {
        lastTime_ = time;
        const uint32_t lost = buffers_[file].add(line_, length, nowMs);
        if (lost > 0) dropped += lost;
    }

    void mount(uint32_t nowMs) {
        tried_ = true;
        triedMs_ = nowMs;
        waitMs_ = RETRY_MS;
        if (!card_->mount(slow_)) { status = SdLogStatus::NoCard; return; }
        mounted_ = true;
        checkedMs_ = nowMs;
        cleanup_ = Cleanup::Waiting;
        copiedLoaded_ = false;
        // On mounting, then only after a cleanup: if
        // FSINFO is missing, the whole FAT is read.
        if (!readFree()) return failed(nowMs);
        const bool full = freeBytes_ < MIN_FREE_BYTES;
        // A full card stays mounted only if room can be made on it.
        if (full && !cleanupWanted() && !filesBusy()) return leave(SdLogStatus::Full, RETRY_MS, nowMs);
        showFree();
        status = full ? SdLogStatus::Full : SdLogStatus::Ready;
    }

    bool cleanupWanted() const { return clockOk_ && cleanup_ != Cleanup::Done; }

    // Two passes through /LOG, with fixed memory: first find which
    // are the latest sessions, then judge each file by its name.
    // The files of one session therefore get the same verdict.
    void cleanupStep(uint32_t nowMs) {
        if (!clockOk_) {
            if (cleanup_ == Cleanup::Counting || cleanup_ == Cleanup::Removing) endCleanup(Cleanup::Waiting, nowMs);
            return;
        }
        if (cleanup_ == Cleanup::Done) return;
        if (cleanup_ == Cleanup::Waiting) {
            if (listing_ || filesPhase_ != FilesPhase::Idle) return; // one listing at a time
            loadCopied();
            newestCount_ = highestCount_ = 0;
            removed_ = 0;
            listing_ = card_->listOpen("/LOG");
            if (!listing_) return endCleanup(Cleanup::Done, nowMs);
            cleanup_ = Cleanup::Counting;
        }
        uint8_t removes = 0;
        for (uint8_t i = 0; i < LIST_PER_POLL && removes < REMOVE_PER_POLL; ++i) {
            char file[LOG_NAME_SIZE];
            const LogList got = card_->listNext(file, sizeof(file));
            if (got == LogList::Failed) return endCleanup(Cleanup::Done, nowMs);
            if (got == LogList::End) {
                if (cleanup_ == Cleanup::Removing) return endCleanup(Cleanup::Done, nowMs);
                card_->listClose();
                listing_ = card_->listOpen("/LOG");
                if (!listing_) return endCleanup(Cleanup::Done, nowMs);
                cleanup_ = Cleanup::Removing;
                return;
            }
            LogFileInfo info;
            if (!parseLogFileName(file, info)) continue;
            if (cleanup_ == Cleanup::Counting) {
                count(info);
            } else if (expired(info) && !inUse(info)) {
                char path[LOG_NAME_SIZE + 5];
                uint64_t bytes = 0;
                snprintf(path, sizeof(path), "/LOG/%s", file);
                ++removes; // also the search for its size takes a while
                if (!card_->fileBytes(path, bytes) || !copied(path, bytes) || reader.uses(path)) continue;
                if (card_->removeFile(path)) ++removed_;
            }
        }
    }

    // Keeps the N largest distinct values, in descending order.
    template <typename T, size_t N> static void keepLargest(T (&list)[N], uint8_t &used, T value) {
        size_t at = 0;
        while (at < used && list[at] > value) ++at;
        if (at == N || (at < used && list[at] == value)) return;
        if (used < N) ++used;
        for (size_t i = used - 1; i > at; --i) list[i] = list[i - 1];
        list[at] = value;
    }
    void count(const LogFileInfo &info) {
        if (!info.dated) return keepLargest(highest_, highestCount_, info.number);
        // Startups with events only (no ECU) do not take up places among the latest sessions,
        // otherwise a few would push out the real drives. They are deleted by date.
        if (info.events) return;
        const int64_t start = logTimeSeconds(info.time);
        // Those from the future do not take the place of a real session.
        if (start <= logTimeSeconds(clock_)) keepLargest(newest_, newestCount_, start);
    }
    bool expired(const LogFileInfo &info) const {
        if (!info.dated) return highestCount_ == KEEP_NUMBERED && info.number < highest_[KEEP_NUMBERED - 1];
        const int64_t start = logTimeSeconds(info.time);
        return newestCount_ == KEEP_DATED && start < newest_[KEEP_DATED - 1] &&
               logTimeSeconds(clock_) - start > MAX_AGE_SECONDS;
    }
    // The open session or the one about to be opened.
    bool inUse(const LogFileInfo &info) const {
        return (named_ && sameSession(info, nameTime_, nameNumber_)) ||
               (logTimeHasDate(lastTime_) && sameSession(info, lastTime_, 0));
    }
    static bool sameSession(const LogFileInfo &info, const LogTime &time, uint32_t number) {
        if (info.dated != logTimeHasDate(time)) return false;
        return info.dated ? logTimeSeconds(info.time) == logTimeSeconds(time) : info.number == number;
    }

    void closeList() {
        if (listing_) card_->listClose();
        listing_ = shotListing_ = false;
    }
    void reportCleanup(uint32_t nowMs) {
        if (removed_ == 0) return;
        char text[64];
        snprintf(text, sizeof(text), "curatare jurnal: %lu fisiere vechi sterse",
                 static_cast<unsigned long>(removed_));
        removed_ = 0;
        LogTime time = clock_;
        time.uptimeMs = nowMs;
        addEvent(time, "SD", text, nowMs);
    }
    // Done: finished for this mount. Waiting: resumes when the time returns.
    void endCleanup(Cleanup next, uint32_t nowMs) {
        closeList();
        cleanup_ = next;
        const bool removed = removed_ > 0;
        reportCleanup(nowMs);
        if (removed) {
            if (!readFree()) return failed(nowMs);
        }
        if (freeBytes_ >= MIN_FREE_BYTES) {
            if (status == SdLogStatus::Full) status = SdLogStatus::Ready;
        } else if (!cleanupWanted() && !filesBusy()) {
            leave(SdLogStatus::Full, RETRY_MS, nowMs);
        }
    }

    // The unwritten lines stay in memory for the next file.
    void leave(SdLogStatus reason, uint32_t waitMs, uint32_t nowMs) {
        reader.stop(*card_, *this, ReadEnd::Card);
        closeList();
        reportCleanup(nowMs); // cleanup interrupted by an error
        closeFiles();
        closeRaw();
        dropShot();
        card_->unmount();
        mounted_ = false;
        if (filesPhase_ != FilesPhase::Idle)
            endFiles(reason == SdLogStatus::NoCard ? SdFilesStatus::NoCard : SdFilesStatus::Error);
        triedMs_ = nowMs;
        waitMs_ = waitMs;
        name = "-";
        if (reason == SdLogStatus::Full) showFree();
        else freeMb = 0;
        status = reason;
    }

    // The first error is retried quickly. If it repeats, rarely: each attempt
    // can leave a new file on a faulty card. From here on, a slower clock.
    void failed(uint32_t nowMs) {
        const bool repeated = failedOnce_ && nowMs - failedMs_ < ERROR_MEMORY_MS;
        failedOnce_ = true;
        failedMs_ = nowMs;
        slow_ = true;
        leave(SdLogStatus::Error, repeated ? RETRY_MS : FIRST_RETRY_MS, nowMs);
    }

    bool flush(LogFile file) {
        if (!open_[file] && !openFile(file)) return false;
        LineBuffer &buffer = buffers_[file];
        if (!append(file, buffer.data(), buffer.size())) return false;
        written += buffer.lines();
        buffer.clear();
        status = SdLogStatus::Writing;
        return true;
    }

    bool append(LogFile file, const char *data, size_t size) {
        if (!card_->append(file, data, size, true)) return false;
        bytes_[file] += size;
        freeBytes_ = freeBytes_ > size ? freeBytes_ - size : 0;
        showFree();
        return true;
    }

    bool openFile(LogFile file) {
        if (!named_ && !chooseName()) return false;
        char path[LOG_NAME_SIZE];
        formatLogFileName(nameTime_, nameNumber_, file == EVENTS, path, sizeof(path));
        if (!card_->create(file, path)) return false;
        open_[file] = true;
        bytes_[file] = 0;
        if (file == ROWS || !open_[ROWS]) { // on screen, the file with values is what matters
            char *slot = names_[nameSlot_++ % NAME_SLOTS];
            memcpy(slot, path, sizeof(path));
            name = slot;
        }
        const size_t length = file == ROWS ? formatLogHeader(line_, sizeof(line_)) :
                                             formatLogEventHeader(line_, sizeof(line_));
        if (!append(file, line_, length)) return false;
        if (firstTold_ || firstType_[0] == '\0') return true;
        // A file begun later: the car is its first event, and the values get an events file for it.
        if (file == ROWS) return open_[EVENTS] || openFile(EVENTS);
        firstTold_ = true;
        return append(EVENTS, line_, formatLogEvent(lastTime_, firstType_, firstText_, line_, sizeof(line_)));
    }

    // Date and time or, without the RTC (or if the name exists), the next free number.
    bool chooseName() {
        nameTime_ = lastTime_;
        nameNumber_ = 0;
        if (!logTimeHasDate(nameTime_) || taken()) {
            nameTime_.rtcValid = false;
            if (!card_->highestNumber(nameNumber_)) return false;
            ++nameNumber_;
            if (taken()) return false;
        }
        named_ = true;
        return true;
    }
    bool taken() {
        char path[LOG_NAME_SIZE];
        for (bool events : {false, true}) {
            formatLogFileName(nameTime_, nameNumber_, events, path, sizeof(path));
            if (card_->exists(path)) return true;
        }
        return false;
    }

    void closeFiles() {
        for (LogFile file : {ROWS, EVENTS}) {
            if (open_[file]) card_->close(file);
            open_[file] = false;
            bytes_[file] = 0;
        }
        named_ = false;
        firstTold_ = false;
    }

    bool readFree() {
        uint64_t total = 0;
        if (!card_->freeBytes(freeBytes_, total)) return false;
        totalMb = static_cast<uint32_t>(total / (1024 * 1024));
        showFree();
        return true;
    }
    void showFree() { freeMb = static_cast<uint32_t>(freeBytes_ / (1024 * 1024)); }

    LogCard *card_ = nullptr;
    LineBuffer buffers_[FILE_COUNT];
    bool open_[FILE_COUNT] = {};
    uint64_t bytes_[FILE_COUNT] = {};
    uint64_t freeBytes_ = 0;
    bool mounted_ = false;
    bool tried_ = false;
    bool slow_ = false;
    bool failedOnce_ = false;
    uint32_t triedMs_ = 0;
    uint32_t waitMs_ = 0;
    uint32_t failedMs_ = 0;
    uint32_t checkedMs_ = 0;
    LogTime lastTime_;
    // The cleanup.
    Cleanup cleanup_ = Cleanup::Waiting;
    bool listing_ = false;
    CopiedList copied_;
    bool copiedLoaded_ = false;
    bool clockOk_ = false;
    bool hadClock_ = false;
    LogTime clock_;
    int64_t buildSeconds_ = INT64_MAX;
    int64_t newest_[KEEP_DATED] = {};
    uint32_t highest_[KEEP_NUMBERED] = {};
    uint8_t newestCount_ = 0;
    uint8_t highestCount_ = 0;
    uint32_t removed_ = 0;
    // Raw capture.
    RawSource *raw_ = nullptr;
    char *rawChunk_ = nullptr;
    uint32_t boot_ = 0;
    uint32_t rawNumber_ = 1;
    bool rawOpen_ = false;
    uint64_t rawBytes_ = 0;
    uint32_t rawSyncMs_ = 0;
    size_t rawSize_ = 0;      // formatted, not written yet
    uint32_t rawRecords_ = 0; // records in it
    bool rawMore_ = false;
    // Picture of the screen. Set by startShot(), then used only by the card task.
    const uint16_t *shotPixels_ = nullptr;
    uint16_t shotWidth_ = 0, shotHeight_ = 0, shotRow_ = 0;
    char shotPage_[SHOT_PAGE_SIZE] = "";
    LogTime shotTime_;
    char *shotChunk_ = nullptr;
    bool shotOpen_ = false;
    char shotNames_[2][SHOT_NAME_SIZE] = {};
    uint8_t shotSlot_ = 0;
    uint32_t shotCount_ = 0;
    bool shotListing_ = false, shotCounted_ = false;
    // Files on the card. The first three are set by startFiles().
    SdFiles filesKind_ = SdFiles::Logs;
    bool filesDelete_ = false;
    SdFileTotals confirmed_;
    std::atomic<bool> filesMount_{false}; // try the card now, do not wait for the next retry
    FilesPhase filesPhase_ = FilesPhase::Idle;
    bool filesShots_ = false; // the folder being read: /SHOT or /LOG
    struct Sum {
        uint32_t files = 0, freeFiles = 0, newFiles = 0;
        uint64_t bytes = 0, freeBytes = 0, newBytes = 0;
    } sums_[KINDS];
    uint32_t notDeleted_ = 0;
    bool keepNamed_ = false;
    LogTime keepTime_;
    uint32_t keepNumber_ = 0;
    const char *keepRaw_ = "";
    uint8_t keepSlot_ = 0;
    // Base name shared by the two files.
    bool named_ = false;
    LogTime nameTime_;
    uint32_t nameNumber_ = 0;
    char names_[NAME_SLOTS][LOG_NAME_SIZE] = {};
    uint8_t nameSlot_ = 0;
    char line_[LOG_LINE_SIZE] = "";
    char firstType_[LOG_EVENT_TYPE] = "", firstText_[LOG_EVENT_TEXT] = "";
    bool firstTold_ = false;
};

} // namespace sdlog
