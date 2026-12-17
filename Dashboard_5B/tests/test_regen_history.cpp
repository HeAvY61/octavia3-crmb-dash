// PC test: g++ -std=c++17 -Wall -Wextra tests/test_regen_history.cpp src/regen_history.cpp -o test_regen
#include "../src/regen_history.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Bench {
    RegenHistory h; RegenInput in; int saves = 0; double perSecond = 10;
    Bench() { in.nowMs = 0xFFFF0000u; in.clockSec = 800000000; in.running = true; in.signal = DpfRegenSignal::Off;
              in.hasSoot = true; in.soot = 22; in.hasCounter = true; in.counterM = 20000; in.hasHottest = true; in.hottestC = 200; }
    void run(uint32_t seconds) {
        for (uint32_t t = 0; t < seconds * 1000; t += 100) {
            in.nowMs += 100; if (in.clockSec && in.nowMs % 1000 < 100) ++in.clockSec;
            if (in.running) { in.travelledM += perSecond / 10; in.counterM += perSecond / 10; }
            saves += h.update(in);
        }
    }
    void on(uint32_t s) { in.signal = DpfRegenSignal::On; run(s); }
    void off(uint32_t s) { in.signal = DpfRegenSignal::Off; run(s); }
};
static void nothing_without_a_regeneration() {
    Bench b; b.off(600); CHECK(b.h.count() == 0 && b.saves == 0 && !b.h.active());
    b.in.signal = DpfRegenSignal::Unknown; b.run(600); CHECK(b.h.count() == 0);
    b.on(5); b.off(60); CHECK(b.h.count() == 0 && b.saves == 0);  // a few seconds are not a regeneration
}
static void ended_by_the_ecu() {
    Bench b; b.off(60); const uint32_t from = b.in.clockSec; b.on(600); CHECK(b.h.count() == 1 && b.h.active() && b.h.at(0).result == RegenResult::Running);
    b.in.soot = 4.2f; b.in.hottestC = 640; b.on(300); b.in.hottestC = 300; b.off(5); CHECK(b.h.active()); b.off(30); CHECK(!b.h.active());
    const RegenRecord &r = b.h.at(0);
    CHECK(r.result == RegenResult::Ended); CHECK(r.durationS >= 899 && r.durationS <= 901); CHECK(r.distanceM >= 8980 && r.distanceM <= 9020);
    CHECK(r.sootStart == 220 && r.sootEnd == 42 && r.hottestC == 640); CHECK(r.startSec >= from && r.startSec <= from + 2); CHECK(r.endSec - r.startSec >= 898 && r.endSec - r.startSec <= 902);
    uint32_t km = 0, s = 0; b.off(100); CHECK(b.h.sinceLast(b.in, km, s)); // 135 s at 10 m/s
    CHECK(km >= 1330 && km <= 1370); CHECK(s >= 133 && s <= 137);
}
// 15 Dec 2026: the engine was stopped during the regeneration and the counter was not reset.
static void interrupted_by_stopping_the_engine() {
    Bench b; b.off(60); b.on(1042); b.in.running = false; b.run(20); CHECK(b.h.active()); b.run(15); CHECK(!b.h.active());
    CHECK(b.h.at(0).result == RegenResult::Interrupted); CHECK(b.h.at(0).durationS >= 1041 && b.h.at(0).durationS <= 1043); // the bit stayed on
    b.in.running = true; b.off(60); CHECK(b.h.count() == 1 && b.h.at(0).result == RegenResult::Interrupted);
    // the power is lost right after the engine stops: the last stored record already says it
    Bench p; p.on(300); CHECK(!p.h.data().records[0].stopped); p.in.running = false; p.run(1); CHECK(p.h.data().records[0].stopped);
    Bench q; CHECK(q.h.restore(p.h.data()) && q.h.at(0).result == RegenResult::Interrupted);
    Bench c; c.on(100); c.in.running = false; c.run(15); c.in.running = true; c.on(100); CHECK(c.h.count() == 1 && c.h.active() && !c.h.at(0).stopped); // stalled, started again
    c.off(30); CHECK(c.h.at(0).result == RegenResult::Ended);
}
// Only the ECU counter going back proves that the filter was cleaned as the ECU wanted.
static void complete_when_the_counter_is_reset() {
    Bench b; b.on(600); b.off(30); CHECK(b.h.at(0).result == RegenResult::Ended); const int saves = b.saves;
    b.in.counterM = 50; b.run(1); CHECK(b.h.at(0).result == RegenResult::Complete && b.saves == saves + 1);
    uint32_t m = 0, s = 0; b.run(10); CHECK(b.h.sinceLast(b.in, m, s) && m >= 140 && m <= 170); // the counter itself
    Bench c; c.on(600); c.in.counterM = 0; c.on(60); CHECK(c.h.active()); c.off(30); CHECK(c.h.at(0).result == RegenResult::Complete); // reset before the end
    // Later, or after an interruption, it was another regeneration, one that the board did not see.
    Bench d; d.on(600); d.in.running = false; d.run(40); d.in.counterM = 100; d.in.running = true; d.off(5); CHECK(d.h.at(0).result == RegenResult::Interrupted);
    CHECK(!d.h.sinceLast(d.in, m, s) || m == RegenRecord::UNKNOWN);
    Bench g; g.on(600); g.off(700); g.in.counterM = 100; g.off(5); CHECK(g.h.at(0).result == RegenResult::Ended); // 7 km later
    Bench i; i.on(600); i.off(30); Bench j; j.h.restore(i.h.data()); j.in.counterM = 100; j.off(5); CHECK(j.h.at(0).result == RegenResult::Ended); // after a power cut
    Bench e; e.on(600); e.off(30); e.in.counterM -= 300; e.run(1); CHECK(e.h.at(0).result == RegenResult::Ended); // small steps back mean nothing
    Bench f; f.on(600); f.off(30); f.in.hasCounter = false; f.in.counterM = 0; f.run(60); CHECK(f.h.at(0).result == RegenResult::Ended); CHECK(!f.h.sinceLast(f.in, m, s) || m == RegenRecord::UNKNOWN);
}
static void no_information_is_not_an_end() {
    Bench b; b.on(300); b.in.signal = DpfRegenSignal::Unknown; b.run(60); CHECK(b.h.active()); b.on(300); b.off(30);
    CHECK(b.h.count() == 1 && b.h.at(0).result == RegenResult::Ended); CHECK(b.h.at(0).durationS >= 658 && b.h.at(0).durationS <= 662);
    // Listening page or another tester: the board asks nothing, the engine may run.
    Bench l; l.on(300); l.in.silent = true; l.in.running = false; l.in.signal = DpfRegenSignal::Unknown; l.run(120); CHECK(l.h.active() && !l.h.at(0).stopped);
    l.in.silent = false; l.in.running = true; l.on(60); l.off(30); CHECK(l.h.count() == 1 && l.h.at(0).result == RegenResult::Ended);
    Bench c; c.on(300); c.in.signal = DpfRegenSignal::Unknown; c.run(700); CHECK(!c.h.active() && c.h.at(0).result == RegenResult::Unseen); CHECK(c.h.at(0).durationS <= 301);
}
static void kept_over_a_power_cut() {
    Bench b; b.on(600); CHECK(b.saves >= 4 && b.saves <= 7);                                  // start, then every two minutes
    RegenData data = b.h.data(); CHECK(RegenHistory::valid(data));
    Bench c; CHECK(c.h.restore(data)); CHECK(c.h.count() == 1 && !c.h.active() && c.h.at(0).result == RegenResult::Unseen);
    CHECK(c.h.at(0).durationS >= 590); c.in.counterM = b.in.counterM; c.on(100); CHECK(c.h.count() == 2 && c.h.at(0).result == RegenResult::Running && c.h.at(1).result == RegenResult::Unseen);
    c.off(30); Bench d; CHECK(!d.h.restore(c.h.data())); CHECK(d.h.count() == 2);                 // nothing to correct
    data.count = 99; CHECK(!RegenHistory::valid(data)); data = c.h.data(); data.version ^= 1; CHECK(!RegenHistory::valid(data));
    data = c.h.data(); data.records[0].result = static_cast<RegenResult>(77); CHECK(!RegenHistory::valid(data));
}
static void newest_first_and_the_oldest_is_dropped() {
    Bench b; for (int i = 0; i < REGEN_RECORDS + 3; ++i) { b.in.soot = 10.0f + static_cast<float>(i); b.on(60); b.off(30); }
    CHECK(b.h.count() == REGEN_RECORDS); for (uint8_t i = 0; i < REGEN_RECORDS; ++i) CHECK(b.h.at(i).sootStart == (10 + REGEN_RECORDS + 2 - i) * 10);
}
static void missing_values_stay_unknown() {
    Bench b; b.in.clockSec = 0; b.in.hasSoot = b.in.hasCounter = b.in.hasHottest = false; b.on(60); b.off(30); const RegenRecord &r = b.h.at(0);
    CHECK(r.startSec == 0 && r.endSec == 0 && r.sootStart == RegenRecord::NO_VALUE && r.sootEnd == RegenRecord::NO_VALUE && r.hottestC == RegenRecord::NO_VALUE && r.counterM == RegenRecord::UNKNOWN);
    uint32_t m = 0, s = 0; CHECK(!b.h.sinceLast(b.in, m, s)); CHECK(r.durationS == 60 || r.durationS == 59);
    Bench c; c.in.hasSoot = false; c.on(30); c.in.hasSoot = true; c.in.soot = -3.5f; c.on(30); c.off(30); CHECK(c.h.at(0).sootStart == -35 && c.h.at(0).sootEnd == -35);
    Bench d; d.on(60); d.off(30); d.in.clockSec -= 900000; CHECK(d.h.sinceLast(d.in, m, s) && s == RegenRecord::UNKNOWN); // clock set back
    for (RegenResult x : {RegenResult::Running, RegenResult::Ended, RegenResult::Interrupted, RegenResult::Unseen, RegenResult::Complete}) CHECK(strlen(regenResultName(x)) > 3);
}
// V13.2: emptied from the Card page. The one that is running must not be lost.
static void emptied_by_the_user() {
    Bench e; CHECK(!e.h.clear());                                                             // nothing there: nothing to store
    Bench b; b.on(60); b.off(30); b.on(60); b.off(30); CHECK(b.h.count() == 2); CHECK(b.h.clear()); CHECK(b.h.count() == 0 && !b.h.active() && RegenHistory::valid(b.h.data()));
    uint32_t m = 0, s = 0; CHECK(!b.h.sinceLast(b.in, m, s)); CHECK(b.h.at(0).startSec == 0);
    b.saves = 0; b.in.counterM = 100; b.off(60); CHECK(b.saves == 0 && b.h.count() == 0);       // a counter reset does not bring the old one back
    b.on(60); b.off(30); CHECK(b.h.count() == 1 && b.h.at(0).result == RegenResult::Ended);
    Bench r; r.on(60); r.off(30); r.in.soot = 31; r.on(60); CHECK(r.h.active() && r.h.count() == 2); CHECK(r.h.clear()); // during a regeneration
    CHECK(r.h.active() && r.h.count() == 1 && r.h.at(0).sootStart == 310); CHECK(!r.h.clear());
    r.on(60); r.off(30); CHECK(r.h.count() == 1 && r.h.at(0).result == RegenResult::Ended && r.h.at(0).durationS >= 115);
}
// V13.5: at how much measured soot the regenerations of the list started.
static void soot_at_the_start() {
    RegenData d; float low = 0, high = 0; CHECK(!RegenHistory::sootAtStart(d, low, high));
    d.count = 3; d.records[0].sootStart = 220; d.records[1].sootStart = RegenRecord::NO_VALUE; d.records[2].sootStart = 214;
    CHECK(RegenHistory::sootAtStart(d, low, high)); CHECK(low > 21.39f && low < 21.41f && high > 21.99f && high < 22.01f);
    d.count = 1; CHECK(RegenHistory::sootAtStart(d, low, high)); CHECK(low == high); d.records[0].sootStart = RegenRecord::NO_VALUE; CHECK(!RegenHistory::sootAtStart(d, low, high));
}
int main() {
    soot_at_the_start(); nothing_without_a_regeneration(); ended_by_the_ecu(); interrupted_by_stopping_the_engine(); complete_when_the_counter_is_reset();
    no_information_is_not_an_end(); kept_over_a_power_cut(); newest_first_and_the_oldest_is_dropped(); missing_values_stay_unknown(); emptied_by_the_user();
    printf("regen_history: %d checks, %d failures\n", checks, failures); return failures != 0;
}
