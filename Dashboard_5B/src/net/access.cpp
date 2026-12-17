#include "access.h"

#include <stdio.h>
#include <string.h>

namespace {

constexpr size_t SIGNED_TEXT = 640; // the longest address accepted is under 512

// Only digits, and it fits: the PC signs the same text that is compared here as a number.
bool readCount(const char *text, uint64_t &value) {
    value = 0;
    size_t digits = 0;
    for (; *text >= '0' && *text <= '9' && digits < 19; ++text, ++digits) value = value * 10 + static_cast<uint64_t>(*text - '0');
    return digits > 0 && *text == '\0';
}

} // namespace

void Access::begin(uint32_t boot, const uint8_t *key) {
    std::lock_guard<std::mutex> guard(lock_);
    snprintf(boot_, sizeof(boot_), "%08lX", static_cast<unsigned long>(boot));
    paired_ = key != nullptr;
    if (paired_) memcpy(key_, key, sizeof(key_));
    else memset(key_, 0, sizeof(key_));
    lastCount_ = 0;
    tries_ = 0;
}

bool Access::paired() const {
    std::lock_guard<std::mutex> guard(lock_);
    return paired_;
}

void Access::forget() {
    std::lock_guard<std::mutex> guard(lock_);
    paired_ = false;
    memset(key_, 0, sizeof(key_));
}

uint64_t Access::lastCount() const {
    std::lock_guard<std::mutex> guard(lock_);
    return lastCount_;
}

// ---- Pairing ---------------------------------------------------------------

void Access::openPairing(uint32_t random, uint32_t nowMs) {
    std::lock_guard<std::mutex> guard(lock_);
    snprintf(code_, sizeof(code_), "%06lu", static_cast<unsigned long>(random % 1000000UL));
    tries_ = PAIRING_TRIES;
    openedMs_ = nowMs;
}

void Access::closePairing() {
    std::lock_guard<std::mutex> guard(lock_);
    tries_ = 0;
    memset(code_, 0, sizeof(code_));
}

bool Access::pairingOpen(uint32_t nowMs) const {
    std::lock_guard<std::mutex> guard(lock_);
    return open(nowMs);
}

bool Access::pairing(uint32_t nowMs, char (&code)[CODE_DIGITS + 1], uint32_t &leftMs) const {
    std::lock_guard<std::mutex> guard(lock_);
    if (!open(nowMs)) return false;
    memcpy(code, code_, sizeof(code_));
    leftMs = PAIRING_MS - (nowMs - openedMs_);
    return true;
}

const char *Access::pair(const char *code, const uint8_t (&newKey)[SHA256_BYTES], uint32_t nowMs) {
    std::lock_guard<std::mutex> guard(lock_);
    if (!open(nowMs)) return "closed";
    if (strlen(code) != CODE_DIGITS || !sameBytes(reinterpret_cast<const uint8_t *>(code), reinterpret_cast<const uint8_t *>(code_), CODE_DIGITS)) {
        --tries_;
        return "code";
    }
    tries_ = 0;
    memcpy(key_, newKey, sizeof(key_));
    paired_ = true;
    return nullptr;
}

// ---- Signature -------------------------------------------------------------

const char *Access::check(const char *method, const char *target, const char *count, const char *sign, const char *digest) {
    uint64_t number = 0;
    uint8_t given[SHA256_BYTES], good[SHA256_BYTES];
    if (!readCount(count, number) || !hexBytes(sign, given, sizeof(given))) return "key";
    std::lock_guard<std::mutex> guard(lock_);
    if (!paired_) return "key";
    char text[SIGNED_TEXT];
    const int size = snprintf(text, sizeof(text), "%s\n%s\n%s\n%s\n%s", method, target, boot_, count, digest);
    if (size < 0 || static_cast<size_t>(size) >= sizeof(text)) return "key";
    hmacSha256(key_, sizeof(key_), text, static_cast<size_t>(size), good);
    if (!sameBytes(given, good, sizeof(good))) return "key";
    if (number <= lastCount_) return "count";
    lastCount_ = number;
    return nullptr;
}
