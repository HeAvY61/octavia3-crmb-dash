#pragma once

#include "../obd_client.h"
#include "constants.h"

/*
 * What can be asked and what the answer means: the identifiers of each value, the formulas,
 * the plausible limits and the order of the rounds. Only data and pure functions.
 * To add or to change an identifier, start here.
 */

namespace obd {

struct PidDefinition {
    uint8_t pid;
    uint8_t length; // data bytes
    ObdSignal signal;
    const char *name;
};

inline constexpr PidDefinition PIDS[] = {
    {0x0C, 2, ObdSignal::Rpm, "01 0C"},
    {0x0D, 1, ObdSignal::Speed, "01 0D"},
    // From here down: slow signals, read in turn.
    {0x04, 1, ObdSignal::EngineLoad, "01 04"},
    {0x0B, 1, ObdSignal::ManifoldPressure, "01 0B"},
    {0x05, 1, ObdSignal::CoolantTemp, "01 05"},
    {0x0F, 1, ObdSignal::IntakeAirTemp, "01 0F"},
    {0x5C, 1, ObdSignal::OilTemp, "01 5C"},
    {0x33, 1, ObdSignal::AmbientPressure, "01 33"},
    {0x42, 2, ObdSignal::EcuVoltage, "01 42"},
    {0x62, 1, ObdSignal::TorquePercent, "01 62"},
    {0x63, 2, ObdSignal::TorqueReference, "01 63"},
    {0x01, 4, ObdSignal::DtcCount, "01 01"},
};
constexpr uint8_t PID_COUNT = sizeof(PIDS) / sizeof(PIDS[0]);
constexpr uint8_t FIRST_SLOW_PID = 2;

// In the order of ObdExtra.
inline constexpr uint8_t EXTRA_PIDS[] = {0x10, 0x23, 0x46, 0x49, 0x69, 0x77, 0x8B, 0x34, 0x4F,
                                         0x4C, 0x11, 0x35, 0x1F, 0x31, 0x30, 0x21, 0x67, // V13.3
                                         0x24}; // V13.7
static_assert(sizeof(EXTRA_PIDS) == OBD_EXTRA_COUNT, "Each ObdExtra needs its PID");
// 8B every fourth request, so that a regeneration is seen within a few seconds. Air flow and
// lambda one after the other each 4 s, for the consumption. The outside temperature and the
// scale of lambda change slowly or never: once in 24 s. V13.5: the rail and the pedal are no
// longer here, they come with the study values below. V13.7: of the two lambdas only one is asked,
// see ObdClient::extraAllowed().
inline constexpr ObdExtra EXTRA_ORDER[] = {
    ObdExtra::Aftertreatment, ObdExtra::AirFlow, ObdExtra::Lambda, ObdExtra::LambdaVoltage, ObdExtra::LambdaScale,
    ObdExtra::Aftertreatment, ObdExtra::AirFlow, ObdExtra::Lambda, ObdExtra::LambdaVoltage, ObdExtra::Egr,
    ObdExtra::Aftertreatment, ObdExtra::AirFlow, ObdExtra::Lambda, ObdExtra::LambdaVoltage, ObdExtra::ChargeAir,
    ObdExtra::Aftertreatment, ObdExtra::AirFlow, ObdExtra::Lambda, ObdExtra::LambdaVoltage, ObdExtra::AmbientTemp,
    ObdExtra::Aftertreatment, ObdExtra::AirFlow, ObdExtra::Lambda, ObdExtra::LambdaVoltage, ObdExtra::Egr,
    ObdExtra::Aftertreatment, ObdExtra::AirFlow, ObdExtra::Lambda, ObdExtra::LambdaVoltage, ObdExtra::ChargeAir,
};
constexpr uint8_t EXTRA_ORDER_SIZE = sizeof(EXTRA_ORDER) / sizeof(EXTRA_ORDER[0]);
// V13.3, one each second: the rail and the pedal change fast, so each comes every 3 s; the two
// throttle values every 10 s or so; the counters, which hardly change, once in 48 s.
inline constexpr ObdExtra STUDY_ORDER[] = {
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::ThrottleAsked, ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::Throttle,
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::RunTime,       ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::ThrottleAsked,
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::Throttle,      ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::ClearedKm,
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::ThrottleAsked, ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::Throttle,
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::ClearedWarmUps, ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::ThrottleAsked,
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::Throttle,      ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::WarningKm,
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::ThrottleAsked, ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::Throttle,
    ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::Coolant2,      ObdExtra::RailPressure, ObdExtra::Pedal, ObdExtra::Lambda2,
};
constexpr uint8_t STUDY_ORDER_SIZE = sizeof(STUDY_ORDER) / sizeof(STUDY_ORDER[0]);
constexpr uint8_t STUDY_ALWAYS = 2; // the first ones come on a slow ECU too
constexpr bool eachExtraIsAsked() {
    for (uint8_t extra = 0; extra < OBD_EXTRA_COUNT; ++extra) {
        bool asked = false;
        for (ObdExtra which : EXTRA_ORDER) asked = asked || static_cast<uint8_t>(which) == extra;
        for (ObdExtra which : STUDY_ORDER) asked = asked || static_cast<uint8_t>(which) == extra;
        if (!asked) return false;
    }
    return true;
}
static_assert(eachExtraIsAsked(), "An ObdExtra that is in no list is never asked");

enum class Raw : uint8_t { U8, U16, S16, U32 };
constexpr uint8_t ALWAYS = 0xFF;

// A possible source for a signal. The table order is the order of the attempts.
struct Candidate {
    ObdSignal signal;
    uint8_t service;
    uint16_t id;
    uint8_t length;     // data bytes, exactly
    uint8_t supportBit; // the bit of the first byte that announces the sensor
    uint8_t offset;
    Raw raw;
    uint16_t divisor;
    float bias;
    const char *name;
};

inline constexpr Candidate CANDIDATES[] = {
    {ObdSignal::SootCalculated, READ_DID, 0x2609, 2, ALWAYS, 0, Raw::S16, 100, 0, "22 2609"},
    {ObdSignal::SootCalculated, READ_DID, 0x208B, 2, ALWAYS, 0, Raw::U16, 100, 0, "22 208B"},
    {ObdSignal::SootCalculated, READ_DID, 0x114F, 2, ALWAYS, 0, Raw::U16, 100, 0, "22 114F"},
    {ObdSignal::SootMeasured, READ_DID, 0x1ABE, 2, ALWAYS, 0, Raw::S16, 100, 0, "22 1ABE"},
    {ObdSignal::SootMeasured, READ_DID, 0x208C, 2, ALWAYS, 0, Raw::S16, 100, 0, "22 208C"},
    {ObdSignal::SootMeasured, READ_DID, 0x114E, 2, ALWAYS, 0, Raw::S16, 100, 0, "22 114E"},
    {ObdSignal::AshMass, READ_DID, 0x406C, 2, ALWAYS, 0, Raw::U16, 100, 0, "22 406C"},
    {ObdSignal::AshMass, READ_DID, 0x178C, 2, ALWAYS, 0, Raw::U16, 10, 0, "22 178C"},
    {ObdSignal::DpfDistance, READ_DID, 0x1ABA, 2, ALWAYS, 0, Raw::U16, 10, 0, "22 1ABA"},
    {ObdSignal::DpfDistance, READ_DID, 0x208D, 2, ALWAYS, 0, Raw::U16, 10, 0, "22 208D"},
    {ObdSignal::DpfDistance, READ_DID, 0x1156, 4, ALWAYS, 0, Raw::U32, 1000, 0, "22 1156"},
    {ObdSignal::RegenLock, READ_DID, 0x1AC8, 1, ALWAYS, 0, Raw::U8, 1, 0, "22 1AC8"},
    {ObdSignal::DpfPressure, MODE_01, 0x7A, 7, 0, 1, Raw::S16, 10, 0, "01 7A"}, // 0.01 kPa = 0.1 hPa
    {ObdSignal::Egt1, MODE_01, 0x78, 9, 0, 1, Raw::U16, 10, -40, "01 78"},
    {ObdSignal::Egt3, MODE_01, 0x7C, 9, 0, 1, Raw::U16, 10, -40, "01 7C"},
    {ObdSignal::Egt3, MODE_01, 0x78, 9, 2, 5, Raw::U16, 10, -40, "01 78"},
    {ObdSignal::Egt3, READ_DID, 0x11B2, 2, ALWAYS, 0, Raw::U16, 10, -273.1f, "22 11B2"},
    {ObdSignal::Egt4, MODE_01, 0x7C, 9, 1, 3, Raw::U16, 10, -40, "01 7C"},
    {ObdSignal::Egt4, MODE_01, 0x78, 9, 3, 7, Raw::U16, 10, -40, "01 78"},
    {ObdSignal::Egt4, READ_DID, 0x10F9, 2, ALWAYS, 0, Raw::U16, 10, -273.1f, "22 10F9"},
    {ObdSignal::OilTempUds, READ_DID, 0x11BE, 2, ALWAYS, 0, Raw::U16, 10, -273.1f, "22 11BE"},
};
constexpr uint8_t CANDIDATES_SIZE = sizeof(CANDIDATES) / sizeof(CANDIDATES[0]);

// DPF pressure before the correction, 1 hPa per unit (src/dpf_raw.h).
constexpr uint16_t RAW_DID = 0x14F5;
constexpr uint8_t RAW_DID_LENGTH = 2;

inline constexpr ObdSignal DPF_PAGE[] = {
    ObdSignal::SootCalculated, ObdSignal::SootMeasured, ObdSignal::DpfPressure, ObdSignal::AshMass,
    ObdSignal::DpfDistance, ObdSignal::RegenLock, ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4,
};
inline constexpr ObdSignal EGT_PAGE[] = {ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4};
// The rare reading for the log: all of them, also the oil (V13).
inline constexpr ObdSignal RARE_PAGE[] = {
    ObdSignal::SootCalculated, ObdSignal::SootMeasured, ObdSignal::DpfPressure, ObdSignal::AshMass,
    ObdSignal::DpfDistance, ObdSignal::RegenLock, ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4,
    ObdSignal::OilTempUds,
};

// V13: what is on the screen, in the order of the requests.
// Water and battery have warning lights: they do not wait for what is on the screen. Only in
// the first of those turns, so that a slow ECU still gives the rest.
inline constexpr uint8_t WARNING_PIDS[] = {0x05, 0x42};
struct Wish {
    uint8_t bit;    // OBD_WISH_...
    uint8_t pid;    // Mode 01; 0 = the source already found for "signal"
    ObdSignal signal;
};
inline constexpr Wish WISHES[] = {
    {OBD_WISH_CONSUMPTION, 0x10, ObdSignal::Count}, {OBD_WISH_BOOST, 0x0B, ObdSignal::ManifoldPressure},
    {OBD_WISH_CONSUMPTION, 0x34, ObdSignal::Count}, {OBD_WISH_CONSUMPTION, 0x24, ObdSignal::Count}, {OBD_WISH_EGT4, 0, ObdSignal::Egt4},
    {OBD_WISH_CONSUMPTION, 0x04, ObdSignal::EngineLoad}, {OBD_WISH_EGT3, 0, ObdSignal::Egt3},
    {OBD_WISH_PRESSURE, 0, ObdSignal::DpfPressure}, {OBD_WISH_EGT1, 0, ObdSignal::Egt1},
};
constexpr uint8_t WISH_COUNT = sizeof(WISHES) / sizeof(WISHES[0]);

constexpr uint32_t bitOf(uint8_t index) { return static_cast<uint32_t>(1) << index; }
inline bool isPageSignal(ObdSignal signal) { return signal >= ObdSignal::SootCalculated; }

// The PIDs with multi-frame replies. Flow control is sent only for them and for
// the values in EXTRA_PIDS.
inline bool isLongPid(uint16_t pid) { return pid == 0x78 || pid == 0x7A || pid == 0x7C; }

// The requests of the DPF and EGT pages; the rest are the ordinary requests, as in V11.
inline bool isPageRequest(uint8_t service, uint16_t id) { return service == READ_DID || isLongPid(id); }
inline uint16_t word16(const uint8_t *d) { return static_cast<uint16_t>((d[0] << 8) | d[1]); }

// The signals the open page requests often. The DPF page requests them all.
bool isAskedByPage(ObdFocus focus, ObdSignal signal);

// The LVGL task reads millis() before loop() receives a newer
// frame; such a frame has age 0. The limit keeps an old value from
// looking as if it came from the future after 25 days of silence.
inline uint32_t ageMs(uint32_t nowMs, uint32_t atMs) {
    return static_cast<uint32_t>(atMs - nowMs) <= CLOCK_SKEW_MS ? 0 : nowMs - atMs;
}

// The index in ObdExtra; OBD_EXTRA_COUNT for any other PID.
uint8_t extraIndex(uint16_t pid);

// The first source in the table with the same request: one reply can feed several signals.
uint8_t findRequest(uint8_t service, uint16_t id);

bool hasCandidate(ObdSignal signal);

// Standard SAE J1979 formulas. The second byte exists only for the long PIDs.
float decode(uint8_t pid, const uint8_t *d);

// false if the length differs or the ECU announces that the sensor does not exist.
bool decode(const Candidate &candidate, const uint8_t *payload, uint8_t length, float &value);

// Outside these limits the identifier probably means something else on this ECU. EGT
// also accepts the open-circuit values (-270, 930 C), so that the fault is visible.
bool plausible(ObdSignal signal, float value);

const char *unit(ObdSignal signal);

} // namespace obd
