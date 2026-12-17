#pragma once

#include <mutex>
#include <stddef.h>
#include <stdint.h>

#include "sha256.h"

/*
 * Who may ask: the pairing with a code of 6 digits and the signature of each request.
 * pc_app/docs/NETWORK_EN.md, sections 3 and 4. The same rules on the PC: pc_app/app/board_api.py.
 *
 * Used by the interface (the code) and by the server (the requests), so it has its own lock.
 * The key and the code leave this class only in the answer to a pairing and on the screen.
 *
 * No Arduino dependency: tests/test_access.cpp.
 */
class Access {
public:
    static constexpr uint32_t PAIRING_MS = 120000;
    static constexpr uint8_t PAIRING_TRIES = 5;
    static constexpr size_t CODE_DIGITS = 6;

    // boot: the random number of this start, as in the START record. key: nullptr = no PC is paired.
    void begin(uint32_t boot, const uint8_t *key);
    const char *boot() const { return boot_; }
    bool paired() const;
    void forget();

    // The code on the screen. random: from the random number generator of the chip.
    void openPairing(uint32_t random, uint32_t nowMs);
    void closePairing();
    // false: closed. Otherwise the code and the time left.
    bool pairing(uint32_t nowMs, char (&code)[CODE_DIGITS + 1], uint32_t &leftMs) const;
    bool pairingOpen(uint32_t nowMs) const;

    // These two return the word of the refusal, or nullptr. newKey replaces the old one.
    const char *pair(const char *code, const uint8_t (&newKey)[SHA256_BYTES], uint32_t nowMs);
    // digest: the SHA-256 of the body, in hex digits. count and sign: the two headers.
    const char *check(const char *method, const char *target, const char *count, const char *sign, const char *digest);
    uint64_t lastCount() const;

private:
    bool open(uint32_t nowMs) const { return tries_ > 0 && nowMs - openedMs_ < PAIRING_MS; }

    mutable std::mutex lock_;
    char boot_[9] = "00000000";
    bool paired_ = false;
    uint8_t key_[SHA256_BYTES] = {};
    uint64_t lastCount_ = 0;
    char code_[CODE_DIGITS + 1] = "";
    uint8_t tries_ = 0; // left; 0 = closed
    uint32_t openedMs_ = 0;
};
