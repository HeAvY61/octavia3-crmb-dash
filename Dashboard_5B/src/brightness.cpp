#include "brightness.h"

#include <math.h>

namespace {
struct Sun { uint16_t rise, set; }; // minutes, middle of the month
constexpr Sun SUN[12] = {
    {465, 1020}, {430, 1065}, {380, 1105}, {390, 1205}, {345, 1245}, {330, 1265},
    {345, 1260}, {380, 1220}, {415, 1165}, {450, 1110}, {435, 1010}, {465, 1000},
};
} // namespace

uint8_t brightnessLimit(int percent) {
    return static_cast<uint8_t>(percent < BRIGHTNESS_MIN ? BRIGHTNESS_MIN : percent > BRIGHTNESS_MAX ? BRIGHTNESS_MAX : percent);
}

uint8_t nightShare(uint8_t month, uint16_t minuteOfDay) {
    if (month < 1 || month > 12) return 0;
    const Sun &sun = SUN[month - 1];
    int dark; // minutes of twilight that have passed
    if (minuteOfDay < 720) dark = sun.rise - minuteOfDay;
    else dark = minuteOfDay - sun.set;
    if (dark <= 0) return 0;
    return static_cast<uint8_t>(dark >= TWILIGHT_MIN ? 100 : dark * 100 / TWILIGHT_MIN);
}

uint8_t brightnessNow(const BrightnessLevels &levels, bool clockTrusted, uint8_t month, uint16_t minuteOfDay) {
    if (!levels.automatic) return brightnessLimit(levels.manual);
    const int night = clockTrusted ? nightShare(month, minuteOfDay) : 0;
    return brightnessLimit((levels.day * (100 - night) + levels.night * night + 50) / 100);
}

uint32_t backlightDuty(uint8_t percent, uint32_t maxDuty, bool inverted) {
    const uint32_t duty = (brightnessLimit(percent) * maxDuty + 50) / 100;
    return inverted ? maxDuty - duty : duty;
}

uint8_t dimOpacity(uint8_t percent) {
    const float shown = powf(brightnessLimit(percent) / 100.0f, 1.0f / 2.2f);
    return static_cast<uint8_t>((1.0f - shown) * 255.0f + 0.5f);
}
