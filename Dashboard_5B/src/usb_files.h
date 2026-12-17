#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "can_capture.h"
#include "sd/log_reader.h"

/*
 * V13.7: the files of the card over the USB cable, without Wi-Fi. The same reader and the same
 * rules as in src/net/api.cpp: only names this program writes, a file only with the engine
 * stopped, nothing is ever deleted, and one reader at a time, the cable or the network.
 *
 * The PC writes one line; tag is two hexadecimal digits of its choice, so it knows its answer:
 *   LIST tag               the files, as the same JSON as over Wi-Fi
 *   READ tag name from     a file, from this byte on
 *   DONE tag name bytes    the PC has the whole file
 *   STOP
 * Any other line is ignored. Nothing from the PC reaches the car.
 *
 * The board answers with lines like those of the capture, each with its checksum:
 *   $L,tag,offset,base64*crc
 *   $L,tag,END,bytes*crc   everything was sent; bytes = the next offset
 *   $L,tag,NO,word*crc     engine, card, file, busy, size, taken
 * They have no sequence number and are not part of the capture. The capture goes first: these
 * take only the room it leaves.
 *
 * No Arduino dependency: tests/test_usb_files.cpp.
 */
class UsbFiles final : public UsbGuest {
public:
    static constexpr size_t RAW_BYTES = 177; // in a line of at most CAPTURE_LINE_SIZE
    static constexpr uint32_t CARD_WAIT_MS = 8000, PC_WAIT_MS = 5000;
    static constexpr uint8_t LINES = 12;

    // Until then every request is refused.
    void begin(sdlog::LogReader &reader, bool (*engineOff)(), void (*wakeCard)()) {
        engineOff_ = engineOff;
        wakeCard_ = wakeCard;
        reader_ = &reader;
    }

    // ---- The USB task.
    void feed(char c, uint32_t nowMs) override {
        if (c != '\n' && c != '\r') {
            if (length_ < sizeof(line_) - 1) line_[length_] = c;
            if (length_ < sizeof(line_)) ++length_; // a line that is too long is not one of ours
            return;
        }
        if (length_ > 0 && length_ < sizeof(line_)) {
            line_[length_] = '\0';
            command(nowMs);
        }
        length_ = 0;
    }
    // Writes whole lines while there is room. true: something was written.
    bool poll(CapturePort &port, uint32_t nowMs) override {
        if (job_ == Job::None) return false;
        bool wrote = false;
        // A few lines at a time: between them the capture gets its turn, and so does the card task.
        for (uint8_t i = 0; i < LINES && job_ != Job::None && port.connected() && port.room() >= CAPTURE_LINE_SIZE; ++i) {
            roomMs_ = nowMs;
            if (!step(port, nowMs)) return wrote;
            wrote = true;
        }
        if (job_ != Job::None && !wrote && nowMs - roomMs_ >= PC_WAIT_MS) end(); // nobody reads any more
        return wrote;
    }
    bool busy() const { return job_ != Job::None; }

private:
    sdlog::LogReader *reader() const { return reader_; }
    enum class Job : uint8_t { None, List, File, Copied, Refused };

