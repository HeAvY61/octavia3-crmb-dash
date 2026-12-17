#include "dpf_analysis.h"

#include <math.h>

namespace {

// The limits from the VCDS guide. The yellow thresholds are the end of the normal
// zone or the start of the critical interval; the red ones are the fault limit.
constexpr float SOOT_AMBER_G = 23.0f;       // active regeneration threshold 23-24 g
constexpr float SOOT_ORANGE_G = 24.0f;
constexpr float SOOT_RED_G = 30.0f;         // regeneration while driving is blocked
constexpr float SOOT_FIRE_G = 40.0f;        // fire risk during regeneration
constexpr float MEASURED_AMBER_G = 24.0f;
constexpr float MEASURED_RED_G = 30.0f;
// V12.8: the difference from the calculated soot is not judged. On this engine the
// measured value is normally about twice the calculated one.
constexpr float ASH_AMBER_G = 65.0f;
constexpr float ASH_RED_G = 80.0f;
constexpr float IDLE_MAX_RPM = 1000.0f;     // the idle limits apply up to here
constexpr float IDLE_AMBER_MAX_RPM = 850.0f; // above it a good filter can have over 12 hPa
constexpr float PRESSURE_IDLE_MIN_HPA = 3.0f;
constexpr float PRESSURE_IDLE_AMBER_HPA = 12.0f;
constexpr float PRESSURE_IDLE_RED_HPA = 25.0f;
constexpr float PRESSURE_LOAD_AMBER_HPA = 150.0f;
constexpr float PRESSURE_LOAD_RED_HPA = 250.0f;
constexpr float OFFSET_AMBER_HPA = 3.0f;
constexpr float OFFSET_RED_HPA = 10.0f;
// A short distance is normal right after a regeneration.
// It is suspicious only if the filter is already loaded.
constexpr float DISTANCE_SHORT_KM = 120.0f;
constexpr float DISTANCE_SOOT_G = 20.0f;
// Open or shorted circuit: the guide gives the fixed value 930, below the sensor
// minimum or above what the exhaust can have. Between 931 and 1100 C it stays a
// temperature alarm: real overheating must not be taken for a sensor fault.
constexpr float EGT_FAULT_LOW_C = -40.0f;
constexpr float EGT_FAULT_FIXED_C = 930.0f;
constexpr float EGT_FAULT_HIGH_C = 1100.0f;
constexpr float EGT1_AMBER_C = 800.0f, EGT1_RED_C = 850.0f;
constexpr float EGT3_AMBER_C = 650.0f, EGT3_RED_C = 750.0f;
constexpr float EGT4_AMBER_C = 750.0f, EGT4_RED_C = 800.0f;
constexpr float REGEN_EGT3_C = 550.0f, REGEN_EGT4_C = 500.0f;
// V12.9: from this temperature up (sensor 3 or 4) the idle pressure limits are not applied.
// Without a regeneration the two sensors stay under 300 C.
constexpr float HOT_FILTER_C = 400.0f;
constexpr uint8_t MIN_PARAMETERS = 3;

bool hasValue(const ObdReading &reading) {
    return reading.state == ObdState::Value && isfinite(reading.value);
}

const ObdReading &pressureRpm(const DpfInput &input) {
    return hasValue(input.pressureRpm) ? input.pressureRpm : input.rpm;
}

DpfLimit above(float value, float amber, float red) {
    return value > red ? DpfLimit::Red : value > amber ? DpfLimit::Amber : DpfLimit::Normal;
}

DpfLimit egtLimit(float value, float amber, float red) {
    if (value <= EGT_FAULT_LOW_C || value == EGT_FAULT_FIXED_C || value > EGT_FAULT_HIGH_C) return DpfLimit::Suspect;
    return above(value, amber, red);
}

bool hotSensor(const ObdReading &reading, float limit) {
    const float value = dpfDisplayValue(DpfRow::Egt4, reading.value);
    return hasValue(reading) && egtLimit(value, EGT4_AMBER_C, EGT4_RED_C) != DpfLimit::Suspect && value >= limit;
}

// The bit stays on for a while after the engine stops, but nothing burns any more.
bool toldByEcu(const DpfInput &input) {
    return input.ecuRegen == DpfRegenSignal::On && !(hasValue(input.rpm) && input.rpm.value < 1.0f);
}

// The only place where a value is compared with the limits of its row.
DpfLimit rowLimit(const DpfInput &input, DpfRow row) {
    if (!hasValue(input.at(row))) return DpfLimit::Missing;
    const float value = dpfDisplayValue(row, input.at(row).value);
    switch (row) {
        case DpfRow::SootCalculated:
            return value >= SOOT_RED_G ? DpfLimit::Red : value >= SOOT_ORANGE_G ? DpfLimit::Orange :
                   value >= SOOT_AMBER_G ? DpfLimit::Amber : DpfLimit::Normal;
        case DpfRow::SootMeasured: return above(value, MEASURED_AMBER_G, MEASURED_RED_G);
        case DpfRow::AshMass: return above(value, ASH_AMBER_G, ASH_RED_G);
        case DpfRow::Pressure: {
            // Without the engine speed, or with the engine off, it is not known which limit applies.
            const ObdReading &rpm = pressureRpm(input);
            if (!hasValue(rpm) || rpm.value < 1.0f) return DpfLimit::Neutral;
            if (rpm.value > IDLE_MAX_RPM) return above(value, PRESSURE_LOAD_AMBER_HPA, PRESSURE_LOAD_RED_HPA);
            // Regenerating: ~980 rpm and gas at 570 C give 27-30 hPa through a good filter.
            if (toldByEcu(input) || hotSensor(input.at(DpfRow::Egt3), HOT_FILTER_C) ||
                hotSensor(input.at(DpfRow::Egt4), HOT_FILTER_C)) return DpfLimit::Neutral;
            if (value < PRESSURE_IDLE_MIN_HPA) return DpfLimit::Neutral; // below normal, but the guide does not call it a fault
            return above(value, rpm.value > IDLE_AMBER_MAX_RPM ? PRESSURE_IDLE_RED_HPA : PRESSURE_IDLE_AMBER_HPA,
                         PRESSURE_IDLE_RED_HPA);
        }
        case DpfRow::Offset: return above(fabsf(value), OFFSET_AMBER_HPA, OFFSET_RED_HPA);
        case DpfRow::Distance: return DpfLimit::Neutral;
        case DpfRow::Lock: return value != 0.0f ? DpfLimit::Amber : DpfLimit::Normal;
        case DpfRow::Egt1: return egtLimit(value, EGT1_AMBER_C, EGT1_RED_C);
        case DpfRow::Egt3: return egtLimit(value, EGT3_AMBER_C, EGT3_RED_C);
        case DpfRow::Egt4: return egtLimit(value, EGT4_AMBER_C, EGT4_RED_C);
        default: return DpfLimit::Neutral;
    }
}

const char *levelHeadline(DpfLevel level) {
    switch (level) {
        case DpfLevel::Ok: return "DPF is fine";
        case DpfLevel::Attention: return "Attention";
        case DpfLevel::RegenNeeded: return "Regeneration needed";
        case DpfLevel::RegenActive: return "Regeneration probably running";
        case DpfLevel::Critical: return "Critical";
        default: return "Not enough data";
    }
}

// Keeps the most severe level and its first two reasons.
struct Verdict {
    DpfLevel level = DpfLevel::Ok;
    const char *lines[2] = {"", ""};
    bool full = false;

