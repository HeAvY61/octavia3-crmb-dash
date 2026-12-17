// PC test: g++ -std=c++17 -Wall -Wextra tests/test_frame_stats.cpp src/frame_stats.cpp -o test_frames
#include "../src/frame_stats.h"
#include <cmath>
#include <cstdio>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static bool near(float a, float b, float e) { return std::fabs(a - b) <= e; }

static void twenty_each_second() {
    FrameStats s; uint32_t t = 0xFFFFFC00u; for (int i = 0; i < 100; ++i) { t += 50; s.frame(i == 30 ? 80 : 20, t); s.update(t); }
    CHECK(near(s.perSecond(), 20, 0.6f)); CHECK(near(s.averageMs(), 20, 0.1f)); CHECK(s.worstMs() == 80); s.resetWorst(); CHECK(s.worstMs() == 0);
}
static void nothing_drawn_is_zero() { FrameStats s; s.frame(20, 0); s.update(2000); CHECK(s.perSecond() > 0); s.update(4000); s.update(6000); CHECK(s.perSecond() == 0); CHECK(s.averageMs() == 0); }
int main() { twenty_each_second(); nothing_drawn_is_zero(); printf("test_frame_stats: %d checks, %d failures\n", checks, failures); return failures != 0; }
