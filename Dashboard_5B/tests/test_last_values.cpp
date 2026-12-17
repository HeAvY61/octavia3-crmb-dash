// PC test: g++ -std=c++17 -Wall -Wextra tests/test_last_values.cpp src/last_values.cpp -o test_last_values
#include "../src/last_values.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static ObdReading reading(float value, ObdState state = ObdState::Value) { ObdReading r; r.value = value; r.state = state; return r; }

static void what_is_kept() {
    for (ObdSignal s : {ObdSignal::CoolantTemp, ObdSignal::OilTemp, ObdSignal::OilTempUds, ObdSignal::EcuVoltage, ObdSignal::DtcCount, ObdSignal::IntakeAirTemp,
                        ObdSignal::SootCalculated, ObdSignal::SootMeasured, ObdSignal::AshMass, ObdSignal::AshVolume, ObdSignal::DpfDistance,
                        ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4}) CHECK(LastValues::keeps(s));
    // Old values of these would be taken for the present ones.
    for (ObdSignal s : {ObdSignal::Rpm, ObdSignal::Speed, ObdSignal::EngineLoad, ObdSignal::ManifoldPressure, ObdSignal::AmbientPressure, ObdSignal::TorquePercent,
                        ObdSignal::TorqueReference, ObdSignal::DpfPressure, ObdSignal::DpfPressureOffset, ObdSignal::RegenLock, ObdSignal::Count}) CHECK(!LastValues::keeps(s));
}
static constexpr uint32_t T0 = 0xFFFFC000u; // millis() wraps during the tests
static void notes_only_real_values() {
    LastValues v; CHECK(v.empty());
    v.note(ObdSignal::Rpm, reading(1800), T0); v.note(ObdSignal::CoolantTemp, reading(5, ObdState::Waiting), T0); v.note(ObdSignal::CoolantTemp, reading(NAN), T0); v.keep(T0, 1); CHECK(v.empty());
    v.note(ObdSignal::CoolantTemp, reading(89), T0); CHECK(v.empty()); v.keep(T0, 2); CHECK(!v.empty()); // the first ones in the life of the board: at once
    v.note(ObdSignal::CoolantTemp, reading(0, ObdState::NoReply), T0 + 1000); v.keep(T0 + 1000, 3); // a late answer: the last one stays
    CHECK(v.at(ObdSignal::CoolantTemp).state == ObdState::Value); CHECK(v.at(ObdSignal::CoolantTemp).value == 89); CHECK(v.clockSec() == 3);
    CHECK(v.at(ObdSignal::OilTemp).state == ObdState::Waiting); CHECK(v.at(ObdSignal::Rpm).state == ObdState::Waiting);
    float c = 0; CHECK(!v.ambient(c)); v.noteAmbient(-4.5f, T0 + 2000); v.keep(T0 + 2000, 4); CHECK(v.ambient(c)); CHECK(c == -4.5f);
}
static LastValues some() {
    LastValues v; v.note(ObdSignal::SootMeasured, reading(-0.4f), T0); v.note(ObdSignal::Egt4, reading(597), T0); v.noteAmbient(7, T0); v.keep(T0, 850000000); return v;
}
// One second after the other: the ECU gives only the coolant and, if asked, the soot.
static void drive(LastValues &v, uint32_t fromMs, uint32_t seconds, uint32_t clock, bool soot) {
    for (uint32_t s = 0; s < seconds; ++s) {
        v.note(ObdSignal::CoolantTemp, reading(90), fromMs + s * 1000);
        if (soot) v.note(ObdSignal::SootMeasured, reading(12), fromMs + s * 1000);
        v.keep(fromMs + s * 1000, clock + s);
    }
}
static void an_old_value_never_gets_a_new_date() {
    LastValues v; CHECK(v.restore(some().data()));
    drive(v, T0, 20, 860000000, false); // the ignition on for a moment: not everything was read
    CHECK(v.clockSec() == 850000000); CHECK(v.at(ObdSignal::SootMeasured).value == -0.4f); CHECK(v.at(ObdSignal::CoolantTemp).state == ObdState::Waiting);
    drive(v, T0 + 3600000, 20, 861000000, false); CHECK(v.clockSec() == 850000000); // twice is not one long
    drive(v, T0 + 7200000, 70, 862000000, false); // long enough: only what was read now
    CHECK(v.clockSec() == 862000069); CHECK(v.at(ObdSignal::CoolantTemp).value == 90); CHECK(v.at(ObdSignal::SootMeasured).state == ObdState::Waiting);
    float c = 0; CHECK(!v.ambient(c)); CHECK(LastValues::valid(v.data()));
}
static void a_value_that_is_no_longer_given_leaves() {
    LastValues v; drive(v, T0, 100, 860000000, true); CHECK(v.at(ObdSignal::SootMeasured).value == 12);
    drive(v, T0 + 100000, 50, 860000100, false); CHECK(v.at(ObdSignal::SootMeasured).value == 12);
    drive(v, T0 + 150000, 30, 860000150, false); CHECK(v.at(ObdSignal::SootMeasured).state == ObdState::Waiting); CHECK(v.at(ObdSignal::CoolantTemp).value == 90);
}
static void a_short_silence_changes_nothing() {
    LastValues v; CHECK(v.restore(some().data())); drive(v, T0, 70, 860000000, true); drive(v, T0 + 80000, 5, 860000080, true); // VCDS for a few seconds
    CHECK(v.clockSec() == 860000084); CHECK(v.at(ObdSignal::SootMeasured).value == 12);
}
static void comes_back_the_same() {
    const LastValues v = some(); const LastValuesData stored = v.data(); CHECK(LastValues::valid(stored));
    LastValues w; CHECK(w.restore(stored)); CHECK(w.clockSec() == 850000000); CHECK(memcmp(&w.data(), &stored, sizeof(stored)) == 0);
    CHECK(w.at(ObdSignal::SootMeasured).value == -0.4f); float c = 0; CHECK(w.ambient(c)); CHECK(c == 7);
    CHECK(sizeof(LastValuesData) == 12 + 4 * (static_cast<size_t>(ObdSignal::Count) + 1)); // no padding in what is stored
}
static void bad_data_is_refused() {
    const auto refused = [](void (*spoil)(LastValuesData &)) {
        LastValuesData d = some().data(); spoil(d); LastValues w; w.note(ObdSignal::AshMass, reading(70), T0); w.keep(T0, 1);
        const bool no = !w.restore(d); return no && w.at(ObdSignal::AshMass).value == 70; // nothing changes
    };
    CHECK(refused([](LastValuesData &d) { d.version = 0; })); CHECK(refused([](LastValuesData &d) { d.version ^= 2; }));
    CHECK(refused([](LastValuesData &d) { d.count -= 1; }));                       // another list of values
    CHECK(refused([](LastValuesData &d) { d.known |= 1u << 0; }));                 // an rpm is never kept
    CHECK(refused([](LastValuesData &d) { d.known |= 1u << 31; }));
    CHECK(refused([](LastValuesData &d) { d.values[static_cast<size_t>(ObdSignal::Egt4)] = NAN; }));
    CHECK(refused([](LastValuesData &d) { d.ambientC = INFINITY; }));
    CHECK(refused([](LastValuesData &d) { memset(static_cast<void *>(&d), 0, sizeof(d)); })); CHECK(refused([](LastValuesData &d) { memset(static_cast<void *>(&d), 0xFF, sizeof(d)); }));
}

int main() {
    what_is_kept(); notes_only_real_values(); comes_back_the_same(); bad_data_is_refused();
    an_old_value_never_gets_a_new_date(); a_value_that_is_no_longer_given_leaves(); a_short_silence_changes_nothing();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
