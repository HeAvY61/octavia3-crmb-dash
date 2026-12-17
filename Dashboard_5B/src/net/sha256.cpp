#include "sha256.h"

#include <string.h>

namespace {
constexpr uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t turn(uint32_t x, int n) { return x >> n | x << (32 - n); }
} // namespace

void Sha256::reset() {
    constexpr uint32_t START[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(state_, START, sizeof(state_));
    size_ = 0;
}

void Sha256::block(const uint8_t *data) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i, data += 4)
        w[i] = static_cast<uint32_t>(data[0]) << 24 | static_cast<uint32_t>(data[1]) << 16 | static_cast<uint32_t>(data[2]) << 8 | data[3];
    for (int i = 16; i < 64; ++i) {
        const uint32_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + w[i - 7] + (turn(a, 7) ^ turn(a, 18) ^ a >> 3) + (turn(b, 17) ^ turn(b, 19) ^ b >> 10);
    }
    uint32_t s[8];
    memcpy(s, state_, sizeof(s));
    for (int i = 0; i < 64; ++i) {
        const uint32_t e = s[4], a = s[0];
        const uint32_t one = s[7] + (turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)) + ((e & s[5]) ^ (~e & s[6])) + K[i] + w[i];
        const uint32_t two = (turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)) + ((a & s[1]) ^ (a & s[2]) ^ (s[1] & s[2]));
        memmove(s + 1, s, 7 * sizeof(uint32_t));
        s[4] += one;
        s[0] = one + two;
    }
    for (int i = 0; i < 8; ++i) state_[i] += s[i];
}

void Sha256::update(const void *data, size_t size) {
    const uint8_t *from = static_cast<const uint8_t *>(data);
    while (size > 0) {
        const size_t used = size_ % sizeof(rest_);
        if (used == 0 && size >= sizeof(rest_)) {
            block(from);
            from += sizeof(rest_);
            size -= sizeof(rest_);
            size_ += sizeof(rest_);
            continue;
        }
        const size_t part = size < sizeof(rest_) - used ? size : sizeof(rest_) - used;
        memcpy(rest_ + used, from, part);
        from += part;
        size -= part;
        size_ += part;
        if (used + part == sizeof(rest_)) block(rest_);
    }
}

void Sha256::finish(uint8_t (&out)[SHA256_BYTES]) {
    const uint64_t bits = size_ * 8;
    const uint8_t one = 0x80, zero = 0;
    update(&one, 1);
    while (size_ % sizeof(rest_) != 56) update(&zero, 1);
    uint8_t length[8];
    for (int i = 0; i < 8; ++i) length[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
    update(length, sizeof(length));
    for (size_t i = 0; i < SHA256_BYTES; ++i) out[i] = static_cast<uint8_t>(state_[i / 4] >> (24 - 8 * (i % 4)));
}

void hmacSha256(const uint8_t *key, size_t keySize, const void *text, size_t size, uint8_t (&out)[SHA256_BYTES]) {
    uint8_t pad[64] = {}, inner[SHA256_BYTES];
    Sha256 hash;
    if (keySize > sizeof(pad)) {
        hash.update(key, keySize);
        hash.finish(inner);
        memcpy(pad, inner, sizeof(inner));
        hash.reset();
    } else {
        memcpy(pad, key, keySize);
    }
    for (uint8_t &x : pad) x ^= 0x36;
    hash.update(pad, sizeof(pad));
    hash.update(text, size);
    hash.finish(inner);
    for (uint8_t &x : pad) x ^= 0x36 ^ 0x5c;
    hash.reset();
    hash.update(pad, sizeof(pad));
    hash.update(inner, sizeof(inner));
    hash.finish(out);
}

void hexText(const uint8_t *data, size_t size, char *out) {
    constexpr char DIGITS[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        *out++ = DIGITS[data[i] >> 4];
        *out++ = DIGITS[data[i] & 15];
    }
    *out = '\0';
}

bool hexBytes(const char *text, uint8_t *out, size_t size) {
    for (size_t i = 0; i < 2 * size; ++i) {
        const char c = text[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) return false; // also at the end of a short text
        out[i / 2] = static_cast<uint8_t>(i % 2 == 0 ? digit << 4 : out[i / 2] | digit);
    }
    return text[2 * size] == '\0';
}

bool sameBytes(const uint8_t *a, const uint8_t *b, size_t size) {
    uint8_t different = 0;
    for (size_t i = 0; i < size; ++i) different |= a[i] ^ b[i];
    return different == 0;
}
