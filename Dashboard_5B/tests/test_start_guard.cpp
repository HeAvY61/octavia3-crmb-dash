// PC test: g++ -std=c++17 -Wall -Wextra tests/test_start_guard.cpp src/start_guard.cpp -o test_start_guard
#include "../src/start_guard.h"
#include <cstdio>
#include <cstring>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Bench {
    StartMemory memory; StartGuard guard; StartHealth health; uint32_t now = 0;
    Bench() : guard(memory) { memset(&memory, 0xA5, sizeof(memory)); guard.begin(); } // what is in the RTC memory after power on
    StartVerdict run(uint32_t ms, bool screen = true, bool ecu = true) { // the first answer that is not Waiting
        for (uint32_t t = 0; t < ms; t += 1000) { now += 1000; if (screen) ++health.screenBeats; if (ecu) ++health.ecuBeats; const StartVerdict v = guard.update(now, health); if (v != StartVerdict::Waiting) return v; }
        return StartVerdict::Waiting;
    }
    void ready() { health.started = health.drawn = health.canRunning = true; }
};

static void a_good_start_is_said_once() {
    Bench b; b.ready(); CHECK(b.run(29000) == StartVerdict::Waiting); CHECK(b.run(3000) == StartVerdict::Good); CHECK(b.run(600000) == StartVerdict::Waiting); CHECK(b.guard.restarts() == 0);
}
static void nothing_on_the_screen() {
    Bench b; b.ready(); b.health.drawn = false; CHECK(b.run(59000) == StartVerdict::Waiting); CHECK(b.run(3000) == StartVerdict::Failed); CHECK(b.guard.failure() == StartFailure::NoPicture); CHECK(b.run(600000) == StartVerdict::Waiting); // said once
    Bench c; CHECK(c.run(62000) == StartVerdict::Failed); CHECK(c.guard.failure() == StartFailure::Setup); // setup() has not finished
}
static void a_task_that_stops() {
    Bench b; b.ready(); b.run(20000); CHECK(b.run(45000, false) == StartVerdict::Failed); CHECK(b.guard.failure() == StartFailure::ScreenStopped);
    Bench c; c.ready(); c.run(20000); CHECK(c.run(45000, true, false) == StartVerdict::Failed); CHECK(c.guard.failure() == StartFailure::EcuStopped);
    Bench d; d.ready(); d.run(20000); d.run(5000, false); CHECK(d.run(28000) == StartVerdict::Waiting); CHECK(d.run(5000) == StartVerdict::Good); // the 30 s start again
}
static void can_counts_only_for_a_new_version() { // a version that is already good must not restart for a driver that does not start
    Bench b; b.ready(); b.health.canRunning = false; CHECK(b.run(32000) == StartVerdict::Good);
    Bench c; c.ready(); c.health.canRunning = false; c.health.newVersion = true; CHECK(c.run(62000) == StartVerdict::Failed); CHECK(c.guard.failure() == StartFailure::NoCan);
    Bench d; d.ready(); d.health.newVersion = true; CHECK(d.run(32000) == StartVerdict::Good);
}
static void at_most_three_restarts() {
    StartMemory memory; memset(&memory, 0xFF, sizeof(memory)); int restarts = 0;
    for (int start = 0; start < 6; ++start) { StartGuard g(memory); g.begin(); CHECK(g.restarts() == restarts); if (g.mayRestart(StartFailure::Board)) ++restarts; }
    CHECK(restarts == 3); { StartGuard g(memory); g.begin(); CHECK(g.restarts() == 3); CHECK(g.lastFailure() == StartFailure::Board); }
    { StartGuard g(memory); g.begin(); StartHealth h; h.started = h.drawn = h.canRunning = true; StartVerdict v = StartVerdict::Waiting; for (uint32_t t = 1000; v == StartVerdict::Waiting && t < 60000; t += 1000) { ++h.screenBeats; ++h.ecuBeats; v = g.update(t, h); } CHECK(v == StartVerdict::Good); }
    { StartGuard g(memory); g.begin(); CHECK(g.restarts() == 0); CHECK(g.mayRestart(StartFailure::Lvgl)); } // after a good start it counts from 0
    memory.restarts = 200; { StartGuard g(memory); g.begin(); CHECK(g.restarts() == 0); } // a damaged record
}
static void every_failure_has_a_name() { for (uint8_t i = 1; i < static_cast<uint8_t>(StartFailure::Count); ++i) CHECK(strlen(startFailureName(static_cast<StartFailure>(i))) > 3); }

int main() {
    a_good_start_is_said_once(); nothing_on_the_screen(); a_task_that_stops(); can_counts_only_for_a_new_version(); at_most_three_restarts(); every_failure_has_a_name();
    printf("test_start_guard: %d checks, %d failures\n", checks, failures); return failures != 0;
}
