// PC test: g++ -std=c++17 -Wall -Wextra tests/test_dash_values.cpp src/dash_values.cpp src/ui_text.cpp -o test_values
#include "../src/config.h"
#include "../src/ui_text.h"
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

static int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL %s:%d %s\n", __func__, __LINE__, #x); } } while (0)

static ValueSource source() {
    ValueSource s;
    const auto set = [&s](ObdSignal signal, float value) { s.at(signal).value = value; s.at(signal).state = ObdState::Value; };
    set(ObdSignal::CoolantTemp, 90.4f); set(ObdSignal::EcuVoltage, 14.26f); set(ObdSignal::ManifoldPressure, 151); set(ObdSignal::AmbientPressure, 100);
    set(ObdSignal::Rpm, 2000); set(ObdSignal::TorquePercent, 40); set(ObdSignal::TorqueReference, 400); set(ObdSignal::SootCalculated, 6.3f); set(ObdSignal::SootMeasured, 22);
    set(ObdSignal::DpfDistance, 212); set(ObdSignal::Egt3, 270); set(ObdSignal::Egt4, 612);
    s.limits[static_cast<uint8_t>(DpfRow::SootMeasured)] = DpfLimit::Amber; // the one shown as "Soot"
    s.hasFuelNow = true; s.fuelNow = 4.84f;
    s.trip.distanceM = 10120; s.trip.runningS = 3900; s.hasConsumption = true; s.consumption = 5.44f; s.averageKmh = 41.6f;
    return s;
}
static std::string text(ValueId id, const ValueSource &s) { ShownValue v; showValue(id, s, v); return v.text; }
static std::string title(ValueId id, const ValueSource &s) { ShownValue v; showValue(id, s, v); return v.title; }
static ValueColor color(ValueId id, const ValueSource &s) { ShownValue v; showValue(id, s, v); return v.color; }

