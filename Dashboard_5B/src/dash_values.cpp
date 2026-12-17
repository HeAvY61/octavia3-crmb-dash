#include "dash_values.h"

#include <math.h>
#include <stdio.h>

#include "config.h"
#include "ui_text.h"

namespace {

bool known(const ObdReading &reading) { return reading.state == ObdState::Value; }

template <ObdSignal SIGNAL> bool signal(const ValueSource &source, float &value) {
    value = source.at(SIGNAL).value;
    return known(source.at(SIGNAL));
}

bool oil(const ValueSource &source, float &value) {
    if (signal<ObdSignal::OilTemp>(source, value) || signal<ObdSignal::OilTempUds>(source, value)) return true;
    value = source.clusterOilC;
    return source.hasClusterOil;
}

bool boost(const ValueSource &source, float &value) { // bar over the ambient pressure
    value = (source.at(ObdSignal::ManifoldPressure).value - source.at(ObdSignal::AmbientPressure).value) / 100.0f;
    return known(source.at(ObdSignal::ManifoldPressure)) && known(source.at(ObdSignal::AmbientPressure));
}

bool torque(const ValueSource &source, float &value) { // Nm
    value = source.at(ObdSignal::TorquePercent).value * source.at(ObdSignal::TorqueReference).value / 100.0f;
    return known(source.at(ObdSignal::TorquePercent)) && known(source.at(ObdSignal::TorqueReference));
}

bool ambientAir(const ValueSource &source, float &value) { value = source.ambientC; return source.hasAmbient; }
bool fuelNow(const ValueSource &source, float &value) { value = source.fuelNow; return source.hasFuelNow; }
bool fuelAverage(const ValueSource &source, float &value) { value = source.consumption; return source.hasConsumption; }
bool tripDistance(const ValueSource &source, float &value) { value = source.trip.distanceM / 1000.0f; return true; }
bool tripTime(const ValueSource &source, float &value) { value = static_cast<float>(source.trip.runningS); return true; }
bool tripSpeed(const ValueSource &source, float &value) { value = source.averageKmh; return source.trip.runningS >= 60; }
bool regenTime(const ValueSource &source, float &value) { value = static_cast<float>(source.regenS); return source.regenerating; }

ValueColor plain(const ValueSource &, float) { return ValueColor::White; }
ValueColor blue(const ValueSource &, float) { return ValueColor::Blue; }

ValueColor coolantColor(const ValueSource &, float value) {
    return value >= COOLANT_RED_C ? ValueColor::Red : value >= COOLANT_YELLOW_C ? ValueColor::Yellow :
           value < COOLANT_COLD_C ? ValueColor::Blue : ValueColor::White;
}

ValueColor batteryColor(const ValueSource &source, float value) {
    const ObdReading &rpm = source.at(ObdSignal::Rpm);
    if (!known(rpm) || rpm.value < ENGINE_RUNNING_RPM) return ValueColor::White;
    return value < BATTERY_RED_V ? ValueColor::Red : value < BATTERY_YELLOW_V ? ValueColor::Yellow : ValueColor::White;
}

ValueColor errorsColor(const ValueSource &, float value) { return value >= 1.0f ? ValueColor::Yellow : ValueColor::White; }

template <DpfRow ROW> ValueColor limit(const ValueSource &source, float) { // the tables of limits
    switch (source.limits[static_cast<uint8_t>(ROW)]) {
        case DpfLimit::Amber:
        case DpfLimit::Suspect: return ValueColor::Yellow;
        case DpfLimit::Orange: return ValueColor::Orange;
        case DpfLimit::Red: return ValueColor::Red;
        default: return ValueColor::White;
    }
}

constexpr uint8_t FUEL = OBD_WISH_CONSUMPTION;

constexpr ValueInfo CATALOG[] = {
    // number, name in the list, title with the unit, decimals, wishes, reading, colour
    {ValueId::None, "Nothing", "", 0, 0, nullptr, plain},
    {ValueId::Coolant, "Water", "Water C", 0, 0, signal<ObdSignal::CoolantTemp>, coolantColor},
    {ValueId::Oil, "Oil", "Oil C", 0, 0, oil, plain}, // no limits until compared with the car
    {ValueId::Battery, "Battery", "Battery V", 1, 0, signal<ObdSignal::EcuVoltage>, batteryColor},
    {ValueId::Boost, "Turbo", "Turbo bar", 2, OBD_WISH_BOOST, boost, plain},
    {ValueId::FuelNow, "Fuel now", "Fuel l/100 km", 1, FUEL, fuelNow, plain},
    {ValueId::FuelAverage, "Fuel average", "Average l/100 km", 1, 0, fuelAverage, plain},
    {ValueId::TripDistance, "Trip distance", "Trip km", 1, 0, tripDistance, plain},
    {ValueId::TripTime, "Trip time", "Trip time", 0, 0, tripTime, plain},
    {ValueId::TripSpeed, "Average speed", "Average km/h", 0, 0, tripSpeed, plain},
    // The measured one: the calculated one jumps to it when a regeneration starts (seen: 6 g instead of 22).
    {ValueId::Soot, "Soot", "Soot g", 1, 0, signal<ObdSignal::SootMeasured>, limit<DpfRow::SootMeasured>},
    {ValueId::RegenDistance, "Km since regen.", "Since regen. km", 0, 0, signal<ObdSignal::DpfDistance>, limit<DpfRow::Distance>},
    {ValueId::DpfPressure, "DPF pressure", "DPF hPa", 0, OBD_WISH_PRESSURE, signal<ObdSignal::DpfPressure>, limit<DpfRow::Pressure>},
    {ValueId::Egt1, "EGT 1", "EGT 1 C", 0, OBD_WISH_EGT1, signal<ObdSignal::Egt1>, limit<DpfRow::Egt1>},
    {ValueId::Egt3, "EGT 3", "EGT 3 C", 0, OBD_WISH_EGT3, signal<ObdSignal::Egt3>, limit<DpfRow::Egt3>},
    {ValueId::Egt4, "EGT 4", "EGT 4 C", 0, OBD_WISH_EGT4, signal<ObdSignal::Egt4>, limit<DpfRow::Egt4>},
    {ValueId::Load, "Engine load", "Load %", 0, 0, signal<ObdSignal::EngineLoad>, plain},
    {ValueId::Torque, "Torque", "Torque Nm", 0, 0, torque, plain},
    {ValueId::IntakeAir, "Intake air", "Intake air C", 0, 0, signal<ObdSignal::IntakeAirTemp>, plain},
    {ValueId::AmbientAir, "Outside air", "Outside air C", 0, 0, ambientAir, plain},
    {ValueId::Rpm, "Engine speed", "Engine rpm", 0, 0, signal<ObdSignal::Rpm>, plain},
    {ValueId::SootMeasured, "Measured soot", "Measured soot g", 1, 0, signal<ObdSignal::SootMeasured>, limit<DpfRow::SootMeasured>},
    {ValueId::AshMass, "Ash", "Ash g", 1, 0, signal<ObdSignal::AshMass>, limit<DpfRow::AshMass>},
    {ValueId::RegenTime, "Regen. time", "Regen. min", 0, 0, regenTime, blue},
    {ValueId::AmbientPressure, "Outside pressure", "Outside kPa", 0, 0, signal<ObdSignal::AmbientPressure>, plain},
    {ValueId::IntakePressure, "Intake pressure", "Intake kPa", 0, OBD_WISH_BOOST, signal<ObdSignal::ManifoldPressure>, plain},
    {ValueId::Errors, "Engine errors", "Engine errors", 0, 0, signal<ObdSignal::DtcCount>, errorsColor},
};

constexpr bool inOrder() {
    for (size_t i = 0; i < sizeof(CATALOG) / sizeof(CATALOG[0]); ++i)
        if (static_cast<size_t>(CATALOG[i].id) != i) return false;
    return true;
}
static_assert(sizeof(CATALOG) / sizeof(CATALOG[0]) == VALUE_COUNT, "Each ValueId needs a row in the catalog");
static_assert(inOrder(), "The rows of the catalog are in the order of ValueId");

// The ECU has said no; a value that may still come is waited for.
bool refused(const ObdReading &reading) {
    return reading.state == ObdState::Unsupported || reading.state == ObdState::NoIdentifier || reading.state == ObdState::NoReply;
}

} // namespace