    static bool hexDigit(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); }
    static bool number(const char *text, uint64_t &value) {
        value = 0;
        if (*text == '\0' || strlen(text) > 10) return false;
        for (; *text != '\0'; ++text) {
            if (*text < '0' || *text > '9') return false;
            value = value * 10 + static_cast<uint64_t>(*text - '0');
        }
        return true;
    }

    void command(uint32_t nowMs) {
        if (strcmp(line_, "STOP") == 0) return end();
        // The words are separated by exactly one space.
        char *words[5] = {line_};
        size_t count = 1;
        for (char *c = line_; *c != '\0'; ++c) {
            if (*c != ' ') continue;
            if (count == 5) return;
            *c = '\0';
            words[count++] = c + 1;
        }
        const Job job = strcmp(words[0], "LIST") == 0 ? Job::List : strcmp(words[0], "READ") == 0 ? Job::File :
                        strcmp(words[0], "DONE") == 0 ? Job::Copied : Job::None;
        if (job == Job::None || count != (job == Job::List ? 2U : 4U)) return;
        if (strlen(words[1]) != 2 || !hexDigit(words[1][0]) || !hexDigit(words[1][1])) return;
        uint64_t from = 0;
        if (job != Job::List && (!number(words[3], from) || *words[2] == '\0' || strlen(words[2]) >= sizeof(name_))) return;
        end(); // the PC asks for something else
        memcpy(tag_, words[1], sizeof(tag_));
        snprintf(name_, sizeof(name_), "%s", job == Job::List ? "" : words[2]);
        number_ = from;
        offset_ = job == Job::File ? from : 0;
        startMs_ = roomMs_ = nowMs;
        job_ = job;
    }

    void end() {
        if (claimed_) {
            reader()->close();
            reader()->leave();
            wakeCard_(); // to close its file
        }
        claimed_ = asked_ = false;
        job_ = Job::None;
        held_ = used_ = 0;
    }

    void say(CapturePort &port, const char *body) {
        char line[CAPTURE_LINE_SIZE];
        const int size = snprintf(line, sizeof(line), "$%s*%04X\n", body, static_cast<unsigned>(captureCrc(body, strlen(body))));
        port.write(line, static_cast<size_t>(size));
    }
    bool finish(CapturePort &port, const char *refusal) {
        char body[48];
        if (refusal != nullptr) snprintf(body, sizeof(body), "L,%s,NO,%s", tag_, refusal);
        else snprintf(body, sizeof(body), "L,%s,END,%llu", tag_, static_cast<unsigned long long>(offset_));
        say(port, body);
        end();
        return true;
    }

    // One line. false: nothing to send yet.
    bool step(CapturePort &port, uint32_t nowMs) {
        using namespace sdlog;
        if (reader() == nullptr) return finish(port, "card");
        if (job_ == Job::File && !engineOff_()) return finish(port, "engine");
        const bool late = nowMs - startMs_ >= CARD_WAIT_MS;
        if (!claimed_) {
            claimed_ = reader()->claim();
            if (!claimed_) return late && finish(port, "taken");
        }
        if (!asked_) {
            asked_ = reader()->ask(job_ == Job::List ? ReadWant::List : job_ == Job::File ? ReadWant::File : ReadWant::Copied, name_, number_);
            if (!asked_) return late && finish(port, "card"); // the card task is still ending the one before
            wakeCard_();
            startMs_ = nowMs;
        }
        if (used_ == held_) {
            const ReadNext next = reader()->next(block_, held_);
            used_ = 0;
            if (next != ReadNext::Block) held_ = 0;
            if (next == ReadNext::Wait) return late && finish(port, "card");
            if (next == ReadNext::End) {
                const ReadEnd why = reader()->ended();
                return finish(port, why == ReadEnd::Done ? nullptr : why == ReadEnd::NotFound ? "file" :
                                    why == ReadEnd::Busy ? "busy" : why == ReadEnd::Size ? "size" : "card");
            }
        }
        const size_t left = held_ - used_, size = left < RAW_BYTES ? left : RAW_BYTES;
        char body[CAPTURE_LINE_SIZE];
        const int head = snprintf(body, sizeof(body), "L,%s,%llX,", tag_, static_cast<unsigned long long>(offset_));
        base64(body + head, reinterpret_cast<const uint8_t *>(block_) + used_, size);
        say(port, body);
        used_ += size;
        offset_ += size;
        startMs_ = nowMs;
        if (used_ == held_) reader()->release();
        return true;
    }

    static void base64(char *out, const uint8_t *data, size_t size) {
        constexpr char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (size_t i = 0; i < size; i += 3) {
            const uint32_t three = static_cast<uint32_t>(data[i]) << 16 | (i + 1 < size ? static_cast<uint32_t>(data[i + 1]) << 8 : 0U) |
                                   (i + 2 < size ? data[i + 2] : 0U);
            *out++ = LETTERS[three >> 18];
            *out++ = LETTERS[(three >> 12) & 63];
            *out++ = i + 1 < size ? LETTERS[(three >> 6) & 63] : '=';
            *out++ = i + 2 < size ? LETTERS[three & 63] : '=';
        }
        *out = '\0';
    }

    std::atomic<sdlog::LogReader *> reader_{nullptr}; // written once, from setup()
    bool (*engineOff_)() = nullptr;
    void (*wakeCard_)() = nullptr;
    char line_[80] = "";
    size_t length_ = 0;
    Job job_ = Job::None;
    char tag_[3] = "", name_[SHOT_NAME_SIZE] = "";
    uint64_t number_ = 0, offset_ = 0;
    bool claimed_ = false, asked_ = false;
    const char *block_ = nullptr;
    size_t held_ = 0, used_ = 0;
    uint32_t startMs_ = 0, roomMs_ = 0;
};
