#pragma once

#include <stdint.h>
#include "obd_client.h"

/*
 * Analysis of the DPF and EGT parameters against the tables in
 * a guide for VCDS users (docs/en/PARAMETERS.md).
 *
 * Does not depend on Arduino or LVGL; it is tested on a PC
 * (tests/test_dpf_analysis.cpp). The row colours and the verdict use
 * the same limits, from dpf_analysis.cpp. The analysis only interprets
 * the values read and never recommends starting a forced regeneration.
 */
enum class DpfRow : uint8_t {
    SootCalculated, SootMeasured, AshMass, Pressure, Offset, Distance, Lock,
    Egt1, Egt3, Egt4,
    Count
};
constexpr uint8_t DPF_ROW_COUNT = static_cast<uint8_t>(DpfRow::Count);

// State of a row relative to its limits.
enum class DpfLimit : uint8_t {
    Missing, // no value
    Neutral, // value without a verdict: distance, or pressure with the engine speed unknown
    Normal,
    Amber,
    Suspect, // implausible EGT: open or shorted circuit; also yellow
    Orange,
    Red
};

// In order of severity: the highest level wins.
enum class DpfLevel : uint8_t {
    Ok,          // green
    Unknown,     // grey
    Attention,   // yellow
    RegenNeeded, // orange
    RegenActive, // blue; from the temperatures; since V12.9, 01 8B alone is enough
    Critical     // red
};

// The regeneration bit of 01 8B (src/obd_extra.h). Unknown: no answer or not offered.
enum class DpfRegenSignal : uint8_t { Unknown, Off, On };

struct DpfInput {
    ObdReading rows[DPF_ROW_COUNT];
    ObdReading rpm;
    // The rpm at which the pressure was read. Without a value, "rpm" is used: on the page
    // the pressure is read often, but for the log only every ~20 s.
    ObdReading pressureRpm;
    DpfRegenSignal ecuRegen = DpfRegenSignal::Unknown;
    // V13.9: false for an engine whose limits are not known (src/vehicle.h). Then no row gets a
    // colour and there is no verdict; only the regeneration announced by the ECU is still said.
    bool limitsKnown = true;
    ObdReading &at(DpfRow row) { return rows[static_cast<uint8_t>(row)]; }
    const ObdReading &at(DpfRow row) const { return rows[static_cast<uint8_t>(row)]; }
};

// The texts are constant: they can be given directly to the labels, without copying.
struct DpfAnalysis {
    DpfLevel level = DpfLevel::Unknown;
    const char *headline = "";
    const char *lines[2] = {"", ""};
    uint8_t available = 0;    // parameters that have a value
    uint8_t total = 0;        // parameters that have an identifier
    bool unconfirmed = false; // at least one value used is not a standard one
    DpfLimit rows[DPF_ROW_COUNT] = {};
    DpfLimit row(DpfRow r) const { return rows[static_cast<uint8_t>(r)]; }
};

// The value rounded as it is displayed (0.1 for g and hPa; 1 for the rest).
// The limits apply after rounding: "24.0 g" always has the colour of 24.0.
float dpfDisplayValue(DpfRow row, float value);

DpfAnalysis analyzeDpf(const DpfInput &input);
// For old values: which rows have a number, without limits, colours or a verdict.
DpfAnalysis withoutVerdict(const DpfInput &input);

// The displayed verdict changes only if the new state persists: 2 s, red 1 s.
// When two new states alternate, the one closest to the old state is shown, so
// an alarm alternating between yellow and red does not stay hidden. A state the
// value merely passed through, not seen for more than 1 s, is no longer shown.
class DpfVerdictFilter {
public:
    static constexpr uint32_t HOLD_MS = 2000;
    static constexpr uint32_t HOLD_CRITICAL_MS = 1000;

    // The next analysis is taken over immediately: other data, or the page has just been opened.
    void reset() { valid_ = false; }
    const DpfAnalysis &update(const DpfAnalysis &now, uint32_t nowMs);

private:
    DpfAnalysis shown_;
    DpfAnalysis candidate_;
    bool valid_ = false;
    bool pending_ = false;
    bool criticalPending_ = false;
    bool away_ = false; // the state read now differs from candidate_
    uint32_t pendingSinceMs_ = 0;
    uint32_t awaySinceMs_ = 0;
    uint32_t criticalSinceMs_ = 0;
};