    // "advice" takes the second line until another reason of
    // the same level appears. "keepAdvice" keeps it even then.
    void fire(bool condition, DpfLevel reasonLevel, const char *reason,
              const char *advice = "", bool keepAdvice = false) {
        if (!condition || reasonLevel < level) return;
        if (reasonLevel > level) {
            level = reasonLevel;
            lines[0] = reason;
            lines[1] = advice;
            full = keepAdvice;
        } else if (!full) {
            lines[1] = reason;
            full = true;
        }
    }
};

} // namespace

float dpfDisplayValue(DpfRow row, float value) {
    const bool tenths = row == DpfRow::SootCalculated || row == DpfRow::SootMeasured ||
                        row == DpfRow::AshMass || row == DpfRow::Pressure || row == DpfRow::Offset;
    const float rounded = tenths ? roundf(value * 10.0f) / 10.0f : roundf(value);
    return rounded == 0.0f ? 0.0f : rounded; // no "-0.0"
}

namespace {

DpfAnalysis withoutLimits(const DpfInput &input) {
    DpfAnalysis result;
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) {
        const ObdReading &reading = input.rows[i];
        if (reading.state != ObdState::NoIdentifier) ++result.total;
        result.rows[i] = hasValue(reading) ? DpfLimit::Neutral : DpfLimit::Missing;
        if (!hasValue(reading)) continue;
        ++result.available;
        if (!reading.standard) result.unconfirmed = true;
    }
    if (toldByEcu(input)) {
        result.level = DpfLevel::RegenActive;
        result.headline = "Regeneration running";
        result.lines[0] = "Do not stop the engine if possible";
        result.lines[1] = "Announced by the ECU (01 8B)";
    } else {
        result.headline = "No limits for this engine";
        result.lines[0] = "The values are shown without colours and without a verdict";
        result.lines[1] = "Normal and Maximum are those of the 2.0 TDI CRMB";
    }
    return result;
}

} // namespace

