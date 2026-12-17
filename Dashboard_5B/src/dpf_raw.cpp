#include "dpf_raw.h"

#include <stdio.h>

void formatDpfRaw(char *out, size_t size, bool available, int32_t raw, float scale) {
    if (!available) snprintf(out, size, "--");
    else if (scale <= 0.0f || scale == 1.0f) snprintf(out, size, "%ld", static_cast<long>(raw));
    else snprintf(out, size, "%.1f", static_cast<double>(static_cast<float>(raw) * scale));
}

bool DpfRawOffset::update(bool stopped, bool hasRaw, int16_t raw, uint32_t rawAtMs) {
    if (!stopped) {
        done_ = false;
        readings_ = 0;
        return false;
    }
    if (!hasRaw) {
        readings_ = 0;
        return false;
    }
    if (readings_ > 0 && rawAtMs == lastMs_) return false;

    const int16_t lowest = raw < lowest_ ? raw : lowest_;
    const int16_t highest = raw > highest_ ? raw : highest_;
    if (readings_ == 0 || static_cast<uint32_t>(rawAtMs - lastMs_) > MAX_GAP_MS ||
        static_cast<int32_t>(highest) - lowest > TOLERANCE) {
        readings_ = 1;
        lowest_ = highest_ = raw;
        sum_ = raw;
        count_ = 1;
        firstMs_ = lastMs_ = rawAtMs;
        return false;
    }
    lowest_ = lowest;
    highest_ = highest;
    if (readings_ < UINT8_MAX) ++readings_;
    sum_ += raw;
    ++count_;
    lastMs_ = rawAtMs;
    if (readings_ < MIN_READINGS || static_cast<uint32_t>(rawAtMs - firstMs_) < STABLE_MS) return false;

    readings_ = 0; // the next window
    // All readings are lowest or lowest + 1: take the more frequent one.
    const int32_t above = sum_ - static_cast<int32_t>(lowest_) * count_;
    const int16_t learned = static_cast<int16_t>(2 * above > count_ ? highest_ : lowest_);
    if (!possible(learned)) return false;
    const int32_t difference = static_cast<int32_t>(learned) - value_;
    const bool changed = !measured_ || (done_ ? difference > TOLERANCE || difference < -TOLERANCE : difference != 0);
    done_ = true;
    if (!changed) return false;
    value_ = learned;
    measured_ = true;
    return true;
}
