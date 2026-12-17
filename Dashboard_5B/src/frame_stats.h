#pragma once

#include <stdint.h>

/*
 * V13: how long the pictures take to draw, for the Sistem page and the USB log. Only a
 * measurement; it changes nothing. No Arduino dependency: tests/test_frame_stats.cpp.
 */
class FrameStats {
public:
    static constexpr uint32_t WINDOW_MS = 2000;

    void frame(uint32_t drawMs, uint32_t nowMs);
    void update(uint32_t nowMs); // also when nothing is drawn
    void resetWorst() { worstMs_ = 0; }

    float perSecond() const { return perSecond_; } // pictures, in the last window
    float averageMs() const { return averageMs_; }
    uint32_t worstMs() const { return worstMs_; }  // since resetWorst()

private:
    bool started_ = false;
    uint32_t windowMs_ = 0, frames_ = 0, sumMs_ = 0, worstMs_ = 0;
    float perSecond_ = 0, averageMs_ = 0;
};
