// PC test: g++ -std=c++17 -Wall -Wextra tests/test_demo_tour.cpp src/demo_tour.cpp src/dpf_analysis.cpp -o test_demo_tour
#include "../src/demo_tour.h"
#include <cmath>
#include <cstdio>
#include <set>
#include "../src/config.h"

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static uint32_t length_ms() { uint32_t s = 0; for (const TourStep &step : TOUR_STEPS) s += step.seconds; return s * 1000; }

static void every_page_in_its_turn() {
    DemoTour tour; CHECK(!tour.running()); tour.start(0xFFFFF000u); CHECK(tour.running()); // millis() wraps during the tour
    uint32_t t = 0; uint8_t seen = 0;
    for (const TourStep &step : TOUR_STEPS) {
        for (uint32_t end = t + step.seconds * 1000; t < end; t += 10) {
            tour.update(0xFFFFF000u + t); CHECK(tour.running()); CHECK(tour.step().page == step.page); CHECK(tour.number() == seen + 1); CHECK(tour.elapsedMs() == t);
        }
        ++seen;
    }
    tour.update(0xFFFFF000u + t); CHECK(!tour.running()); tour.update(0xFFFFF000u + t + 500000); CHECK(!tour.running()); // only once
    tour.start(5); tour.update(6); CHECK(tour.running()); CHECK(tour.number() == 1); tour.stop(); CHECK(!tour.running());
}
static void the_list_in_config() {
    CHECK(TOUR_STEPS[0].page == PAGE_DASH); CHECK(length_ms() >= 50000 && length_ms() <= 70000);
    std::set<int> pages; int regenerations = 0;
    for (const TourStep &step : TOUR_STEPS) { pages.insert(step.page); regenerations += step.regenerating; CHECK(step.seconds >= 3); CHECK(step.page < PAGE_COUNT); }
    CHECK(regenerations == 1);
    for (int page : {PAGE_CARD, PAGE_LISTEN, PAGE_SETTINGS, PAGE_PLACES, PAGE_VALUES, PAGE_CLOCK, PAGE_KEYPAD}) CHECK(pages.count(page) == 0); // nothing that can be changed
}
static void the_values_agree() {
    const float ratios[7] = {0, 110.9f, 57.6f, 37.1f, 25.6f, 20.2f, 16.9f};
    float lastSpeed = 0, lastRpm = 0; bool changed = false;
    for (uint32_t t = 0; t < length_ms(); t += 20) {
        const DemoValues v = demoValues(t, false);
        CHECK(v.speed >= 0 && v.speed <= 130); CHECK(v.rpm >= 700 && v.rpm <= 3500); CHECK(v.gear <= 6);
        CHECK(fabsf(v.speed - lastSpeed) < 1.0f);                                  // no jumps
        if (v.gear > 0 && v.speed > 15) CHECK(fabsf(v.rpm - v.speed * ratios[v.gear]) < 30);
        changed |= t > 0 && v.rpm != lastRpm; lastSpeed = v.speed; lastRpm = v.rpm;
        CHECK(v.oilC > 80 && v.coolantC > 80 && v.batteryV > 13.5f);
    }
    CHECK(changed); CHECK(demoValues(7500, false).speed > 60);                      // the first page has something to show
}
static void the_dpf_scenes() {
    for (int regenerating = 0; regenerating < 2; ++regenerating)
        for (uint32_t t = 0; t < length_ms(); t += 500) {
            const DemoValues v = demoValues(t, regenerating != 0); DpfInput in;
            fillDemoExhaust(v, in);
            const DpfAnalysis a = analyzeDpf(in);
            CHECK(a.level == (regenerating ? DpfLevel::RegenActive : DpfLevel::Ok)); CHECK(a.available == a.total); CHECK(!a.unconfirmed);
        }
}

int main() {
    every_page_in_its_turn(); the_list_in_config(); the_values_agree(); the_dpf_scenes();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
