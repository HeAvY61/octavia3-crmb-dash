#pragma once

#include <stddef.h>
#include <stdint.h>

#include "dpf_analysis.h"
#include "obd_client.h"
#include "trip_meter.h"

/*
 * V13: the catalog of everything that a place on the screen can show. Each value has its
 * title, unit, decimals, colour and way of reading written once, in src/dash_values.cpp;
 * the pages only say which value goes where (src/config.h).
 *
 * A new value: a number at the end of ValueId, a row in the catalog, a pair in
 * src/ui_text_ro.h.
 *
 * No Arduino or LVGL dependency: tests/test_dash_values.cpp.
 */

// The numbers are stored in flash with the choice of the user: never change or reuse one.
enum class ValueId : uint8_t {
    None = 0,
    Coolant = 1, Oil, Battery, Boost, FuelNow, FuelAverage, TripDistance, TripTime, TripSpeed, Soot,
    RegenDistance, // since the last regeneration
    DpfPressure, Egt1, Egt3, Egt4, Load, Torque, IntakeAir, AmbientAir, Rpm, SootMeasured, AshMass,
    RegenTime,     // how long this regeneration has taken
    AmbientPressure, IntakePressure, Errors,
    Count
};
constexpr uint8_t VALUE_COUNT = static_cast<uint8_t>(ValueId::Count);

// The pages choose the real colours. White: in order. Blue: cold, or a regeneration.
enum class ValueColor : uint8_t { White, Grey, Blue, Yellow, Orange, Red };

// Everything that can be shown at one moment; who fills it: src/ui/values.h.
struct ValueSource {
    ObdReading signals[static_cast<uint8_t>(ObdSignal::Count)];
    DpfLimit limits[DPF_ROW_COUNT] = {}; // from analyzeDpf()
    bool hasAmbient = false;
    float ambientC = 0;
    // V13.9: the oil temperature of the instrument cluster, where the engine has none.
    bool hasClusterOil = false, clusterOilAsked = false; // asked: it may still come
    float clusterOilC = 0;
    bool hasFuelNow = false, fuelPerHour = false, fuelNowLimit = false;
    float fuelNow = 0;
    TripData trip; // the one that runs now
    float averageKmh = 0;
    bool hasConsumption = false, upperLimit = false;
    float consumption = 0;
    bool regenerating = false;
    uint32_t regenS = 0;
    bool old = false; // the last values, while the ECU is silent: grey, whatever they say

    ObdReading &at(ObdSignal signal) { return signals[static_cast<uint8_t>(signal)]; }
    const ObdReading &at(ObdSignal signal) const { return signals[static_cast<uint8_t>(signal)]; }
};

struct ValueInfo {
    ValueId id;
    const char *name;  // in the list for the user; English, see src/ui_text.h
    const char *title; // above the number, with the unit
    uint8_t decimals;
    uint8_t wishes;    // OBD_WISH_...: asked more often while it is on the screen
    bool (*read)(const ValueSource &source, float &value); // false: not known
    ValueColor (*color)(const ValueSource &source, float value);
};
const ValueInfo &valueInfo(ValueId id);

struct ShownValue {
    const char *title = ""; // constant text, in the language of the screen
    char text[16] = "";
    ValueColor color = ValueColor::White;
};
void showValue(ValueId id, const ValueSource &source, ShownValue &out);

// What really appears in a place: during a regeneration some values make room for others,
// and oil that the ECU does not give becomes sensor 3.
ValueId valueToShow(ValueId chosen, const ValueSource &source);
// The same for a whole page. A value that already has its own place does not come twice.
void valuesToShow(const ValueId *chosen, size_t count, const ValueSource &source, ValueId *shown);

// For ObdClient::setWishes(), from the values that really appear.
uint8_t valueWishes(const ValueId *values, size_t count);

// The places of the main page, as the user chose them.
struct SlotData { // stored as bytes
    static constexpr uint8_t VERSION = 1, SLOTS = 8;
    uint8_t version = VERSION;
    uint8_t values[SLOTS] = {};
};

class SlotChoice {
public:
    static constexpr uint8_t SLOTS = SlotData::SLOTS;
    SlotChoice() { reset(); }
    void reset(); // as in src/config.h
    // false: stored by another version; nothing changes. A value that is not known: empty.
    bool restore(const SlotData &data);
    const SlotData &data() const { return data_; }
    ValueId at(uint8_t slot) const;
    // The value that is there already: the place becomes empty. One from another place: the
    // two change places, so that nothing appears twice.
    void choose(uint8_t slot, ValueId value);

private:
    SlotData data_;
};
