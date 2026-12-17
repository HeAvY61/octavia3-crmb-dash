#pragma once

#include <stddef.h>
#include <stdint.h>

namespace obd {

// One log line in a fixed buffer. No snprintf("%f"), which may allocate memory.
class Line {
public:
    Line &text(const char *s) {
        while (*s != '\0') put(*s++);
        return *this;
    }
    Line &hex(uint8_t value) {
        static const char digits[] = "0123456789ABCDEF";
        put(digits[value >> 4]);
        put(digits[value & 0x0F]);
        return *this;
    }
    Line &hex16(uint16_t value) { return hex(static_cast<uint8_t>(value >> 8)).hex(static_cast<uint8_t>(value & 0xFF)); }
    Line &bytes(const uint8_t *data, uint8_t length) { // each byte with a leading space
        for (uint8_t i = 0; i < length; ++i) text(" ").hex(data[i]);
        return *this;
    }
    Line &number(float value, uint8_t decimals) {
        int32_t scale = 1;
        for (uint8_t i = 0; i < decimals; ++i) scale *= 10;
        int32_t scaled = static_cast<int32_t>(value * static_cast<float>(scale) + (value < 0 ? -0.5f : 0.5f));
        if (scaled < 0) { put('-'); scaled = -scaled; }
        integer(scaled / scale);
        if (decimals > 0) put('.');
        for (int32_t digit = scale / 10; digit > 0; digit /= 10) put(static_cast<char>('0' + scaled / digit % 10));
        return *this;
    }
    Line &integer(int32_t value) {
        if (value < 0) { put('-'); value = -value; }
        int32_t divisor = 1;
        while (value / divisor >= 10) divisor *= 10;
        for (; divisor > 0; divisor /= 10) put(static_cast<char>('0' + value / divisor % 10));
        return *this;
    }
    const char *c_str() const { return buffer_; }

private:
    void put(char c) {
        if (used_ + 1 >= sizeof(buffer_)) return;
        buffer_[used_++] = c;
        buffer_[used_] = '\0';
    }
    char buffer_[128] = {};
    size_t used_ = 0;
};

} // namespace obd
