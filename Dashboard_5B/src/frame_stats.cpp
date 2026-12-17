#include "frame_stats.h"

void FrameStats::frame(uint32_t drawMs, uint32_t nowMs) {
    update(nowMs);
    ++frames_;
    sumMs_ += drawMs;
    if (drawMs > worstMs_) worstMs_ = drawMs;
}

void FrameStats::update(uint32_t nowMs) {
    if (!started_) {
        started_ = true;
        windowMs_ = nowMs;
        return;
    }
    const uint32_t elapsed = nowMs - windowMs_;
    if (elapsed < WINDOW_MS) return;
    perSecond_ = frames_ * 1000.0f / static_cast<float>(elapsed);
    averageMs_ = frames_ == 0 ? 0.0f : static_cast<float>(sumMs_) / static_cast<float>(frames_);
    frames_ = sumMs_ = 0;
    windowMs_ = nowMs;
}
