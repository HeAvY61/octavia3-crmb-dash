#include "drag_settle.h"

bool DragSettle::update(uint8_t level, bool pressed, uint32_t nowMs) {
    if (!moving(nowMs) || level != level_) { // a new touch, or the finger has moved
        level_ = level;
        sinceMs_ = nowMs;
        shown_ = false;
    }
    pressed_ = pressed;
    seenMs_ = nowMs;
    if (!pressed) return true;
    if (shown_ || static_cast<uint32_t>(nowMs - sinceMs_) < SETTLE_MS) return false;
    shown_ = true;
    return true;
}
