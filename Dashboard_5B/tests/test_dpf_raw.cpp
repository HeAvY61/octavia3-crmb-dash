// PC test: g++ -std=c++17 -Wall -Wextra tests/test_dpf_raw.cpp src/dpf_raw.cpp -o test_dpf_raw
#include "../src/dpf_raw.h"
#include <cstdio>
#include <cstring>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Bench {
    DpfRawOffset offset;
    uint32_t now = 0xFFFFF000u; // millis() wraps during the tests
    int stored = 0;
    // One reading every stepMs, update() every 10 ms, as in loop().
    void run(uint32_t ms, int16_t raw, bool stopped = true, uint32_t stepMs = 200, bool hasRaw = true) {
        uint32_t at = now;
        for (uint32_t t = 0; t < ms; t += 10) {
            if (t % stepMs == 0) at = now;
            stored += offset.update(stopped, hasRaw, raw, at);
            now += 10;
        }
    }
};

static void testDefault() {
    Bench b;
    CHECK(!b.offset.measured() && b.offset.value() == 5);          // used until it is measured
    b.run(60000, 15, false); CHECK(!b.offset.measured() && b.offset.value() == 5);
    b.run(25000, 5); CHECK(b.offset.measured() && b.stored == 1);  // also 5: stored, it is now a measurement
}
static void testLearning() {
    Bench b;
    b.run(60000, 15, false); CHECK(!b.offset.measured());          // engine running
    b.run(19900, 2); CHECK(!b.offset.measured());                  // not long enough
    b.run(400, 2); CHECK(b.offset.measured() && b.offset.value() == 2 && b.stored == 1);
    b.run(60000, 3); CHECK(b.offset.value() == 2 && b.stored == 1); // one unit in the same stop is noise
    b.run(5000, 15, false); b.run(25000, 2); CHECK(b.stored == 1);  // same value: nothing to store
    b.run(5000, 15, false); b.run(25000, -3); CHECK(b.offset.value() == -3 && b.stored == 2);
}
// The drive of 15 Dec 2026: the ECU answers with 7F 22 78 and the board waits 10 s. First
// reading 5, then 0, rarely 1.
static void testPausesOfTheCar() {
    Bench b; b.run(200, 5); b.run(10500, 5, true, 100000);
    for (int i = 0; i < 4; ++i) { for (int k = 0; k < 10; ++k) b.run(300, k == 4 ? 1 : 0, true, 300); b.run(10600, 0, true, 100000); }
    CHECK(b.offset.measured() && b.offset.value() == 0 && b.stored == 1);
    Bench c; c.run(200000, 1, true, 20000); CHECK(c.offset.measured() && c.offset.value() == 1); // other pages: each ~20 s
}
// The value went from 5 to 0 while the engine stayed stopped: the offset follows it.
static void testFollowsInTheSameStop() {
    Bench b; b.run(60000, 5); CHECK(b.offset.value() == 5 && b.stored == 1);
    b.run(60000, 0); CHECK(b.offset.value() == 0 && b.stored == 2);
    for (int i = 0; i < 40; ++i) { b.run(20000, i & 1); } CHECK(b.stored == 2); // no writing for nothing
}
static void testUnstable() {
    Bench b;
    for (int i = 0; i < 30; ++i) { b.run(3000, 5); b.run(3000, 8); } // never stable for 10 s
    CHECK(!b.offset.measured());
    for (int16_t raw = 40; raw > 5; --raw) b.run(400, raw);          // pressure still falling
    CHECK(!b.offset.measured());
    b.run(25000, 5); CHECK(b.offset.measured() && b.offset.value() <= 6 && b.offset.value() >= 5);
}
static void testNoise() { // one unit of noise: the more frequent value
    for (int rare = 0; rare < 2; ++rare) {
        Bench b;
        for (int i = 0; i < 30; ++i) { b.run(800, rare ? 6 : 5); b.run(200, rare ? 5 : 6); }
        CHECK(b.offset.measured() && b.offset.value() == (rare ? 6 : 5));
    }
}
static void testGaps() {
    Bench b;
    for (int i = 0; i < 20; ++i) { b.run(4000, 5); b.run(7000, 5, true, 200, false); } // no raw value
    CHECK(!b.offset.measured());
    for (int i = 0; i < 20; ++i) { b.run(4000, 5); b.run(200, 5, false); }             // rpm not confirmed
    CHECK(!b.offset.measured());
    Bench c; c.run(600000, 5, true, 61000); CHECK(!c.offset.measured()); // readings too rare
    Bench d; d.run(60000, 5, true, 3000); CHECK(d.offset.measured());
    Bench e; e.run(60000, 5, true, 100000); CHECK(!e.offset.measured()); // the same reading again and again
}
static void testRestore() {
    Bench b; b.offset.restore(7); CHECK(b.offset.measured() && b.offset.value() == 7);
    b.run(25000, 7); CHECK(b.stored == 0);
    b.run(1000, 20, false); b.run(25000, 5); CHECK(b.offset.value() == 5 && b.stored == 1);
}
static void testImpossibleOffset() { // a broken sensor must not be taken for zero
    Bench b; b.run(60000, 3000); CHECK(!b.offset.measured() && b.offset.value() == 5 && b.stored == 0);
    b.run(1000, 5, false); b.run(25000, DpfRawOffset::MAX_OFFSET); CHECK(b.offset.value() == DpfRawOffset::MAX_OFFSET);
    Bench c; c.offset.restore(3000); CHECK(!c.offset.measured() && c.offset.value() == 5);
    c.offset.restore(-DpfRawOffset::MAX_OFFSET); CHECK(c.offset.measured());
}
static void testText() {
    char t[16];
    formatDpfRaw(t, sizeof(t), false, 42); CHECK(!strcmp(t, "--"));
    formatDpfRaw(t, sizeof(t), true, 42, 0); CHECK(!strcmp(t, "42"));
    formatDpfRaw(t, sizeof(t), true, -2, 0); CHECK(!strcmp(t, "-2"));
    formatDpfRaw(t, sizeof(t), true, 42, 0.1f); CHECK(!strcmp(t, "4.2"));
    formatDpfRaw(t, sizeof(t), true, 42, 1.0f); CHECK(!strcmp(t, "42"));  // one unit: no invented decimal
    CHECK(DPF_RAW_HPA_PER_UNIT == 1.0f);                              // VCDS: 45 raw, 40 corrected, offset 5 hPa
    CHECK(dpfCorrectedHpa(45, 5) == 40.0f); CHECK(dpfCorrectedHpa(5, 5) == 0.0f); CHECK(dpfCorrectedHpa(-32768, 32767) == -65535.0f);
    formatDpfRaw(t, sizeof(t), true, -65535, 0); CHECK(!strcmp(t, "-65535"));
}

int main() {
    testDefault(); testLearning(); testPausesOfTheCar(); testFollowsInTheSameStop(); testUnstable(); testNoise(); testGaps(); testRestore(); testImpossibleOffset(); testText();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
