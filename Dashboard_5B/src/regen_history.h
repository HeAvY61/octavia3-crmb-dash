#pragma once

#include <stdint.h>

#include "dpf_analysis.h"

/*
 * V12.9: the last DPF regenerations seen by the board: when, how long, how far, the
 * measured soot before and after, the highest temperature and how it ended.
 *
 * Start and end come only from the ECU (01 8B), not from the verdict on the screen, which
 * may show something more serious. "Unknown" is missing information, not an end. The ECU
 * keeps the bit on after the engine stops, so a stopped engine also ends a regeneration.
 *
 * The km counter of the ECU (22 1156) goes back to 0 after a regeneration that the ECU
 * takes as complete; on the drive of 2026-12-15, interrupted by stopping the engine, it did
 * not. If it goes back much later, that was another regeneration, not seen by the board.
 *
 * A regeneration that takes place while the board has no power is not seen.
 * No Arduino dependency: tests/test_regen_history.cpp.
 */

enum class RegenResult : uint8_t {
    Running,
    Ended,       // the ECU ended it, with the engine running
    Interrupted, // the engine was stopped
    Unseen,      // the board lost power or the ECU said nothing more
    Complete,    // the km counter of the ECU went back
    Count
};
const char *regenResultName(RegenResult result); // text for the screen and the log

struct RegenRecord {
    static constexpr uint32_t UNKNOWN = UINT32_MAX;
    static constexpr int16_t NO_VALUE = INT16_MIN;
    uint32_t startSec = 0, endSec = 0; // seconds since 2000; 0 = the clock was not trusted
    uint32_t durationS = 0;
    uint32_t distanceM = 0;
    uint32_t counterM = UNKNOWN;       // the ECU counter at the end
    int16_t sootStart = NO_VALUE, sootEnd = NO_VALUE; // measured, 0.1 g
    int16_t hottestC = NO_VALUE;       // sensor 3 or 4
    RegenResult result = RegenResult::Running;
    uint8_t stopped = 0;               // the engine was seen stopped during it
};
constexpr uint8_t REGEN_RECORDS = 8;

struct RegenData { // stored as bytes
    static constexpr uint32_t VERSION = 0x52470001;
    uint32_t version = VERSION;
    uint32_t count = 0;
    RegenRecord records[REGEN_RECORDS]; // the newest first
};

struct RegenInput {
    uint32_t nowMs = 0;
    uint32_t clockSec = 0;  // seconds since 2000; 0 = the clock is not trusted
    bool silent = false;    // the board asks nothing: listening page, another tester
    bool running = false;   // the ECU answers and reports more than 0 rpm
    DpfRegenSignal signal = DpfRegenSignal::Unknown;
    double travelledM = 0;  // TripMeter::travelledM()
    bool hasSoot = false;
    float soot = 0;         // g
    bool hasCounter = false;
    double counterM = 0;    // 22 1156
    bool hasHottest = false;
    float hottestC = 0;
};

class RegenHistory {
public:
    static constexpr uint32_t START_MS = 10000;   // the bit must stay on for this long
    static constexpr uint32_t END_MS = 10000;     // "off" for this long, engine running
    static constexpr uint32_t STOPPED_MS = 30000; // engine stopped for this long
    static constexpr uint32_t SILENT_MS = 600000; // no answer to 01 8B for this long
    static constexpr uint32_t SAVE_MS = 120000;
    static constexpr uint32_t RESET_WITHIN_M = 5000; // the counter may go back a little after the end

    static bool valid(const RegenData &data);
    // Returns true when a regeneration cut by the loss of power was closed: store again.
    bool restore(const RegenData &data);
    // Runs in loop(). Returns true when data() should be stored.
    bool update(const RegenInput &in);

    // Emptied by the user. The regeneration that is running stays. Returns true when data()
    // should be stored.
    bool clear();

    bool active() const { return open_; }
    uint8_t count() const { return static_cast<uint8_t>(data_.count); }
    const RegenRecord &at(uint8_t index) const { return data_.records[index]; }
    const RegenData &data() const { return data_; }
    // From the end of the newest one. UNKNOWN = that part is not known; false: neither is.
    bool sinceLast(const RegenInput &in, uint32_t &metres, uint32_t &seconds) const;
    // The lowest and the highest measured soot at which those in the list started, in g. false: not known.
    static bool sootAtStart(const RegenData &data, float &lowest, float &highest);

private:
    void note(const RegenInput &in);
    void close(RegenResult result);

    RegenData data_;
    bool open_ = false;
    bool starting_ = false;
    bool reset_ = false;        // the counter went back during this regeneration
    uint32_t startMs_ = 0, lastOnMs_ = 0, savedMs_ = 0;
    uint32_t startClock_ = 0;
    double startM_ = 0;
    bool mayComplete_ = false;  // ended by the ECU, with the board on, at endM_
    double endM_ = 0;
    bool offRunning_ = false;   // "off" with the engine running, since offMs_
    uint32_t offMs_ = 0;
    bool stopped_ = false;
    uint32_t stoppedMs_ = 0;
};
