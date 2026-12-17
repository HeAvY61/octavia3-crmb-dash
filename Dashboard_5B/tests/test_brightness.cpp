// PC test: g++ -std=c++17 -Wall -Wextra tests/test_brightness.cpp src/brightness.cpp -o test_brightness
#include "../src/brightness.h"
#include <cstdio>
#include <cstdlib>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static uint16_t hm(int h, int m) { return static_cast<uint16_t>(h * 60 + m); }

static void limits() { CHECK(brightnessLimit(0) == 15); CHECK(brightnessLimit(-5) == 15); CHECK(brightnessLimit(70) == 70); CHECK(brightnessLimit(300) == 100); }
static void day_and_night() {
    for (uint8_t month = 1; month <= 12; ++month) { CHECK(nightShare(month, hm(12, 0)) == 0); CHECK(nightShare(month, hm(0, 0)) == 100); CHECK(nightShare(month, hm(23, 59)) == 100); CHECK(nightShare(month, hm(3, 0)) == 100); }
    CHECK(nightShare(12, hm(18, 0)) == 100); CHECK(nightShare(6, hm(18, 0)) == 0); CHECK(nightShare(12, hm(6, 30)) == 100); CHECK(nightShare(6, hm(6, 30)) == 0);
    CHECK(nightShare(0, hm(0, 0)) == 0); CHECK(nightShare(13, hm(0, 0)) == 0); // a wrong month: day
}
static void the_change_is_slow() {
    for (uint8_t month = 1; month <= 12; ++month) { int changes = 0; for (int m = 1; m < 1440; ++m) {
        const int step = std::abs(nightShare(month, m) - nightShare(month, m - 1)); CHECK(step <= 3); changes += step; } CHECK(changes == 200); } // once down, once up
}
static void what_is_shown() {
    BrightnessLevels l; l.manual = 80; l.day = 90; l.night = 30;
    CHECK(brightnessNow(l, true, 12, hm(0, 0)) == 80);
    l.automatic = true; CHECK(brightnessNow(l, true, 12, hm(12, 0)) == 90); CHECK(brightnessNow(l, true, 12, hm(22, 0)) == 30); CHECK(brightnessNow(l, false, 12, hm(22, 0)) == 90);
    l.night = 3; CHECK(brightnessNow(l, true, 12, hm(22, 0)) == 15);
    l.night = 30; bool between = false; for (int m = 900; m < 1200; ++m) { const int p = brightnessNow(l, true, 12, m); CHECK(p >= 30 && p <= 90); between = between || (p > 40 && p < 80); } CHECK(between);
}
static void duty() {
    CHECK(backlightDuty(100, 255, false) == 255); CHECK(backlightDuty(100, 255, true) == 0); CHECK(backlightDuty(20, 255, false) == 51); CHECK(backlightDuty(20, 255, true) == 204);
    CHECK(backlightDuty(0, 255, true) == backlightDuty(15, 255, true)); // never dark
}
static void software_dimming() {
    CHECK(dimOpacity(100) == 0); for (int p = 16; p <= 100; ++p) CHECK(dimOpacity(p) <= dimOpacity(p - 1));
    CHECK(dimOpacity(15) >= 140 && dimOpacity(15) <= 155); CHECK(dimOpacity(0) == dimOpacity(15)); // 0.15 ^ (1/2.2) = 0.42
}
int main() {
    limits(); day_and_night(); the_change_is_slow(); what_is_shown(); duty(); software_dimming();
    printf("test_brightness: %d checks, %d failures\n", checks, failures); return failures != 0;
}
