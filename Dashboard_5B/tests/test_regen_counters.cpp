// PC test: g++ -std=c++17 -Wall -Wextra tests/test_regen_counters.cpp src/regen_counters.cpp -o test_regen_counters
#include "../src/regen_counters.h"
#include <cmath>
#include <cstdio>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Bench {
    bool reading = true; // a new answer each 50 ms
    RegenCounters watch; CountersInput in; CountersNote last; int notes = 0;
    Bench() { in.nowMs = 0xFFFFF000u; in.running = true; in.hasKm = in.hasSoot = true; in.km = 318.2f; in.sootG = 21.4f; } // millis() wraps
    void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 50) { in.nowMs += 50; if (reading) in.kmAtMs = in.sootAtMs = in.nowMs; CountersNote n; if (watch.update(in, n)) { last = n; ++notes; } in.regenEnded = false; } }
    bool only(CountersEvent event) { const bool good = notes == 1 && last.event == event; notes = 0; return good; }
};
static bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }

static void at_each_engine_start_once_both_are_known() {
    Bench b; b.in.hasKm = b.in.hasSoot = false; b.run(16000); CHECK(b.notes == 0); b.in.hasSoot = true; b.run(1000); CHECK(b.notes == 0);
    b.in.hasKm = true; b.run(100); CHECK(b.only(CountersEvent::EngineStart)); CHECK(b.last.hasKm && near(b.last.km, 318.2f) && b.last.hasSoot && near(b.last.sootG, 21.4f));
    b.run(600000); CHECK(b.notes == 0); b.in.running = false; b.run(20000); CHECK(b.notes == 0); b.in.running = true; b.run(100); CHECK(b.only(CountersEvent::EngineStart));
}
static void after_a_minute_with_what_there_is() {
    Bench b; b.in.hasKm = false; b.run(59000); CHECK(b.notes == 0); b.run(2000); CHECK(b.only(CountersEvent::EngineStart)); CHECK(!b.last.hasKm && b.last.hasSoot);
    Bench c; c.in.hasKm = c.in.hasSoot = false; c.run(120000); CHECK(c.notes == 0); // nothing to say
    Bench d; d.in.hasKm = false; d.run(30000); d.in.running = false; d.run(60000); CHECK(d.notes == 0); // stopped before
}
static void the_km_counter_goes_back() {
    Bench b; b.run(100); b.notes = 0; b.in.km = 319.0f; b.run(1000); CHECK(b.notes == 0); b.in.km = 0.1f; b.run(100);
    CHECK(b.only(CountersEvent::KmBack)); CHECK(near(b.last.kmBefore, 319.0f) && near(b.last.km, 0.1f)); b.in.km = 2; b.run(1000); CHECK(b.notes == 0);
    b.in.hasKm = false; b.run(1000); b.in.hasKm = true; b.in.km = 0; b.run(100); CHECK(b.only(CountersEvent::KmBack)); CHECK(near(b.last.kmBefore, 2)); // also over a pause
    b.in.km = 0.001f; b.run(100); b.in.km = 0; b.run(100); CHECK(b.notes == 0);
}
static void the_calculated_soot_goes_down() {
    Bench b; b.run(100); b.notes = 0; for (int i = 0; i < 9; ++i) { b.in.sootG -= 0.1f; b.run(1000); } CHECK(b.notes == 0);
    b.in.sootG -= 0.2f; b.run(1000); CHECK(b.only(CountersEvent::SootDown)); CHECK(near(b.last.sootBefore, 21.4f) && near(b.last.sootG, 20.3f)); // each gram
    b.in.sootG = 22; b.run(1000); b.in.sootG = 6.3f; b.run(1000); CHECK(b.only(CountersEvent::SootDown)); CHECK(near(b.last.sootBefore, 22));
    for (float g = 6.3f; g < 30; g += 0.5f) { b.in.sootG = g; b.run(200); } CHECK(b.notes == 0); // it grows: nothing
}
static void when_a_regeneration_ends() {
    Bench b; b.run(100); b.notes = 0; b.in.regenEnded = true; b.in.km = 0; b.in.sootG = 9; b.run(1000); CHECK(b.only(CountersEvent::RegenEnd)); CHECK(near(b.last.kmBefore, 318.2f) && near(b.last.km, 0)); // one note says it all
    CHECK(near(b.last.sootBefore, 21.4f)); b.run(60000); CHECK(b.notes == 0);
    Bench c; c.run(100); c.notes = 0; c.in.hasKm = c.in.hasSoot = false; c.in.regenEnded = true; c.run(1000); CHECK(c.only(CountersEvent::RegenEnd)); CHECK(!c.last.hasKm && !c.last.hasSoot);
}
// V13.6: on 2026-12-16 one regeneration wrote twelve notes, one for each gram. The one at the end says it all.
static void while_it_regenerates_the_soot_goes_down_quietly() {
    Bench b; b.run(100); b.notes = 0; b.in.regenerating = true; for (int i = 0; i < 24; ++i) { b.in.sootG -= 0.5f; b.run(20000); } CHECK(b.notes == 0);
    b.in.regenerating = false; b.in.regenEnded = true; b.run(1000); CHECK(b.only(CountersEvent::RegenEnd)); CHECK(near(b.last.sootBefore, 21.4f) && near(b.last.sootG, 9.4f)); b.run(60000); CHECK(b.notes == 0);
    b.in.sootG = 6; b.run(1000); CHECK(b.only(CountersEvent::SootDown)); // afterwards, as before
    Bench c; c.run(100); c.notes = 0; c.in.regenerating = true; c.in.km = 0.1f; c.run(1000); CHECK(c.only(CountersEvent::KmBack)); // the counter is always worth a note
}
static void bad_numbers_are_ignored() { Bench b; b.run(100); b.notes = 0; b.in.km = NAN; b.in.sootG = NAN; b.run(1000); CHECK(b.notes == 0); b.in.km = 318.2f; b.in.sootG = 21.4f; b.run(1000); CHECK(b.notes == 0); }

