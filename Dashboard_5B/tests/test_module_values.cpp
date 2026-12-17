// PC tests: g++ -std=c++17 -Wall -Wextra tests/test_module_values.cpp src/module_values.cpp -o test_module_values
#include "../src/module_values.h"
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static void oil_from_the_cluster() {
    float c = 0;
    CHECK(clusterOilC(0x90, c) && c == 86.0f);      // 144 - 58
    CHECK(clusterOilC(0x3A, c) && c == 0.0f);
    CHECK(clusterOilC(18, c) && c == -40.0f && clusterOilC(228, c) && c == 170.0f);
    CHECK(!clusterOilC(0xFF, c) && !clusterOilC(17, c) && !clusterOilC(229, c) && !clusterOilC(0, c)); // "no value" and outside -40...170
}
// The gearbox says "raw"; "calculated" is the gear worked out from engine and road speed.
static uint32_t t = 0;
static void drive(GearboxGear &g, uint8_t raw, uint8_t calculated, int samples) { for (int i = 0; i < samples; ++i) g.update(raw, t += 500, calculated); }

static void the_gear_is_shown_only_after_it_agrees_with_the_calculated_one() {
    GearboxGear g; CHECK(!g.confirmed() && g.shown(3, true) == 3 && g.shown(0, true) == 0);
    drive(g, 3, 1, 20);                       // only one gear seen: could be a number that never changes
    CHECK(!g.confirmed() && g.shown(1, true) == 1);
    drive(g, 4, 2, 4); CHECK(!g.confirmed()); // the second gear, not long enough
    drive(g, 4, 2, 1); CHECK(g.confirmed() && g.offset() == 2);
    CHECK(g.shown(0, true) == 2);             // from the gearbox, also where the calculation has no answer
    drive(g, 9, 0, 1); CHECK(g.shown(0, true) == 7);
    // Which byte means reverse was not seen on a car: nothing is assumed, "-" is shown.
    drive(g, 1, 0, 1); CHECK(g.shown(0, true) == GearboxGear::NONE && g.shown(4, true) == GearboxGear::NONE);
    g.setReverse(1); CHECK(g.shown(0, true) == GearboxGear::REVERSE);   // once a drive has shown it
    drive(g, 2, 0, 1); CHECK(g.shown(5, true) == GearboxGear::NONE);   // neutral or park: no gear, whatever the calculation says
    drive(g, 0, 0, 1); CHECK(g.shown(0, true) == GearboxGear::NONE);
    drive(g, 10, 0, 1); CHECK(g.shown(0, true) == GearboxGear::NONE);  // an eighth gear does not exist
    drive(g, 5, 3, 1); CHECK(g.shown(3, false) == 3 && g.shown(0, false) == 0); // the answer is old: the calculated one again
}
static void the_other_scale_is_recognised_too() {
    GearboxGear g; drive(g, 2, 1, 5); drive(g, 3, 2, 5); CHECK(g.confirmed() && g.offset() == 1);
    drive(g, 0, 0, 1); CHECK(g.shown(0, true) == GearboxGear::NONE);     // not "R": park may have this byte too
    g.setReverse(3); CHECK(g.shown(0, true) == GearboxGear::NONE);
    drive(g, 3, 2, 1); CHECK(g.shown(2, true) == 2);                    // a forward gear is never turned into "R"
}
static void a_number_that_means_something_else_is_never_shown() {
    GearboxGear fixed; drive(fixed, 3, 1, 50); drive(fixed, 3, 2, 50); drive(fixed, 3, 3, 50); CHECK(!fixed.confirmed() && fixed.shown(3, true) == 3);
    // It matches two gears by chance now and then, and is wrong most of the time.
    GearboxGear noise;
    for (int i = 0; i < 400; ++i) noise.update(static_cast<uint8_t>(i * 7 % 11), t += 500, static_cast<uint8_t>(1 + i % 5));
    CHECK(!noise.confirmed());
    // The same answer seen again (nothing new came) is not counted twice.
    GearboxGear same; same.update(3, 1000, 1); for (int i = 0; i < 50; ++i) same.update(3, 1000, 1);
    same.update(4, 1500, 2); for (int i = 0; i < 50; ++i) same.update(4, 1500, 2); CHECK(!same.confirmed());
    // Gear changes, where the calculation lags behind, do not stop the confirmation.
    GearboxGear real;
    for (int lap = 0; lap < 3; ++lap) for (uint8_t gear = 1; gear <= 4; ++gear) { drive(real, static_cast<uint8_t>(gear + 2), static_cast<uint8_t>(gear == 1 ? 1 : gear - 1), 1); drive(real, static_cast<uint8_t>(gear + 2), gear, 4); }
    CHECK(real.confirmed() && real.offset() == 2);
    // Without a calculated gear nothing is learned.
    GearboxGear still; drive(still, 2, 0, 200); drive(still, 3, 9, 50); CHECK(!still.confirmed());
}

int main() {
    oil_from_the_cluster(); the_gear_is_shown_only_after_it_agrees_with_the_calculated_one(); the_other_scale_is_recognised_too();
    a_number_that_means_something_else_is_never_shown();
    printf(failures ? "%d FAILED\n" : "all module value tests passed\n", failures);
    return failures != 0;
}
