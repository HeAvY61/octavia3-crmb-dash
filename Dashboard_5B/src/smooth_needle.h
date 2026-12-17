#pragma once

#include <stdint.h>

/*
 * V13: the needle of the rev counter. The ECU gives about 10 readings each second, and the
 * arc jumped from one to the next. Here the needle shows the rpm of a moment ago: a little
 * over the usual time between two readings, ~0.12 s, so that it is always between two known
 * values and moves evenly, also when the readings come a little early or late. The digits do
 * not wait.
 *
 * No Arduino dependency: tests/test_smooth_needle.cpp.
 */
class SmoothNeedle {
public:
    static constexpr uint32_t MAX_MOVE_MS = 250; // after a long pause the new value is reached in this time

    // atMs: when the value was received; the same time again is the same reading.
    void reading(float value, uint32_t atMs);
    void jump(float value); // no movement: another page, no value
    float at(uint32_t nowMs) const;
    uint32_t delayMs() const { return static_cast<uint32_t>(delay_); }

private:
    static constexpr uint8_t KEPT = 5;
    static constexpr float FIRST_DELAY_MS = 120, MIN_DELAY_MS = 60;
    struct Point { float value = 0; uint32_t atMs = 0; };
    Point points_[KEPT]; // the newest first
    uint8_t count_ = 0;
    float rest_ = 0;     // without readings
    float delay_ = FIRST_DELAY_MS;
};
