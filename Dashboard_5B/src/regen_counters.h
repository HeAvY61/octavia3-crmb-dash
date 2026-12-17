#pragma once

#include <stdint.h>

/*
 * V13.5: when to write the km counter (22 1156) and the calculated soot in the events of the
 * log. On 2026-12-16 both went back at a moment that the end of the regeneration does not
 * explain, so the rule of the ECU has to be found from several drives. Until then the board
 * shows them as they are and decides nothing from them. V13.6: while it regenerates the soot
 * goes down all the time; only the note of the end is written.
 *
 * No Arduino dependency: tests/test_regen_counters.cpp.
 */
enum class CountersEvent : uint8_t { EngineStart, RegenEnd, KmBack, SootDown };

struct CountersInput {
    uint32_t nowMs = 0;
    bool running = false;    // the engine
    bool regenerating = false;
    bool regenEnded = false; // only in the update in which it ended
    bool hasKm = false, hasSoot = false;
    float km = 0, sootG = 0;
    uint32_t kmAtMs = 0, sootAtMs = 0; // when they were read
};

// "before": the last km reading; the highest soot since the note before this one.
struct CountersNote {
    CountersEvent event = CountersEvent::EngineStart;
    bool hasKm = false, hasSoot = false;             // now
    bool hasKmBefore = false, hasSootBefore = false;
    float km = 0, sootG = 0, kmBefore = 0, sootBefore = 0;
};

class RegenCounters {
public:
    static constexpr uint32_t START_WAIT_MS = 60000; // the ECU is asked for everything in this time
    static constexpr float KM_BACK = 0.5f;
    static constexpr float SOOT_DOWN_G = 1.0f;

    // Runs in loop(). true: "note" should be written.
    bool update(const CountersInput &in, CountersNote &note);

private:
    bool running_ = false, starting_ = false;
    uint32_t startMs_ = 0;
    bool hasKm_ = false, hasSoot_ = false;
    float km_ = 0, sootG_ = 0;
};
