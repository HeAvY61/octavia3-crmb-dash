#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * SHA-256 and HMAC-SHA256, the same code on the board and in the PC tests, so what is tested
 * is what runs. No Arduino dependency: tests/test_access.cpp.
 */
constexpr size_t SHA256_BYTES = 32;
constexpr size_t SHA256_TEXT = 2 * SHA256_BYTES + 1; // small hex digits and the final zero

class Sha256 {
public:
    Sha256() { reset(); }
    void reset();
    void update(const void *data, size_t size);
    void finish(uint8_t (&out)[SHA256_BYTES]); // then reset() before another use

private:
    void block(const uint8_t *data);

    uint32_t state_[8];
    uint8_t rest_[64];
    uint64_t size_;
};

void hmacSha256(const uint8_t *key, size_t keySize, const void *text, size_t size, uint8_t (&out)[SHA256_BYTES]);
// Two digits for each byte; out needs 2 * size + 1.
void hexText(const uint8_t *data, size_t size, char *out);
// false unless the text is exactly 2 * size small hex digits.
bool hexBytes(const char *text, uint8_t *out, size_t size);
// Takes the same time whatever is different.
bool sameBytes(const uint8_t *a, const uint8_t *b, size_t size);
