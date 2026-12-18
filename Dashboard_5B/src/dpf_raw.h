#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>

/*
 * DPF differential pressure from 22 14F5, as raw numbers.
 *
 * On this car (CRMB, 2026-12-15) the ECU answers 22 14F5 also without the
 * extended session: 5 with the engine stopped, 15 at 770 rpm, 42-47 at 2000 rpm.
 * So it behaves like the differential pressure with a zero offset of about 5.
 *
 * V12.8: 1 hPa per unit. VCDS showed on this car 45 hPa read, 40 hPa corrected and
 * an offset of 5 hPa, and 15 hPa at idle, where the board read 15-16. The two were
 * not read at the same moment, so the value stays marked "unconfirmed".
 * Only the corrected value (read minus offset) is compared with the limits.
 *
 * V12.9: the offset starts at 5 hPa, the value VCDS showed, and is replaced by our own
 * measurement with the engine stopped, whenever that one is different: on 2026-12-15 the
 * ECU gave 5 for minutes after a drive, but 0 before the next one. The offset kept by the
 * ECU (VCDS IDE00428) is a different value, which we cannot read yet.
 *
 * No Arduino dependency: tests/test_dpf_raw.cpp.
 */

// The only place for the scale, in hPa per unit. 0 = unknown: raw numbers without
// a unit, which never enter the DPF verdict.
constexpr float DPF_RAW_HPA_PER_UNIT = 1.0f;

// Read minus offset, in hPa.
constexpr float dpfCorrectedHpa(int16_t raw, int16_t offset) {
    return static_cast<float>(static_cast<int32_t>(raw) - offset) * DPF_RAW_HPA_PER_UNIT;
}

// "--" if not available, "42" for a scale of 0 or 1, "4.2" for a smaller unit.
void formatDpfRaw(char *out, size_t size, bool available, int32_t raw, float scale = DPF_RAW_HPA_PER_UNIT);

// Learns the value read with the engine stopped. update() runs in loop(); the
// other functions may be called from any task.
class DpfRawOffset {
public:
    static constexpr int16_t DEFAULT_VALUE = 5;
    static constexpr uint32_t STABLE_MS = 20000;
    // A longer pause between readings starts again. After a 7F 22 78 the ECU is asked again
    // only after 10 s, and outside the DPF page the value is read each ~20 s while the engine runs.
    static constexpr uint32_t MAX_GAP_MS = 60000;
    static constexpr int16_t TOLERANCE = 1;      // largest difference between readings, in units
    static constexpr uint8_t MIN_READINGS = 5;
    static constexpr int16_t MAX_OFFSET = 30;    // more is a broken sensor, not its zero
    static constexpr bool possible(int32_t value) { return value >= -MAX_OFFSET && value <= MAX_OFFSET; }

    void restore(int16_t value) { // from the stored settings
        if (!possible(value)) return;
        value_ = value;
        measured_ = true;
    }
    // stopped: the ECU answers and has just reported 0 rpm. rawAtMs: time of the
    // reading; the same time again is the same reading.
    // Returns true when a new value was learned and has to be stored. In the same stop of
    // the engine it changes again only by more than TOLERANCE, so noise is not stored.
    bool update(bool stopped, bool hasRaw, int16_t raw, uint32_t rawAtMs);

    bool measured() const { return measured_; } // false: still the default value
    int16_t value() const { return value_; }

private:
    std::atomic<int16_t> value_{DEFAULT_VALUE};
    std::atomic<bool> measured_{false};
    bool done_ = false;    // learned for this stop
    uint8_t readings_ = 0; // in the window; 0 = none
    int16_t lowest_ = 0, highest_ = 0;
    int32_t sum_ = 0, count_ = 0;
    uint32_t firstMs_ = 0, lastMs_ = 0;
};