// The last answer stays known for a while: after a short stop it is still the one from before.
static void only_readings_after_the_start_count() {
    Bench b; b.run(100); b.notes = 0; b.in.running = false; b.run(5000); b.reading = false; b.in.running = true; b.run(20000); CHECK(b.notes == 0);
    b.reading = true; b.run(100); CHECK(b.only(CountersEvent::EngineStart)); CHECK(near(b.last.km, 318.2f));
    Bench c; c.run(100); c.notes = 0; c.in.running = false; c.run(5000); c.reading = false; c.in.running = true; c.run(10000); // set back while it stood
    c.reading = true; c.in.km = 0.1f; c.in.sootG = 4; c.run(50); CHECK(c.only(CountersEvent::KmBack)); CHECK(near(c.last.kmBefore, 318.2f) && near(c.last.km, 0.1f));
    c.run(100); CHECK(c.only(CountersEvent::EngineStart)); CHECK(near(c.last.km, 0.1f) && near(c.last.sootG, 4)); // the note of the start is not lost
    Bench d; d.run(100); d.notes = 0; d.in.running = false; d.run(5000); d.reading = false; d.in.running = true; d.run(40000);
    d.in.sootAtMs = d.in.nowMs; d.run(30000); CHECK(d.only(CountersEvent::EngineStart)); CHECK(!d.last.hasKm && d.last.hasSoot); // the old km is not shown as of now
}

int main() {
    only_readings_after_the_start_count();
    at_each_engine_start_once_both_are_known(); after_a_minute_with_what_there_is(); the_km_counter_goes_back(); the_calculated_soot_goes_down(); when_a_regeneration_ends(); while_it_regenerates_the_soot_goes_down_quietly(); bad_numbers_are_ignored();
    printf("regen_counters: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