const ValueInfo &valueInfo(ValueId id) { return CATALOG[id < ValueId::Count ? static_cast<uint8_t>(id) : 0]; }

void showValue(ValueId id, const ValueSource &source, ShownValue &out) {
    const ValueInfo &info = valueInfo(id);
    out.title = info.title[0] == 0 ? "" : tr(info.title);
    out.color = ValueColor::White;
    out.text[0] = 0;
    if (info.read == nullptr) return;
    if (id == ValueId::FuelNow && source.fuelPerHour) out.title = tr("Fuel l/h");
    float value = 0;
    if (!info.read(source, value)) {
        out.color = ValueColor::Grey;
        snprintf(out.text, sizeof(out.text), "--");
        return;
    }
    out.color = source.old ? ValueColor::Grey : info.color(source, value);
    const unsigned long whole = value > 0 ? static_cast<unsigned long>(value) : 0;
    if (id == ValueId::TripTime) { // hours and minutes
        snprintf(out.text, sizeof(out.text), "%luh%02lu", whole / 3600, whole / 60 % 60);
        return;
    }
    if (id == ValueId::RegenTime) { // minutes and seconds
        snprintf(out.text, sizeof(out.text), "%lu:%02lu", whole / 60, whole % 60);
        return;
    }
    const float scale = info.decimals == 0 ? 1.0f : info.decimals == 1 ? 10.0f : 100.0f;
    if (fabsf(value) * scale < 0.5f) value = 0; // never "-0.00"
    const bool most = (id == ValueId::FuelNow && source.fuelNowLimit) || (id == ValueId::FuelAverage && source.upperLimit);
    snprintf(out.text, sizeof(out.text), "%s%.*f", most ? "<" : "", info.decimals, static_cast<double>(value));
}

