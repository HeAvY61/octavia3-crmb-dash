#pragma once

#include <mutex>
#include <stddef.h>
#include <stdint.h>

#include "http_exchange.h"
#include "sha256.h"

/*
 * A new version sent by the PC: pc_app/docs/NETWORK_EN.md, section 7. Nothing is received before
 * the user presses "Install". It is written in the free place, next to the program that runs, and
 * it is started only if its SHA-256 is the announced one and the version written inside it is the
 * announced one, for this board. Then it has to prove itself: src/start_guard.h.
 *
 * Used by the interface and by the server, so it has its own lock.
 * No Arduino dependency: tests/test_firmware_update.cpp.
 */

// Written inside every program, so that a file can be recognised: OCTAVIA3-DASH;board=...;version=...;
constexpr char FIRMWARE_BOARD[] = "ws-s3-lcd-5b";
constexpr size_t FIRMWARE_VERSION_SIZE = 17; // "V" and at most 15 others, with the final zero

// Receiving: in the memory, the flash is not touched. Writing: in the flash, with the screen dark.
enum class UpdateState : uint8_t { None, Offered, Accepted, Refused, Receiving, Writing, Failed, Trial };
const char *updateStateName(UpdateState state); // for the PC

struct UpdateView {
    UpdateState state = UpdateState::None;
    char version[FIRMWARE_VERSION_SIZE] = "";
    uint32_t bytes = 0, received = 0;
};

// The free place for a program, and the memory where all of it waits before it is written there.
class FirmwareSlot {
public:
    virtual uint32_t room() = 0;
    virtual char *hold(uint32_t bytes) = 0; // nullptr: not enough memory
    virtual void letGo() = 0;
    // Writes what is held, checks it and starts it at the next restart. The whole program
    // stands still again and again meanwhile, so it waits first for the screen to say so.
    virtual bool install(uint32_t bytes) = 0;

protected:
    ~FirmwareSlot() = default;
};

// Looks for a short text in a long stream, wherever the stream is cut.
class TextFinder {
public:
    void begin(const char *text);
    void read(const char *data, size_t size);
    bool found() const { return found_; }

private:
    static constexpr size_t MAX = 80;
    char text_[MAX] = "";
    uint8_t back_[MAX] = {}; // where to go on after a difference
    size_t length_ = 0, at_ = 0;
    bool found_ = false;
};

class FirmwareUpdate {
public:
    static constexpr uint32_t OFFER_MS = 300000, ACCEPTED_MS = 60000;
    static constexpr size_t PART = 4096;

    // trial: this start is the first one of a version just installed.
    void begin(FirmwareSlot &slot, const char *version, bool trial);
    void kept(); // the new version has proved itself

    // The PC. These return the word of the refusal, or nullptr. sha256: 64 small hex digits.
    const char *offer(const char *version, const char *board, uint32_t bytes, const char *sha256, bool engineOff, uint32_t nowMs);
    void cancel();
    // What PUT is signed with: the announced SHA-256. false: nothing was accepted on the screen.
    bool expected(char (&sha256)[SHA256_TEXT], uint32_t nowMs);
    // engineOff is asked before each part. After nullptr the board has to be restarted.
    const char *receive(HttpExchange &http, bool (*engineOff)(void *), void *context, uint32_t nowMs);

    // The user.
    void answer(bool install, uint32_t nowMs);
    UpdateView view(uint32_t nowMs);

private:
    void expire(uint32_t nowMs);
    const char *receiveAll(HttpExchange &http, char *program, bool (*engineOff)(void *), void *context);
    bool busy() const { return state_.state == UpdateState::Receiving || state_.state == UpdateState::Writing || state_.state == UpdateState::Trial; }
    void set(UpdateState state, uint32_t nowMs) { state_.state = state; sinceMs_ = nowMs; }

    std::mutex lock_;
    FirmwareSlot *slot_ = nullptr;
    UpdateView state_;
    uint32_t sinceMs_ = 0;
    char sha256_[SHA256_TEXT] = "";
};
