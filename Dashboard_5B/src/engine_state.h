#pragma once

#include <stdint.h>

/*
 * "The engine is stopped", for what must not happen while driving: copying files over Wi-Fi and
 * installing a version.
 *
 * The rpm decides while it is read. Without it, only a bus on which nobody speaks counts, so
 * Listening (other devices speak, we ask nothing) never counts. In a parked car the bus sleeps
 * and our requests are not acknowledged, just as with a broken wire on the road: the last rpm
 * tells them apart, and after a running engine the silence must last much longer.
 *
 * No Arduino dependency: tests/test_firmware_update.cpp.
 */
class EngineWatch {
public:
    static constexpr uint32_t FRESH_RPM_MS = 5000;
    static constexpr uint32_t PARKED_MS = 5000;          // after 0 rpm
    static constexpr uint32_t NEVER_HEARD_MS = 30000;    // no rpm since the start of the board
    static constexpr uint32_t LOST_MS = 10 * 60 * 1000;  // the engine was running

    // silentMs: without any frame, from anybody.
    void update(uint32_t nowMs, bool hasRpm, float rpm, bool canRunning, uint32_t silentMs) {
        if (hasRpm) {
            heard_ = true;
            rpm_ = rpm;
            rpmMs_ = nowMs;
        }
        if (heard_ && nowMs - rpmMs_ < FRESH_RPM_MS) off_ = rpm_ == 0;
        else off_ = canRunning && silentMs >= (!heard_ ? NEVER_HEARD_MS : rpm_ == 0 ? PARKED_MS : LOST_MS);
    }
    bool off() const { return off_; }

private:
    bool heard_ = false, off_ = false;
    float rpm_ = 0;
    uint32_t rpmMs_ = 0;
};
