// PC test: g++ -std=c++17 -Wall -Wextra tests/test_telltales.cpp src/telltales.cpp -o test_telltales
#include "../src/telltales.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Bench {
    Telltales lights; TelltaleInput in;
    Bench() { // a warm engine, driving, everything good; millis() wraps during the tests
        in.nowMs = 0xFFFFF000u; in.live = true;
        in.hasRpm = in.hasSpeed = in.hasErrors = in.hasCoolant = in.hasBattery = true;
        in.rpm = 1800; in.speed = 60; in.coolantC = 90; in.batteryV = 14.3f; in.dpf = DpfLevel::Ok;
        for (auto &egt : in.egt) egt = DpfLimit::Normal;
    }
    void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 100) { in.nowMs += 100; lights.update(in); } }
    TellColor at(Telltale which) const { return lights.color(which); }
    bool dark() const { for (uint8_t i = 0; i < TELLTALE_COUNT; ++i) if (at(static_cast<Telltale>(i)) != TellColor::Off) return false; return true; }
    bool says(Telltale which, TellColor color) const { return lights.message().source == which && lights.message().color == color && lights.message().text[0]; }
    bool quiet() const { return lights.message().source == Telltale::Count; }
};

static void all_good_is_dark() { Bench b; b.run(20000); CHECK(b.dark()); CHECK(b.quiet()); }