ValueId valueToShow(ValueId chosen, const ValueSource &source) {
    if (source.regenerating)
        for (const ValueSwap &swap : REGENERATION_SWAPS)
            if (swap.usual == chosen) return swap.regenerating;
    if (!source.old && chosen == ValueId::Oil && refused(source.at(ObdSignal::OilTemp)) && refused(source.at(ObdSignal::OilTempUds)) &&
        !source.hasClusterOil && !source.clusterOilAsked) return ValueId::Egt3;
    return chosen;
}

void valuesToShow(const ValueId *chosen, size_t count, const ValueSource &source, ValueId *shown) {
    for (size_t i = 0; i < count; ++i) {
        shown[i] = valueToShow(chosen[i], source);
        for (size_t other = 0; other < count; ++other)
            if (other != i && chosen[other] == shown[i]) shown[i] = chosen[i];
    }
}

uint8_t valueWishes(const ValueId *values, size_t count) {
    uint8_t wishes = 0;
    for (size_t i = 0; i < count; ++i) wishes |= valueInfo(values[i]).wishes;
    // Alone, the turbo pressure already comes as often as the other slow values; a turn of its
    // own would only delay them.
    return wishes == OBD_WISH_BOOST ? 0 : wishes;
}

// The defaults of the main page: each value once, and only from what the user can choose, so
// that it can be put back from Settings.
constexpr bool defaultsAreRight() {
    for (size_t i = 0; i < SlotChoice::SLOTS; ++i) {
        if (MAIN_PAGE_VALUES[i] == ValueId::None) continue;
        bool offered = false;
        for (const ValueId value : CHOICE_VALUES) offered = offered || value == MAIN_PAGE_VALUES[i];
        if (!offered) return false;
        for (size_t other = 0; other < i; ++other)
            if (MAIN_PAGE_VALUES[other] == MAIN_PAGE_VALUES[i]) return false;
    }
    return true;
}
static_assert(defaultsAreRight(), "MAIN_PAGE_VALUES: each value once, and also in CHOICE_VALUES");

void SlotChoice::reset() {
    static_assert(sizeof(MAIN_PAGE_VALUES) / sizeof(MAIN_PAGE_VALUES[0]) == SLOTS, "The main page has 8 places");
    for (uint8_t i = 0; i < SLOTS; ++i) data_.values[i] = static_cast<uint8_t>(MAIN_PAGE_VALUES[i]);
}

bool SlotChoice::restore(const SlotData &data) {
    if (data.version != SlotData::VERSION) return false;
    data_ = data;
    for (uint8_t &value : data_.values)
        if (value >= VALUE_COUNT) value = 0;
    return true;
}

ValueId SlotChoice::at(uint8_t slot) const { return slot < SLOTS ? static_cast<ValueId>(data_.values[slot]) : ValueId::None; }

void SlotChoice::choose(uint8_t slot, ValueId value) {
    if (slot >= SLOTS || value >= ValueId::Count) return;
    const ValueId before = at(slot);
    if (value == before) return;
    for (uint8_t i = 0; value != ValueId::None && i < SLOTS; ++i)
        if (i != slot && at(i) == value) data_.values[i] = static_cast<uint8_t>(before);
    data_.values[slot] = static_cast<uint8_t>(value);
}
