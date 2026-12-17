#pragma once

#include <stdint.h>

/*
 * Gear calculated from engine speed and road speed, for the 6-speed manual
 * gearbox and, since V13.7, for the 7-speed DSG. No Arduino: it is tested on a PC (tests/test_gear_estimate.cpp).
 *
 * Shows the ratio that links the engine to the wheels at that moment, not the position
 * of the lever. With the clutch pressed, when coasting, at standstill or below 8 km/h
 * there is no answer. When in doubt it returns NONE ("-"), never an assumed gear.
 *
 * The ratios are constants and do not correct themselves: a wrongly learned factor
 * would turn one gear into another. The measured ratio goes to the log, to be compared
 * with GEAR_RPM_PER_KMH after the first drive.
 */
constexpr uint8_t GEAR_COUNT = 6;
constexpr uint8_t AUTOMATIC_GEAR_COUNT = 7;
constexpr float GEAR_WHEEL_M = 1.955f;      // rolling circumference, 205/55 R16 or 225/45 R17
constexpr float GEAR_AXLE_LOW = 3.450f;     // I-IV, 02Q front-wheel drive; measured on one car within 2 %
constexpr float GEAR_AXLE_HIGH = 2.760f;    // V-VI
constexpr float gearRpmPerKmh(float ratio, float axle) { return ratio * axle * 1000.0f / (60.0f * GEAR_WHEEL_M); }
constexpr float GEAR_RPM_PER_KMH[GEAR_COUNT] = {
    gearRpmPerKmh(3.77f, GEAR_AXLE_LOW), gearRpmPerKmh(1.96f, GEAR_AXLE_LOW),
    gearRpmPerKmh(1.26f, GEAR_AXLE_LOW), gearRpmPerKmh(0.87f, GEAR_AXLE_LOW),
    gearRpmPerKmh(0.86f, GEAR_AXLE_HIGH), gearRpmPerKmh(0.72f, GEAR_AXLE_HIGH),
};
// The DSG with dry clutches. Measured on a 1.6 TDI on 2026-12-17: each gear is within 1% of these
// (the first one within 4%, it was driven for a few seconds only). The factors hold the wheel too.
constexpr float AUTOMATIC_LOW = 41.4f;      // I-IV
constexpr float AUTOMATIC_HIGH = 29.4f;     // V-VII
constexpr float AUTOMATIC_RPM_PER_KMH[AUTOMATIC_GEAR_COUNT] = {
    3.500f * AUTOMATIC_LOW, 2.087f * AUTOMATIC_LOW, 1.343f * AUTOMATIC_LOW, 0.933f * AUTOMATIC_LOW,
    0.974f * AUTOMATIC_HIGH, 0.778f * AUTOMATIC_HIGH, 0.653f * AUTOMATIC_HIGH,
};

struct GearSample {
    bool valid = false; // false: missing or too old
    float value = 0;
    uint32_t atMs = 0;  // the moment it was received
};

class GearEstimator {
public:
    static constexpr uint8_t NONE = 0;

    void reset() {
        const bool automatic = automatic_;
        *this = GearEstimator();
        automatic_ = automatic;
    }
    // Which gearbox it is; a change starts from the beginning.
    void setAutomatic(bool automatic) {
        if (automatic == automatic_) return;
        automatic_ = automatic;
        reset();
    }
    bool automatic() const { return automatic_; }
    // Called as often as you like with the latest values; it works only when a new one arrives.
    void update(const GearSample &rpm, const GearSample &speed, uint32_t nowMs);
    uint8_t gear() const { return shown_; }
    // The last measured ratio, rpm per km/h; 0 = there is no recent one.
    float measured() const { return measured_; }

private:
    void pair(float rpm, float speed, uint32_t atMs);

    uint8_t match(float ratio, float speed) const;

    bool automatic_ = false;
    GearSample rpm_, speed_; // the last values seen
    bool speedUsed_ = true;
    bool paired_ = false;
    uint32_t pairMs_ = 0;
    float measured_ = 0;
    uint8_t candidate_ = NONE;
    uint8_t count_ = 0;       // consecutive pairs with the same gear
    uint32_t sinceMs_ = 0;    // the first of them
    float sinceSpeed_ = 0;
    uint32_t matchedMs_ = 0;  // the last pair that matched the displayed gear
    volatile uint8_t shown_ = NONE;
};
