#include "regen_history.h"

#include <math.h>

namespace {
constexpr double COUNTER_BACK_M = 500; // less than this is not a reset
bool wentBack(uint32_t before, double now) { return before != RegenRecord::UNKNOWN && now + COUNTER_BACK_M < before; }
} // namespace

const char *regenResultName(RegenResult result) {
    switch (result) {
        case RegenResult::Running: return "running";
        case RegenResult::Ended: return "ended by ECU";
        case RegenResult::Interrupted: return "interrupted";
        case RegenResult::Complete: return "complete";
        default: return "end not seen";
    }
}

bool RegenHistory::valid(const RegenData &data) {
    if (data.version != RegenData::VERSION || data.count > REGEN_RECORDS) return false;
    for (const RegenRecord &record : data.records)
        if (static_cast<uint8_t>(record.result) >= static_cast<uint8_t>(RegenResult::Count)) return false;
    return true;
}

bool RegenHistory::restore(const RegenData &data) {
    data_ = data;
    if (data_.count == 0 || data_.records[0].result != RegenResult::Running) return false;
    data_.records[0].result = data_.records[0].stopped ? RegenResult::Interrupted : RegenResult::Unseen;
    return true;
}

// The values of the regeneration in progress, at a moment when it really is in progress.
void RegenHistory::note(const RegenInput &in) {
    RegenRecord &record = data_.records[0];
    record.durationS = (in.nowMs - startMs_ + 500) / 1000;
    record.distanceM = static_cast<uint32_t>(in.travelledM - startM_ + 0.5);
    if (in.clockSec != 0) record.endSec = in.clockSec;
    if (in.hasSoot) {
        record.sootEnd = static_cast<int16_t>(lroundf(in.soot * 10.0f));
        if (record.sootStart == RegenRecord::NO_VALUE) record.sootStart = record.sootEnd;
    }
    if (in.hasCounter) record.counterM = static_cast<uint32_t>(in.counterM);
    if (in.hasHottest && in.hottestC > record.hottestC) record.hottestC = static_cast<int16_t>(lroundf(in.hottestC));
}

void RegenHistory::close(RegenResult result) {
    data_.records[0].result = reset_ ? RegenResult::Complete : result;
    open_ = false;
    mayComplete_ = data_.records[0].result == RegenResult::Ended;
}

bool RegenHistory::update(const RegenInput &in) {
    const bool burning = in.running && in.signal == DpfRegenSignal::On;
    bool save = false;

    if (!open_) {
        if (in.travelledM - endM_ > RESET_WITHIN_M) mayComplete_ = false;
        if (mayComplete_ && in.running && in.hasCounter && wentBack(data_.records[0].counterM, in.counterM)) {
            data_.records[0].result = RegenResult::Complete;
            mayComplete_ = false;
            save = true;
        }
        if (!burning) {
            starting_ = false;
            return save;
        }
        if (!starting_) {
            starting_ = true;
            startMs_ = in.nowMs;
            startM_ = in.travelledM;
            startClock_ = in.clockSec;
        }
        if (static_cast<uint32_t>(in.nowMs - startMs_) < START_MS) return save;
        for (uint8_t i = REGEN_RECORDS - 1; i > 0; --i) data_.records[i] = data_.records[i - 1];
        data_.records[0] = RegenRecord();
        data_.records[0].startSec = startClock_;
        if (data_.count < REGEN_RECORDS) ++data_.count;
        open_ = true;
        starting_ = offRunning_ = stopped_ = reset_ = false;
        savedMs_ = lastOnMs_ = in.nowMs;
        save = true;
    }

    if (in.running && in.hasCounter && wentBack(data_.records[0].counterM, in.counterM)) reset_ = true;
    if (burning) {
        note(in);
        lastOnMs_ = in.nowMs;
        offRunning_ = stopped_ = false;
        data_.records[0].stopped = 0;
        if (static_cast<uint32_t>(in.nowMs - savedMs_) >= SAVE_MS) {
            savedMs_ = in.nowMs;
            save = true;
        }
        return save;
    }
    const bool off = in.running && in.signal == DpfRegenSignal::Off;
    if (off && !offRunning_) offMs_ = in.nowMs;
    offRunning_ = off;
    const bool stopped = !in.running && !in.silent;
    if (stopped && !stopped_) stoppedMs_ = in.nowMs;
    stopped_ = stopped;
    if (stopped) data_.records[0].stopped = 1; // stored at once, with the trip: the power may go next
    endM_ = in.travelledM;
    if (offRunning_ && static_cast<uint32_t>(in.nowMs - offMs_) >= END_MS) close(RegenResult::Ended);
    else if (stopped_ && static_cast<uint32_t>(in.nowMs - stoppedMs_) >= STOPPED_MS) close(RegenResult::Interrupted);
    else if (static_cast<uint32_t>(in.nowMs - lastOnMs_) >= SILENT_MS) close(RegenResult::Unseen);
    return save || !open_;
}

bool RegenHistory::clear() {
    const uint32_t kept = open_ ? 1 : 0;
    if (data_.count <= kept) return false;
    const RegenRecord running = data_.records[0];
    data_ = RegenData();
    data_.count = kept;
    if (open_) data_.records[0] = running;
    mayComplete_ = false; // the one that could still become "complete" is gone
    return true;
}

bool RegenHistory::sinceLast(const RegenInput &in, uint32_t &metres, uint32_t &seconds) const {
    metres = seconds = RegenRecord::UNKNOWN;
    if (data_.count == 0 || open_) return false;
    const RegenRecord &last = data_.records[0];
    if (in.hasCounter) {
        if (last.result == RegenResult::Complete) metres = static_cast<uint32_t>(in.counterM); // it counts from there
        else if (last.counterM != RegenRecord::UNKNOWN && in.counterM >= last.counterM)
            metres = static_cast<uint32_t>(in.counterM) - last.counterM;
    }
    if (in.clockSec != 0 && last.endSec != 0 && in.clockSec >= last.endSec) seconds = in.clockSec - last.endSec;
    return metres != RegenRecord::UNKNOWN || seconds != RegenRecord::UNKNOWN;
}

bool RegenHistory::sootAtStart(const RegenData &data, float &lowest, float &highest) {
    bool known = false;
    for (uint32_t i = 0; i < data.count && i < REGEN_RECORDS; ++i) {
        if (data.records[i].sootStart == RegenRecord::NO_VALUE) continue;
        const float soot = data.records[i].sootStart / 10.0f;
        if (!known || soot < lowest) lowest = soot;
        if (!known || soot > highest) highest = soot;
        known = true;
    }
    return known;
}