DpfAnalysis analyzeDpf(const DpfInput &input) {
    // Before the first value there are no limits to speak of: the waiting text is the same on every engine.
    bool anyValue = false;
    for (const ObdReading &reading : input.rows) anyValue = anyValue || hasValue(reading);
    if (!input.limitsKnown && anyValue) return withoutLimits(input);
    DpfAnalysis result;
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) {
        const ObdReading &reading = input.rows[i];
        if (reading.state != ObdState::NoIdentifier) ++result.total;
        result.rows[i] = rowLimit(input, static_cast<DpfRow>(i));
        if (result.rows[i] == DpfLimit::Missing) continue;
        ++result.available;
        if (!reading.standard) result.unconfirmed = true;
    }
    const auto number = [&](DpfRow row) { return dpfDisplayValue(row, input.at(row).value); };
    const auto is = [&](DpfRow row, DpfLimit limit) { return result.row(row) == limit; };
    const bool sootKnown = !is(DpfRow::SootCalculated, DpfLimit::Missing);
    const float soot = sootKnown ? number(DpfRow::SootCalculated) : 0.0f;
    const bool idle = pressureRpm(input).value <= IDLE_MAX_RPM;
    const bool locked = is(DpfRow::Lock, DpfLimit::Amber);
    const bool measuredHigh = !is(DpfRow::SootMeasured, DpfLimit::Missing) &&
                              number(DpfRow::SootMeasured) > MEASURED_AMBER_G;

    // The order within each level is the order in which the reasons are shown.
    Verdict verdict;
    const DpfLevel red = DpfLevel::Critical;
    verdict.fire(soot > SOOT_FIRE_G, red, "Soot over 40 g: risk of fire, do not force a regeneration",
                 "The filter must be removed and cleaned or replaced", true);
    verdict.fire(is(DpfRow::Egt4, DpfLimit::Red), red, "Sensor 4 over 800 C: the filter may melt",
                 "Reduce the engine load; check in a workshop");
    verdict.fire(is(DpfRow::Egt3, DpfLimit::Red), red, "Sensor 3 over 750 C: the DPF is too hot",
                 "Reduce the engine load; check in a workshop");
    verdict.fire(is(DpfRow::Egt1, DpfLimit::Red), red, "Sensor 1 over 850 C: the turbine is at risk",
                 "Reduce the engine load; check in a workshop");
    verdict.fire(soot >= SOOT_RED_G && soot <= SOOT_FIRE_G, red,
                 "Soot from 30 g up: no regeneration while driving, go to a workshop");
    verdict.fire(locked && soot >= SOOT_ORANGE_G, red,
                 "Regeneration locked, with soot from 24 g up: check in a workshop");
    verdict.fire(is(DpfRow::Pressure, DpfLimit::Red), red, idle ?
                 "Pressure over 25 hPa at idle: DPF clogged or pipes/sensor blocked" :
                 "Pressure over 250 hPa under load: DPF clogged or pipes/sensor blocked");
    verdict.fire(is(DpfRow::SootMeasured, DpfLimit::Red), red,
                 "Measured soot over 30 g: bad combustion or faulty pressure sensor");
    verdict.fire(is(DpfRow::AshMass, DpfLimit::Red), red,
                 "Ash over 80 g: the filter is clogged for good, check in a workshop");
    verdict.fire(is(DpfRow::Offset, DpfLimit::Red), red,
                 "Offset over +/-10 hPa: pressure sensor G450 out of range or faulty");

    const bool deduced = hotSensor(input.at(DpfRow::Egt3), REGEN_EGT3_C) && hotSensor(input.at(DpfRow::Egt4), REGEN_EGT4_C);
    const bool told = toldByEcu(input);
    verdict.fire(deduced || told, DpfLevel::RegenActive, "Do not stop the engine if possible",
                 !deduced ? "Announced by the ECU (01 8B)" :
                 told ? "Confirmed by the ECU (01 8B) and by temperatures 3 and 4" :
                 input.ecuRegen == DpfRegenSignal::Off ? "Deduced from temperatures 3 and 4; the ECU (01 8B) does not confirm" :
                 "Deduced from temperatures 3 and 4; a high load can raise them too");

    verdict.fire(is(DpfRow::SootCalculated, DpfLimit::Orange), DpfLevel::RegenNeeded,
                 "The calculated soot has reached the limit of 24 g", "Drive steadily out of town, without stops");

    const DpfLevel amber = DpfLevel::Attention;
    verdict.fire(locked, amber, "The ECU locks the regeneration: read the code with VCDS");
    verdict.fire(is(DpfRow::SootCalculated, DpfLimit::Amber), amber,
                 "Calculated soot 23-24 g: a regeneration follows");
    verdict.fire(sootKnown && soot >= DISTANCE_SOOT_G && !is(DpfRow::Distance, DpfLimit::Missing) &&
                 number(DpfRow::Distance) < DISTANCE_SHORT_KM, amber,
                 "Under 120 km and already over 20 g: it loads fast, interrupted regenerations?");
    verdict.fire(measuredHigh, amber, sootKnown ?
                 "Measured soot over 24 g, although the calculated one is under 24 g" :
                 "Measured soot over 24 g");
    verdict.fire(is(DpfRow::Pressure, DpfLimit::Amber), amber, idle ?
                 "Differential pressure over 12 hPa at idle" :
                 "Differential pressure over 150 hPa under load");
    verdict.fire(is(DpfRow::AshMass, DpfLimit::Amber), amber, "Ash over 65 g: close to the limit of 80 g");
    verdict.fire(is(DpfRow::Offset, DpfLimit::Amber), amber, "Pressure offset outside -3...+3 hPa");
    verdict.fire(is(DpfRow::Egt1, DpfLimit::Suspect), amber, "Sensor 1: impossible value, open or short circuit");
    verdict.fire(is(DpfRow::Egt3, DpfLimit::Suspect), amber, "Sensor 3: impossible value, open or short circuit");
    verdict.fire(is(DpfRow::Egt4, DpfLimit::Suspect), amber, "Sensor 4: impossible value, open or short circuit");
    verdict.fire(is(DpfRow::Egt1, DpfLimit::Amber), amber, "Sensor 1 over 800 C");
    verdict.fire(is(DpfRow::Egt3, DpfLimit::Amber), amber, "Sensor 3 over 650 C");
    verdict.fire(is(DpfRow::Egt4, DpfLimit::Amber), amber, "Sensor 4 over 750 C");

    // Missing data can replace only the green verdict, not a problem already found.
    if (verdict.level == DpfLevel::Ok) {
        if (!sootKnown || result.available < MIN_PARAMETERS) {
            verdict.level = DpfLevel::Unknown;
            verdict.lines[0] = !sootKnown ? "The calculated soot is missing" : "Fewer than 3 parameters available";
            verdict.lines[1] = "The reason is written on each row";
        } else {
            verdict.lines[0] = "The available values are within the limits of the guide";
        }
    }
    result.level = verdict.level;
    result.headline = verdict.level == DpfLevel::RegenActive && told ? "Regeneration running" :
                      levelHeadline(verdict.level);
    result.lines[0] = verdict.lines[0];
    result.lines[1] = verdict.lines[1];
    return result;
}

