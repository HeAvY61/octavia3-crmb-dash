// PC test: g++ -std=c++17 -Wall -Wextra tests/test_data_mode.cpp src/data_mode.cpp -o test_data_mode
#include "../src/data_mode.h"
#include <cstdio>
#include <initializer_list>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Bench {
    DataModeChooser chooser; DataModeInput in;
    explicit Bench(uint32_t start = 0xFFFFF000u) { in.nowMs = start; chooser.begin(start); } // millis() wraps during the tests
    DataMode run(uint32_t ms = 10) { for (uint32_t t = 0; t < ms; t += 10) { in.nowMs += 10; chooser.update(in); } return chooser.mode(); }
    void live() { in.ecuOnline = true; run(); }
    void silent() { in.ecuOnline = false; run(); }
    void tour() { in.tourWanted = true; run(); }
};

static void without_the_car() {
    Bench b; CHECK(b.chooser.mode() == DataMode::Waiting);
    CHECK(b.run(2990) == DataMode::Waiting); CHECK(b.run(20) == DataMode::LastValues);
    CHECK(b.run(600000) == DataMode::LastValues); // never Demo by itself
    CHECK(!b.chooser.ecuJustLost(b.in.nowMs));    // it has never answered: nothing was lost
}
static void the_ecu_always_wins() {
    { Bench b; b.live(); CHECK(b.chooser.mode() == DataMode::Live); }
    { Bench b; b.run(5000); b.live(); CHECK(b.chooser.mode() == DataMode::Live); }
    { Bench b; b.run(5000); b.tour(); CHECK(b.chooser.mode() == DataMode::Tour); b.live(); CHECK(b.chooser.mode() == DataMode::Live);
      b.in.tourWanted = false; b.silent(); CHECK(b.chooser.mode() == DataMode::LastValues); }
}
static void the_ecu_falls_silent() {
    Bench b; b.live(); b.run(60000); b.silent(); // isOnline() already waits 3 s
    CHECK(b.chooser.mode() == DataMode::LastValues); CHECK(b.chooser.ecuJustLost(b.in.nowMs));
    b.run(59000); CHECK(b.chooser.ecuJustLost(b.in.nowMs)); b.run(2000); CHECK(!b.chooser.ecuJustLost(b.in.nowMs));
    b.live(); b.silent(); CHECK(b.chooser.ecuJustLost(b.in.nowMs)); // again, from the new moment
}
static void a_tour_only_when_asked_and_only_without_the_car() {
    Bench b; b.tour(); CHECK(b.chooser.mode() == DataMode::Waiting); CHECK(!b.chooser.canTour(b.in));
    b.run(5000); CHECK(b.chooser.mode() == DataMode::Tour);
    b.in.tourWanted = false; CHECK(b.run() == DataMode::LastValues); CHECK(b.chooser.canTour(b.in));
    b.live(); CHECK(!b.chooser.canTour(b.in)); b.tour(); CHECK(b.chooser.mode() == DataMode::Live);
}
static void another_tester_stops_the_tour() {
    Bench b; b.run(5000); b.tour(); b.in.otherTester = true; CHECK(b.run() == DataMode::LastValues); CHECK(!b.chooser.canTour(b.in));
    b.in.otherTester = false; CHECK(b.run() == DataMode::Tour);
}
static void listening() {
    for (int from = 0; from < 3; ++from) {
        Bench b; if (from == 1) b.live(); if (from == 2) { b.run(5000); b.tour(); }
        b.in.listening = true; CHECK(b.run() == DataMode::Listening); CHECK(!b.chooser.canTour(b.in));
        b.in.ecuOnline = true; CHECK(b.run(10000) == DataMode::Listening);
        b.in.ecuOnline = false; b.in.tourWanted = false; b.in.listening = false;
        CHECK(b.run() == DataMode::Waiting); CHECK(b.run(2900) == DataMode::Waiting); CHECK(b.run(200) == DataMode::LastValues);
        CHECK(!b.chooser.ecuJustLost(b.in.nowMs)); // it was the user who stopped the requests
    }
}
static void update_tells_only_about_changes() {
    Bench b; b.in.ecuOnline = true; CHECK(b.chooser.update(b.in)); CHECK(!b.chooser.update(b.in));
    b.in.ecuOnline = false; CHECK(b.chooser.update(b.in)); CHECK(!b.chooser.update(b.in));
}

int main() {
    without_the_car(); the_ecu_always_wins(); the_ecu_falls_silent(); a_tour_only_when_asked_and_only_without_the_car();
    another_tester_stops_the_tour(); listening(); update_tells_only_about_changes();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
