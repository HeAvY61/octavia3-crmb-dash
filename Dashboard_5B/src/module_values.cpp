#include "module_values.h"

namespace {

constexpr uint8_t OFFSETS[] = {2, 1};
constexpr uint8_t NO_VALUE = 0xFF;

} // namespace

bool clusterOilC(uint8_t raw, float &celsius) {
    if (raw == NO_VALUE) return false;
    const int value = static_cast<int>(raw) - 58;
    if (value < -40 || value > 170) return false;
    celsius = static_cast<float>(value);
    return true;
}

void GearboxGear::update(uint8_t raw, uint32_t atMs, uint8_t calculated) {
    if (has_ && atMs == atMs_) return; // the same answer, seen again
    has_ = true;
    atMs_ = atMs;
    raw_ = raw;
    if (offset_ != 0 || calculated == 0 || calculated > GEARS) return;
    for (uint8_t scale = 0; scale < SCALES; ++scale) {
        if (raw - OFFSETS[scale] == calculated) {
            if (matches_[scale][calculated - 1] < 0xFF) ++matches_[scale][calculated - 1];
        } else if (wrong_[scale] < 0xFFFF) {
            ++wrong_[scale];
        }
        uint8_t gears = 0;
        uint32_t total = 0;
        for (uint8_t count : matches_[scale]) {
            gears += count >= MIN_MATCHES;
            total += count;
        }
        // Around a gear change the calculation lags behind: one disagreement in five is still agreement.
        if (gears >= 2 && total >= 4U * wrong_[scale]) offset_ = OFFSETS[scale];
    }
}

uint8_t GearboxGear::shown(uint8_t calculated, bool fresh) const {
    if (offset_ == 0 || !has_ || !fresh) return calculated;
    const int gear = static_cast<int>(raw_) - offset_;
    if (gear >= 1 && gear <= GEARS) return static_cast<uint8_t>(gear);
    return reverseKnown_ && raw_ == reverse_ ? REVERSE : NONE;
}
