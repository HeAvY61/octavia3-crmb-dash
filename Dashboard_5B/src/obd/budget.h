#pragma once

#include <stdint.h>

namespace obd {

struct Budget { uint8_t used = 0; uint32_t atMs = 0; };

// At most burst lines at once, then one every periodMs: the serial port is not flooded.
inline bool spend(Budget &budget, uint32_t nowMs, uint8_t burst, uint32_t periodMs) {
    const uint32_t earned = static_cast<uint32_t>(nowMs - budget.atMs) / periodMs;
    if (earned >= budget.used) {
        budget.used = 0;
        budget.atMs = nowMs;
    } else {
        budget.used = static_cast<uint8_t>(budget.used - earned);
        budget.atMs += earned * periodMs;
    }
    if (budget.used >= burst) return false;
    ++budget.used;
    return true;
}

} // namespace obd
