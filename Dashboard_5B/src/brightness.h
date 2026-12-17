#pragma once

#include <stdint.h>

/*
 * V13: the brightness of the screen. Manual: one level. Auto: one level for the day and one
 * for the night, by the clock, with a slow change at dawn and at dusk. Without a clock that
 * can be trusted Auto stays on the day level.
 *
 * Dawn and dusk are approximate, for 45 degrees north with summer time, one value for each
 * month. No Arduino dependency: tests/test_brightness.cpp.
 */
constexpr uint8_t BRIGHTNESS_MIN = 15;  // percent; under it the screen could not be read any more
constexpr uint8_t BRIGHTNESS_MAX = 100;
constexpr uint16_t TWILIGHT_MIN = 40;   // minutes

struct BrightnessLevels {
    bool automatic = false;
    uint8_t manual = 100, day = 100, night = 45;
};

uint8_t brightnessLimit(int percent); // between the two limits
// 0 = day, 100 = night. month 1...12, minute of the day 0...1439.
uint8_t nightShare(uint8_t month, uint16_t minuteOfDay);
uint8_t brightnessNow(const BrightnessLevels &levels, bool clockTrusted, uint8_t month, uint16_t minuteOfDay);

// Duty of the wire to the PWM pad, through the feedback of the light driver: inverted, more
// duty is less light.
uint32_t backlightDuty(uint8_t percent, uint32_t maxDuty, bool inverted);
// Without the wire the colours are mixed with black. 0...255, so that the light of the
// picture is about "percent" for the eye, not for the number sent to the panel.
uint8_t dimOpacity(uint8_t percent);