static void every_value_is_complete() {
    setLanguage(Language::En); const ValueSource empty; std::set<std::string> names;
    for (uint8_t i = 1; i < VALUE_COUNT; ++i) {
        const ValueInfo &info = valueInfo(static_cast<ValueId>(i));
        CHECK(info.id == static_cast<ValueId>(i)); CHECK(info.read != nullptr); CHECK(names.insert(info.name).second);
        CHECK(strlen(info.name) <= 18); CHECK(strlen(info.title) <= 18);
        if (info.id == ValueId::TripDistance || info.id == ValueId::TripTime) continue; // always counted by the board
        CHECK(text(info.id, empty) == "--"); CHECK(color(info.id, empty) == ValueColor::Grey);
    }
    CHECK(text(ValueId::None, empty) == ""); CHECK(title(ValueId::None, empty) == "");
}
static void numbers() {
    const ValueSource s = source();
    CHECK(text(ValueId::Coolant, s) == "90"); CHECK(text(ValueId::Battery, s) == "14.3"); CHECK(text(ValueId::Boost, s) == "0.51");
    CHECK(text(ValueId::Torque, s) == "160"); CHECK(text(ValueId::Soot, s) == "22.0"); CHECK(text(ValueId::RegenDistance, s) == "212");
    CHECK(text(ValueId::TripDistance, s) == "10.1"); CHECK(text(ValueId::TripTime, s) == "1h05"); CHECK(text(ValueId::TripSpeed, s) == "42");
    ValueSource t = s; t.at(ObdSignal::ManifoldPressure).value = 99.7f; CHECK(text(ValueId::Boost, t) == "0.00"); // never "-0.00"
    t.at(ObdSignal::AmbientPressure).state = ObdState::Waiting; CHECK(text(ValueId::Boost, t) == "--");
    t.trip.runningS = 30; CHECK(text(ValueId::TripSpeed, t) == "--");
}
static void consumption() {
    setLanguage(Language::En); ValueSource s = source();
    CHECK(text(ValueId::FuelNow, s) == "4.8"); CHECK(title(ValueId::FuelNow, s) == "Fuel l/100 km"); CHECK(text(ValueId::FuelAverage, s) == "5.4");
    s.fuelPerHour = true; CHECK(title(ValueId::FuelNow, s) == "Fuel l/h"); s.upperLimit = true; CHECK(text(ValueId::FuelAverage, s) == "<5.4");
    s.hasFuelNow = false; CHECK(text(ValueId::FuelNow, s) == "--");
}
static void colors() {
    ValueSource s = source(); CHECK(color(ValueId::Coolant, s) == ValueColor::White); CHECK(color(ValueId::Soot, s) == ValueColor::Yellow);
    float &water = s.at(ObdSignal::CoolantTemp).value; water = 40; CHECK(color(ValueId::Coolant, s) == ValueColor::Blue);
    water = 111; CHECK(color(ValueId::Coolant, s) == ValueColor::Yellow); water = 116; CHECK(color(ValueId::Coolant, s) == ValueColor::Red);
    float &volts = s.at(ObdSignal::EcuVoltage).value; volts = 12.1f; CHECK(color(ValueId::Battery, s) == ValueColor::Yellow);
    s.at(ObdSignal::Rpm).value = 0; CHECK(color(ValueId::Battery, s) == ValueColor::White); // the engine is stopped: normal
}
static void old_values_are_grey() {
    ValueSource s = source(); s.old = true; s.at(ObdSignal::DtcCount).state = ObdState::Value; s.at(ObdSignal::DtcCount).value = 3; s.at(ObdSignal::CoolantTemp).value = 120;
    for (uint8_t i = 1; i < VALUE_COUNT; ++i) CHECK(color(static_cast<ValueId>(i), s) == ValueColor::Grey);
    CHECK(text(ValueId::Coolant, s) == "120"); // the number stays
}
static void oil_has_two_sources_and_a_substitute() {
    ValueSource s = source(); s.at(ObdSignal::OilTemp).state = ObdState::Unsupported;
    s.at(ObdSignal::OilTempUds).state = ObdState::Value; s.at(ObdSignal::OilTempUds).value = 96.4f;
    CHECK(text(ValueId::Oil, s) == "96"); CHECK(valueToShow(ValueId::Oil, s) == ValueId::Oil);
    s.at(ObdSignal::OilTempUds).state = ObdState::Waiting; CHECK(valueToShow(ValueId::Oil, s) == ValueId::Oil); // may still come
    s.at(ObdSignal::OilTempUds).state = ObdState::Unsupported; CHECK(valueToShow(ValueId::Oil, s) == ValueId::Egt3);
    { // V13.9: the oil of the instrument cluster, where the engine has none
        ValueSource c = s; c.clusterOilAsked = true; CHECK(valueToShow(ValueId::Oil, c) == ValueId::Oil); // still waited for
        CHECK(text(ValueId::Oil, c) == "--");
        c.hasClusterOil = true; c.clusterOilC = 86; CHECK(valueToShow(ValueId::Oil, c) == ValueId::Oil); CHECK(text(ValueId::Oil, c) == "86");
        c.clusterOilAsked = false; CHECK(valueToShow(ValueId::Oil, c) == ValueId::Oil);
        c.at(ObdSignal::OilTempUds).state = ObdState::Value; c.at(ObdSignal::OilTempUds).value = 91; // the engine's own value comes first
        CHECK(text(ValueId::Oil, c) == "91");
    }
    s.old = true; CHECK(valueToShow(ValueId::Oil, s) == ValueId::Oil); s.old = false; // nobody refuses anything while the ECU is silent
    s.at(ObdSignal::OilTemp).state = ObdState::Value; s.at(ObdSignal::OilTemp).value = 80; CHECK(text(ValueId::Oil, s) == "80");
}
static void a_regeneration_changes_two_values() {
    ValueSource s = source(); CHECK(valueToShow(ValueId::RegenDistance, s) == ValueId::RegenDistance);
    s.regenerating = true; s.regenS = 380; CHECK(valueToShow(ValueId::RegenDistance, s) == ValueId::RegenTime);
    CHECK(valueToShow(ValueId::FuelAverage, s) == ValueId::Egt4); CHECK(valueToShow(ValueId::Coolant, s) == ValueId::Coolant);
    CHECK(valueToShow(ValueId::None, s) == ValueId::None); CHECK(text(ValueId::RegenTime, s) == "6:20"); CHECK(color(ValueId::RegenTime, s) == ValueColor::Blue);
}
static void nothing_appears_twice() {
    ValueSource s = source(); ValueId shown[3];
    const ValueId usual[] = {ValueId::FuelAverage, ValueId::RegenDistance, ValueId::None}; s.regenerating = true;
    valuesToShow(usual, 3, s, shown); CHECK(shown[0] == ValueId::Egt4); CHECK(shown[1] == ValueId::RegenTime); CHECK(shown[2] == ValueId::None);
    const ValueId chosen[] = {ValueId::FuelAverage, ValueId::RegenDistance, ValueId::Egt4}; // sensor 4 has its own place
    valuesToShow(chosen, 3, s, shown); CHECK(shown[0] == ValueId::FuelAverage); CHECK(shown[1] == ValueId::RegenTime); CHECK(shown[2] == ValueId::Egt4);
    s.at(ObdSignal::OilTemp).state = s.at(ObdSignal::OilTempUds).state = ObdState::Unsupported;
    const ValueId oil[] = {ValueId::Egt3, ValueId::Oil, ValueId::None};
    valuesToShow(oil, 3, s, shown); CHECK(shown[0] == ValueId::Egt3); CHECK(shown[1] == ValueId::Oil);
}
static void both_languages() {
    const ValueSource s = source(); setLanguage(Language::Ro); CHECK(title(ValueId::Coolant, s) == "Apa C"); CHECK(title(ValueId::FuelNow, s) == "Consum l/100 km");
    setLanguage(Language::En); CHECK(title(ValueId::Coolant, s) == "Water C");
}
static void the_ecu_is_asked_for_what_is_seen() {
    const ValueId none[] = {ValueId::Coolant, ValueId::None}, some[] = {ValueId::FuelNow, ValueId::Boost};
    const ValueId turbo[] = {ValueId::Boost, ValueId::Load}; CHECK(valueWishes(turbo, 2) == 0); // it already comes with the others, as often
    const ValueId sensor[] = {ValueId::Boost, ValueId::Egt4}; CHECK(valueWishes(sensor, 2) == (OBD_WISH_BOOST | OBD_WISH_EGT4));
    CHECK(valueWishes(none, 2) == 0); CHECK(valueWishes(some, 2) == (OBD_WISH_CONSUMPTION | OBD_WISH_BOOST));
}
static void slots_as_the_user_wants() {
    SlotChoice c; for (uint8_t i = 0; i < SlotChoice::SLOTS; ++i) CHECK(c.at(i) == MAIN_PAGE_VALUES[i]);
    c.choose(3, ValueId::Torque); CHECK(c.at(3) == ValueId::Torque);
    c.choose(3, ValueId::Torque); CHECK(c.at(3) == ValueId::Torque);         // V13.6: the same one again changes nothing
    c.choose(3, ValueId::None); CHECK(c.at(3) == ValueId::None);
    c.choose(3, c.at(0)); CHECK(c.at(3) == MAIN_PAGE_VALUES[0]); CHECK(c.at(0) == ValueId::None); // moved, not doubled
    c.choose(3, c.at(1)); CHECK(c.at(3) == MAIN_PAGE_VALUES[1]); CHECK(c.at(1) == MAIN_PAGE_VALUES[0]); // swapped
    SlotChoice d; CHECK(d.restore(c.data())); for (uint8_t i = 0; i < SlotChoice::SLOTS; ++i) CHECK(d.at(i) == c.at(i));
    SlotData bad = c.data(); bad.version = 9; SlotChoice e; CHECK(!e.restore(bad)); CHECK(e.at(0) == MAIN_PAGE_VALUES[0]);
    bad = c.data(); bad.values[2] = 250; CHECK(e.restore(bad)); CHECK(e.at(2) == ValueId::None); // from a newer version
    d.reset(); for (uint8_t i = 0; i < SlotChoice::SLOTS; ++i) CHECK(d.at(i) == MAIN_PAGE_VALUES[i]);
    c.choose(99, ValueId::Oil); c.choose(0, static_cast<ValueId>(200)); CHECK(c.at(99) == ValueId::None); CHECK(c.at(0) == ValueId::None);
}
// Stored in flash: a number must never get another meaning.
static void numbers_are_fixed() {
    CHECK(static_cast<int>(ValueId::Coolant) == 1); CHECK(static_cast<int>(ValueId::Boost) == 4); CHECK(static_cast<int>(ValueId::RegenDistance) == 11);
    CHECK(static_cast<int>(ValueId::Errors) == 26);
}
int main() {
    every_value_is_complete(); numbers(); consumption(); colors(); old_values_are_grey(); oil_has_two_sources_and_a_substitute(); a_regeneration_changes_two_values(); nothing_appears_twice();
    both_languages(); the_ecu_is_asked_for_what_is_seen(); slots_as_the_user_wants(); numbers_are_fixed();
    printf("test_dash_values: %d checks, %d failures\n", checks, failures); return failures != 0;
}
