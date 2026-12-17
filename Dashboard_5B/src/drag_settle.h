#pragma once

#include <stdint.h>

/*
 * A level changed with the finger, when showing it is slow. Without the wire for the light
 * every change of brightness draws the whole screen again (about 0.3 s), so the slider
 * could not follow the finger. The slider moves at once; the light changes when the finger
 * rests for SETTLE_MS or is lifted.
 * No Arduino dependency: tests/test_drag_settle.cpp.
 */
class DragSettle {
public:
    static constexpr uint32_t SETTLE_MS = 250;
    static constexpr uint32_t LOST_MS = 1000; // no news of the finger: another page opened

    // At each reading of the finger. true: show the level now; once for each level.
    bool update(uint8_t level, bool pressed, uint32_t nowMs);
    // The finger is on the slider; nobody else may change the light.
    bool moving(uint32_t nowMs) const { return pressed_ && static_cast<uint32_t>(nowMs - seenMs_) < LOST_MS; }

private:
    bool pressed_ = false, shown_ = false;
    uint8_t level_ = 0;
    uint32_t sinceMs_ = 0, seenMs_ = 0;
};