DpfAnalysis withoutVerdict(const DpfInput &input) {
    DpfAnalysis result;
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i)
        result.rows[i] = input.rows[i].state == ObdState::Value ? DpfLimit::Neutral : DpfLimit::Missing;
    result.headline = "Last values";
    result.lines[0] = "The ECU does not answer: no verdict";
    return result;
}

const DpfAnalysis &DpfVerdictFilter::update(const DpfAnalysis &now, uint32_t nowMs) {
    // Without the calculated soot, green is not kept even while waiting for confirmation.
    const bool greenLost = shown_.level == DpfLevel::Ok &&
                           now.row(DpfRow::SootCalculated) == DpfLimit::Missing;
    if (!valid_ || now.level == shown_.level || greenLost) {
        shown_ = now;
        valid_ = true;
        pending_ = criticalPending_ = false;
        return shown_;
    }
    if (now.level == DpfLevel::Critical) {
        if (!criticalPending_) {
            criticalPending_ = true;
            criticalSinceMs_ = nowMs;
        }
        if (nowMs - criticalSinceMs_ >= HOLD_CRITICAL_MS) {
            shown_ = now;
            pending_ = criticalPending_ = false;
            return shown_;
        }
    } else {
        criticalPending_ = false;
    }

    const bool rising = now.level > shown_.level;
    if (!pending_ || rising != (candidate_.level > shown_.level)) {
        pending_ = true;
        pendingSinceMs_ = nowMs;
        candidate_ = now;
        away_ = false;
    } else if (rising ? now.level <= candidate_.level : now.level >= candidate_.level) {
        candidate_ = now; // the state that held for the whole interval
        away_ = false;
    } else if (!away_) {
        away_ = true;
        awaySinceMs_ = nowMs;
    }
    if (away_ && nowMs - awaySinceMs_ >= HOLD_CRITICAL_MS) {
        candidate_ = now;
        pendingSinceMs_ = awaySinceMs_;
        away_ = false;
    }
    if (nowMs - pendingSinceMs_ >= HOLD_MS) {
        shown_ = candidate_;
        pending_ = false;
    }
    return shown_;
}