static void a_light_needs_two_seconds_red_one() {
    Bench b; b.run(3000); b.in.coolantC = 111; b.run(1900); CHECK(b.at(Telltale::Coolant) == TellColor::Off);
    b.run(300); CHECK(b.at(Telltale::Coolant) == TellColor::Yellow);
    b.in.coolantC = 116; b.run(900); CHECK(b.at(Telltale::Coolant) == TellColor::Yellow);
    b.run(300); CHECK(b.at(Telltale::Coolant) == TellColor::Red);
    b.in.coolantC = 90; b.run(1900); CHECK(b.at(Telltale::Coolant) == TellColor::Red);
    b.run(300); CHECK(b.at(Telltale::Coolant) == TellColor::Off);
}
static void short_peaks_do_not_light() {
    Bench b; for (int i = 0; i < 20; ++i) { b.in.coolantC = 111; b.run(1500); b.in.coolantC = 90; b.run(300); CHECK(b.dark()); }
}
static void coolant_limits() {
    Bench b; b.in.coolantC = 59; b.run(3000); CHECK(b.at(Telltale::Coolant) == TellColor::Blue); CHECK(b.quiet()); // cold: a light, no message
    b.in.coolantC = 60; b.run(3000); CHECK(b.at(Telltale::Coolant) == TellColor::Off);
    b.in.coolantC = 109; b.run(3000); CHECK(b.at(Telltale::Coolant) == TellColor::Off);
    b.in.coolantC = 110; b.run(3000); CHECK(b.at(Telltale::Coolant) == TellColor::Yellow);
    b.in.coolantC = 115; b.run(3000); CHECK(b.at(Telltale::Coolant) == TellColor::Red);
    b.in.hasCoolant = false; b.run(3000); CHECK(b.at(Telltale::Coolant) == TellColor::Off);
}
static void battery_only_with_the_engine_running() {
    Bench b; b.in.rpm = 0; b.in.batteryV = 11.5f; b.run(30000); CHECK(b.at(Telltale::Battery) == TellColor::Off);
    b.in.rpm = 250; b.in.batteryV = 9.8f; b.run(3000); CHECK(b.at(Telltale::Battery) == TellColor::Off); // starter motor
    b.in.rpm = 820; b.in.batteryV = 12.3f; b.run(9800); CHECK(b.at(Telltale::Battery) == TellColor::Off);
    b.run(400); CHECK(b.at(Telltale::Battery) == TellColor::Yellow); CHECK(b.says(Telltale::Battery, TellColor::Yellow));
    b.in.batteryV = 11.7f; b.run(4800); CHECK(b.at(Telltale::Battery) == TellColor::Yellow);
    b.run(400); CHECK(b.at(Telltale::Battery) == TellColor::Red);
    b.in.batteryV = 12.4f; b.run(12000); CHECK(b.at(Telltale::Battery) == TellColor::Off);
}
static void engine_errors() {
    Bench b; b.in.errors = 1; b.run(3000); CHECK(b.at(Telltale::Engine) == TellColor::Yellow); CHECK(b.says(Telltale::Engine, TellColor::Yellow));
    b.in.hasErrors = false; b.run(3000); CHECK(b.at(Telltale::Engine) == TellColor::Off);
}
static void dpf_follows_the_verdict() {
    Bench b; const struct { DpfLevel level; TellColor color; } cases[] = {
        {DpfLevel::Ok, TellColor::Off}, {DpfLevel::Unknown, TellColor::Off}, {DpfLevel::Attention, TellColor::Yellow},
        {DpfLevel::RegenNeeded, TellColor::Orange}, {DpfLevel::RegenActive, TellColor::Off}, {DpfLevel::Critical, TellColor::Red}};
    for (const auto &c : cases) { b.in.dpf = c.level; b.in.dpfReason = "motivul"; b.run(200); CHECK(b.at(Telltale::Dpf) == c.color); } // the verdict has its own delay
    CHECK(b.says(Telltale::Dpf, TellColor::Red)); CHECK(strcmp(b.lights.message().text, "motivul") == 0);
}
static void regeneration_message() {
    Bench b; b.in.regenerating = true; b.in.dpf = DpfLevel::RegenActive; b.run(300);
    CHECK(b.at(Telltale::Regen) == TellColor::Blue); CHECK(b.at(Telltale::Dpf) == TellColor::Off); CHECK(b.says(Telltale::Regen, TellColor::Blue));
    b.run(9000); CHECK(!b.quiet()); b.run(1500); CHECK(b.quiet()); CHECK(b.at(Telltale::Regen) == TellColor::Blue);
    b.in.speed = 0; b.run(300); CHECK(b.says(Telltale::Regen, TellColor::Blue)); b.run(30000); CHECK(!b.quiet()); // standing: do not stop the engine
    b.in.speed = 30; b.run(300); CHECK(b.quiet());
    b.in.speed = 0; b.in.hasSpeed = false; b.run(300); CHECK(b.quiet()); // not known is not standing
    b.in.regenerating = false; b.in.dpf = DpfLevel::Ok; b.run(300); CHECK(b.dark());
}
static void egt_lights() {
    Bench b; b.in.egt[2] = DpfLimit::Amber; b.run(2500); CHECK(b.at(Telltale::Egt) == TellColor::Yellow);
    b.in.egt[0] = DpfLimit::Red; b.run(1500); CHECK(b.at(Telltale::Egt) == TellColor::Red);
    b.in.egt[0] = DpfLimit::Suspect; b.in.egt[2] = DpfLimit::Missing; b.run(2500); CHECK(b.at(Telltale::Egt) == TellColor::Yellow);
    b.in.egt[0] = DpfLimit::Missing; b.run(2500); CHECK(b.at(Telltale::Egt) == TellColor::Off);
}
static void card_light_is_slow() {
    for (TellCard card : {TellCard::Missing, TellCard::Full, TellCard::Error}) {
        Bench b; b.in.card = card; b.run(9800); CHECK(b.at(Telltale::Card) == TellColor::Off);
        b.run(400); CHECK(b.at(Telltale::Card) == TellColor::Yellow); CHECK(b.says(Telltale::Card, TellColor::Yellow));
    }
}
static void red_message_stays_others_leave() {
    Bench b; b.in.errors = 2; b.run(2300); CHECK(b.says(Telltale::Engine, TellColor::Yellow)); b.run(10500); CHECK(b.quiet());
    CHECK(b.at(Telltale::Engine) == TellColor::Yellow);
    b.in.coolantC = 120; b.run(60000); CHECK(b.says(Telltale::Coolant, TellColor::Red));
    b.in.regenerating = true; b.run(1000); CHECK(b.says(Telltale::Coolant, TellColor::Red)); // red is more important
    b.in.coolantC = 90; b.run(2500); CHECK(b.says(Telltale::Regen, TellColor::Blue));
}
static void a_worse_light_speaks_again() {
    Bench b; b.in.dpf = DpfLevel::Attention; b.in.dpfReason = "a"; b.run(20000); CHECK(b.quiet());
    b.in.dpf = DpfLevel::RegenNeeded; b.in.dpfReason = "b"; b.run(300); CHECK(b.says(Telltale::Dpf, TellColor::Orange));
    b.run(20000); b.in.dpf = DpfLevel::Attention; b.in.dpfReason = "a"; b.run(300); CHECK(b.quiet()); // better: nothing to say
}
static void regeneration_before_yellow() {
    Bench b; b.in.errors = 1; b.in.regenerating = true; b.run(3000); CHECK(b.says(Telltale::Regen, TellColor::Blue));
}
static const char ENDED[] = "The regeneration has ended";
static void the_end_of_a_regeneration() {
    Bench b; b.in.regenerating = true; b.run(60000); CHECK(b.quiet());
    b.in.regenerating = false; b.run(300); CHECK(b.dark()); CHECK(b.says(Telltale::Regen, TellColor::Blue)); CHECK(!strcmp(b.lights.message().text, ENDED));
    b.run(9000); CHECK(!b.quiet()); b.run(1500); CHECK(b.quiet());
    { Bench c; c.in.regenerating = true; c.run(5000); c.in.regenerating = false; c.in.rpm = 0; c.run(300); CHECK(c.quiet()); } // the engine was stopped: it did not end well
    { Bench c; c.in.regenerating = true; c.run(5000); c.in.live = false; c.run(300); c.in.live = true; c.in.regenerating = false; c.run(300); CHECK(c.quiet()); }
    { Bench c; c.in.regenerating = true; c.run(5000); c.in.regenerating = false; c.run(1000); c.in.regenerating = true; c.run(300); CHECK(strcmp(c.lights.message().text, ENDED)); }
}
static void a_touch_closes_the_message() {
    Bench b; b.in.regenerating = true; b.run(1000); CHECK(!b.quiet()); b.lights.dismiss(); CHECK(b.quiet()); b.run(1000); CHECK(b.quiet());
    CHECK(b.at(Telltale::Regen) == TellColor::Blue); b.in.speed = 0; b.run(30000); CHECK(b.quiet()); // the same regeneration does not speak again
    b.in.speed = 60; b.in.regenerating = false; b.run(300); CHECK(!b.quiet()); b.lights.dismiss(); b.run(300); CHECK(b.quiet());
    b.in.regenerating = true; b.run(300); CHECK(!b.quiet()); // the next one does
    Bench c; c.in.coolantC = 112; c.run(3000); c.lights.dismiss(); c.run(300); CHECK(c.quiet()); // each warning by itself
    c.in.errors = 1; c.run(3000); CHECK(c.says(Telltale::Engine, TellColor::Yellow)); c.in.coolantC = 120; c.run(2000); CHECK(c.says(Telltale::Coolant, TellColor::Red)); // worse: speaks again
    c.lights.dismiss(); c.run(300); CHECK(c.says(Telltale::Engine, TellColor::Yellow)); CHECK(c.at(Telltale::Coolant) == TellColor::Red);
    Bench d; d.lights.dismiss(); d.run(300); CHECK(d.quiet());
}
static void a_closed_message_stays_closed_over_a_silence() {
    Bench b; b.in.regenerating = true; b.run(5000); b.lights.dismiss(); b.in.live = false; b.run(5000); CHECK(b.dark());
    b.in.live = true; b.run(500); CHECK(b.at(Telltale::Regen) == TellColor::Blue); CHECK(b.quiet()); b.in.speed = 0; b.run(3000); CHECK(b.quiet());
    b.in.speed = 60; b.in.regenerating = false; b.run(12000); b.in.regenerating = true; b.run(300); CHECK(!b.quiet()); // the next regeneration
    Bench c; c.in.regenerating = true; c.run(5000); c.lights.dismiss(); c.in.live = false; c.run(5000); c.in.live = true; c.in.regenerating = false;
    c.run(8000); c.in.regenerating = true; c.run(300); CHECK(c.at(Telltale::Regen) == TellColor::Blue); CHECK(c.quiet()); // known only after a while
    c.in.live = false; c.run(5000); c.in.live = true; c.in.regenerating = false; c.run(61000); c.in.regenerating = true; c.run(300); CHECK(!c.quiet()); // it ended during the silence
}
static void nothing_without_real_values() {
    Bench b; b.in.coolantC = 120; b.in.errors = 1; b.in.card = TellCard::Missing; b.run(15000); CHECK(!b.dark());
    b.in.live = false; b.run(100); CHECK(b.dark()); CHECK(b.quiet()); b.run(20000); CHECK(b.dark());
    b.in.live = true; b.run(500); CHECK(b.dark()); b.run(1000); CHECK(b.at(Telltale::Coolant) == TellColor::Red);
}
int main() {
    all_good_is_dark(); a_light_needs_two_seconds_red_one(); short_peaks_do_not_light(); coolant_limits(); battery_only_with_the_engine_running();
    engine_errors(); dpf_follows_the_verdict(); regeneration_message(); egt_lights(); card_light_is_slow(); red_message_stays_others_leave();
    a_worse_light_speaks_again(); regeneration_before_yellow(); nothing_without_real_values();
    the_end_of_a_regeneration(); a_touch_closes_the_message(); a_closed_message_stays_closed_over_a_silence();
    printf("test_telltales: %d checks, %d failures\n", checks, failures); return failures != 0;
}
