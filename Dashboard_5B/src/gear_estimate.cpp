#include "gear_estimate.h"

namespace {

constexpr float MIN_SPEED_KMH = 8.0f;
constexpr float MIN_RPM = 600.0f;
// Gears V and VI differ by 19%, VI and VII of the automatic one by 19% too: the threshold must stay below half of that.
constexpr float TOLERANCE = 0.065f;
constexpr float TOLERANCE_MAX_LOW = 0.13f;   // I-III, more than 35% apart
constexpr float TOLERANCE_MAX_HIGH = 0.08f;  // IV-VI
constexpr float SPEED_STEP_KMH = 0.5f;       // the road speed comes in whole km/h
// It is not known whether the ECU rounds or drops the decimals; correct by half.
constexpr float SPEED_BIAS_KMH = 0.25f;
constexpr uint32_t MAX_BRACKET_MS = 800;     // between the engine speeds around the road speed reading
constexpr uint32_t STABLE_MS = 600;
constexpr uint8_t STABLE_PAIRS = 3;
constexpr uint32_t LOST_MS = 400;
constexpr uint32_t PAIR_MAX_AGE_MS = 1500;
// At idle, a car that is coasting passes through the ratios of the
// low gears. There, a constant road speed is required, for longer.
constexpr float IDLE_RPM = 950.0f;
constexpr uint32_t IDLE_STABLE_MS = 1500;
constexpr float IDLE_SPEED_DRIFT_KMH = 1.0f;

float absolute(float value) { return value < 0 ? -value : value; }

} // namespace

uint8_t GearEstimator::match(float ratio, float speed) const {
    const float *const table = automatic_ ? AUTOMATIC_RPM_PER_KMH : GEAR_RPM_PER_KMH;
    const uint8_t gears = automatic_ ? AUTOMATIC_GEAR_COUNT : GEAR_COUNT;
    uint8_t best = 0;
    float bestError = 1.0f;
    for (uint8_t i = 0; i < gears; ++i) {
        const float error = absolute(ratio / table[i] - 1.0f);
        if (error < bestError) { bestError = error; best = static_cast<uint8_t>(i + 1); }
    }
    const float widest = best >= 4 ? TOLERANCE_MAX_HIGH : TOLERANCE_MAX_LOW;
    const float wanted = TOLERANCE + SPEED_STEP_KMH / speed;
    return bestError <= (wanted < widest ? wanted : widest) ? best : NONE;
}

void GearEstimator::update(const GearSample &rpm, const GearSample &speed, uint32_t nowMs) {
    if (!rpm.valid || !speed.valid) return reset();
    if (paired_ && nowMs - pairMs_ >= PAIR_MAX_AGE_MS && nowMs - pairMs_ < 0x80000000u) {
        paired_ = false;
        measured_ = 0;
        candidate_ = NONE;
        shown_ = NONE;
    }
    if (!speed_.valid || speed.atMs != speed_.atMs) {
        speed_ = speed;
        speedUsed_ = false;
        if (speed.value < MIN_SPEED_KMH) { // standstill or manoeuvring: the answer disappears immediately
            speedUsed_ = true;
            measured_ = 0;
            candidate_ = NONE;
            shown_ = NONE;
        }
    }
    if (rpm_.valid && rpm.atMs == rpm_.atMs) return;
    // Engine speed and road speed arrive in turn. The engine speed at the moment of the road speed
    // reading lies between the two readings around it; otherwise acceleration would distort the ratio.
    const GearSample before = rpm_;
    rpm_ = rpm;
    if (speedUsed_ || !before.valid) return;
    const uint32_t bracket = rpm.atMs - before.atMs;
    const uint32_t offset = speed_.atMs - before.atMs;
    if (offset > bracket) { // the road speed is outside the interval
        if (bracket > MAX_BRACKET_MS) speedUsed_ = true;
        return;
    }
    speedUsed_ = true;
    if (bracket == 0 || bracket > MAX_BRACKET_MS) return;
    pair(before.value + (rpm.value - before.value) * static_cast<float>(offset) / static_cast<float>(bracket),
         speed_.value, speed_.atMs);
}

void GearEstimator::pair(float rpm, float speed, uint32_t atMs) {
    paired_ = true;
    pairMs_ = atMs;
    measured_ = rpm / speed;
    const float centered = speed + SPEED_BIAS_KMH;
    const uint8_t found = rpm < MIN_RPM ? NONE : match(rpm / centered, centered);
    const bool idle = rpm < IDLE_RPM;
    const bool drifted = idle && absolute(speed - sinceSpeed_) > IDLE_SPEED_DRIFT_KMH;
    if (found != candidate_ || drifted) {
        candidate_ = found;
        count_ = 0;
        sinceMs_ = atMs;
        sinceSpeed_ = speed;
    }
    if (!idle) sinceSpeed_ = speed;
    if (count_ < STABLE_PAIRS) ++count_;
    if (found != NONE && found == shown_ && !drifted) matchedMs_ = atMs;
    if (found != NONE && found != shown_ && count_ >= STABLE_PAIRS &&
        atMs - sinceMs_ >= (idle ? IDLE_STABLE_MS : STABLE_MS)) {
        shown_ = found;
        matchedMs_ = atMs;
    } else if (shown_ != NONE && atMs - matchedMs_ >= LOST_MS) {
        shown_ = NONE;
    }
}
