#include "regen_counters.h"

#include <math.h>

bool RegenCounters::update(const CountersInput &in, CountersNote &note) {
    const bool hasKm = in.hasKm && isfinite(in.km), hasSoot = in.hasSoot && isfinite(in.sootG);
    if (in.running && !running_) {
        starting_ = true;
        startMs_ = in.nowMs;
    }
    running_ = in.running;
    if (!running_) starting_ = false;

    bool write = true;
    const bool waited = in.nowMs - startMs_ >= START_WAIT_MS;
    const auto sinceStart = [this](uint32_t atMs) { return static_cast<int32_t>(atMs - startMs_) >= 0; };
    const bool kmNow = hasKm && sinceStart(in.kmAtMs), sootNow = hasSoot && sinceStart(in.sootAtMs);
    if (in.regenEnded) note.event = CountersEvent::RegenEnd;
    else if (hasKm && hasKm_ && in.km < km_ - KM_BACK) note.event = CountersEvent::KmBack;
    else if (!in.regenerating && hasSoot && hasSoot_ && in.sootG <= sootG_ - SOOT_DOWN_G) note.event = CountersEvent::SootDown;
    else if (starting_ && ((kmNow && sootNow) || (waited && (kmNow || sootNow)))) note.event = CountersEvent::EngineStart;
    else write = false;

    if (write) {
        const bool start = note.event == CountersEvent::EngineStart;
        if (start) starting_ = false;
        note.hasKm = start ? kmNow : hasKm;
        note.hasSoot = start ? sootNow : hasSoot;
        note.km = in.km;
        note.sootG = in.sootG;
        note.hasKmBefore = hasKm_;
        note.hasSootBefore = hasSoot_;
        note.kmBefore = km_;
        note.sootBefore = sootG_;
    }
    if (hasKm) {
        km_ = in.km;
        hasKm_ = true;
    }
    if (hasSoot && (write || !hasSoot_ || in.sootG > sootG_)) {
        sootG_ = in.sootG;
        hasSoot_ = true;
    }
    return write;
}
