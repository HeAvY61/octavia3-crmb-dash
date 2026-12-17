#include "smooth_needle.h"

void SmoothNeedle::reading(float value, uint32_t atMs) {
    if (count_ != 0 && atMs == points_[0].atMs) return;
    if (count_ != 0) {
        uint32_t gap = atMs - points_[0].atMs;
        if (gap > MAX_MOVE_MS) { // the value was constant, as far as we know
            gap = MAX_MOVE_MS;
            points_[0].atMs = atMs - MAX_MOVE_MS;
            count_ = 1;
        } else {
            const float wanted = static_cast<float>(gap) * 1.15f;
            delay_ += (wanted - delay_) / 8.0f;
            if (delay_ < MIN_DELAY_MS) delay_ = MIN_DELAY_MS;
        }
    }
    for (uint8_t i = KEPT - 1; i > 0; --i) points_[i] = points_[i - 1];
    points_[0].value = value;
    points_[0].atMs = atMs;
    if (count_ < KEPT) ++count_;
}

void SmoothNeedle::jump(float value) {
    count_ = 0;
    rest_ = value;
}

float SmoothNeedle::at(uint32_t nowMs) const {
    if (count_ == 0) return rest_;
    const uint32_t moment = nowMs - static_cast<uint32_t>(delay_);
    for (uint8_t i = 0; i < count_; ++i) {
        const int32_t after = static_cast<int32_t>(moment - points_[i].atMs);
        if (after < 0) continue;
        if (i == 0) return points_[0].value;
        const float length = static_cast<float>(points_[i - 1].atMs - points_[i].atMs);
        return points_[i].value + (points_[i - 1].value - points_[i].value) * static_cast<float>(after) / length;
    }
    return points_[count_ - 1].value;
}
