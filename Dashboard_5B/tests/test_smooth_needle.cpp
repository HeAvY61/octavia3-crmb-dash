// PC test: g++ -std=c++17 -Wall -Wextra tests/test_smooth_needle.cpp src/smooth_needle.cpp -o test_needle
#include "../src/smooth_needle.h"
#include <cmath>
#include <cstdio>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static bool near(float a, float b, float e) { return std::fabs(a - b) <= e; }


static void moves_evenly_between_two_readings() {
    SmoothNeedle n; const uint32_t t = 0xFFFFFF80u, d = n.delayMs(); // the time wraps
    n.reading(1000, t); CHECK(near(n.at(t + 10), 1000, 1)); n.reading(1200, t + 100);
    CHECK(near(n.at(t + d), 1000, 2)); CHECK(near(n.at(t + 50 + d), 1100, 3)); CHECK(near(n.at(t + 100 + d), 1200, 2)); CHECK(near(n.at(t + 900), 1200, 1));
    CHECK(d >= 100 && d <= 130);
}
static void the_same_reading_changes_nothing() {
    SmoothNeedle n, once; n.reading(1000, 100); n.reading(1200, 200); once.reading(1000, 100); once.reading(1200, 200);
    for (uint32_t t = 200; t <= 400; t += 10) { n.reading(1200, 200); CHECK(n.at(t) == once.at(t)); }
}
static void steady_climb_has_even_steps() {
    SmoothNeedle n; float last = 0, smallest = 1e9f, largest = 0; static const int jitter[4] = {0, 15, -10, 5};
    for (uint32_t t = 100; t <= 6000; t += 50) { // the screen; a reading is seen with the next picture
        for (uint32_t k = t / 100; k <= t / 100 + 1; ++k) { const uint32_t at = k * 100 + jitter[k % 4]; if (at <= t) n.reading(1000 + at * 1.0f, at); }
        const float now = n.at(t); if (t > 2000) { const float step = now - last; if (step < smallest) smallest = step; if (step > largest) largest = step; } last = now;
    }
    CHECK(smallest > 42); CHECK(largest < 58); // 50 is perfect; without this module 0 and 115
}
static void never_passes_the_readings() {
    SmoothNeedle n; const float values[] = {800, 2500, 2400, 900, 3000, 3000}; uint32_t t = 0;
    for (float v : values) { n.reading(v, t); for (int i = 0; i < 10; ++i, t += 10) { const float now = n.at(t); CHECK(now >= 800 && now <= 3000); } }
    CHECK(n.at(t + 300) == 3000);
}
static void a_late_reading_does_not_crawl() {
    SmoothNeedle n; n.reading(0, 1000); n.reading(500, 5000); CHECK(n.at(5000) < 400); CHECK(near(n.at(5000 + n.delayMs()), 500, 2));
    CHECK(n.delayMs() <= 300); // one pause does not make the needle slow
}
static void adapts_to_the_rhythm() {
    SmoothNeedle n; for (uint32_t t = 0; t < 10000; t += 200) n.reading(1000, t);
    CHECK(n.delayMs() >= 200 && n.delayMs() <= 250);
    for (uint32_t t = 10000; t < 15000; t += 50) n.reading(1000, t);
    CHECK(n.delayMs() >= 50 && n.delayMs() <= 70);
}
static void jump_is_at_once() { SmoothNeedle n; n.reading(3000, 10); n.jump(0); CHECK(n.at(11) == 0); n.reading(900, 50); CHECK(n.at(51) == 900); CHECK(n.at(400) == 900); }
int main() {
    moves_evenly_between_two_readings(); the_same_reading_changes_nothing(); steady_climb_has_even_steps(); never_passes_the_readings(); a_late_reading_does_not_crawl(); adapts_to_the_rhythm(); jump_is_at_once();
    printf("test_smooth_needle: %d checks, %d failures\n", checks, failures); return failures != 0;
}
