#pragma once

#include <stdint.h>

/*
 * V13.6: is this start a good one? A version that does not start must not leave the screen
 * black, or with old numbers, until the power is cut.
 *
 * Good: the pages are built, something was drawn, and both the LVGL task and loop() have gone
 * on for 30 s. A version that has just been installed must also have the CAN running; only then
 * it is kept, otherwise the board goes back to the one before. If 60 s are not enough, or setup()
 * fails, the board restarts, at most 3 times in a row.
 *
 * This is only for the start. Later, the task watchdog of the ESP32 looks at the same two tasks.
 *
 * No Arduino dependency: tests/test_start_guard.cpp. The board side is in src/ui/guard.h.
 */
enum class StartFailure : uint8_t { None, Board, Lvgl, Setup, NoPicture, ScreenStopped, EcuStopped, NoCan, Count };
const char *startFailureName(StartFailure failure); // Romanian, for the log

// Kept over a restart, not over a power cut. After power on it holds anything.
struct StartMemory {
    uint32_t mark;
    uint8_t restarts, failure, check;
};

struct StartHealth {
    bool started = false;     // setup() has reached its end
    bool drawn = false;       // at least one picture
    bool canRunning = false;
    bool newVersion = false;  // installed, not yet kept
    uint32_t screenBeats = 0; // they grow while the LVGL task and loop() go on
    uint32_t ecuBeats = 0;
};

enum class StartVerdict : uint8_t { Waiting, Good, Failed };

class StartGuard {
public:
    static constexpr uint8_t MAX_RESTARTS = 3;
    static constexpr uint32_t GOOD_AFTER_MS = 30000, DEADLINE_MS = 60000;

    explicit StartGuard(StartMemory &memory) : memory_(memory) {}
    void begin();
    // About once a second, with the time since the start. Good and Failed are said once.
    StartVerdict update(uint32_t nowMs, const StartHealth &health);
    StartFailure failure() const { return failure_; }
    // Counts this failure. false: it has already restarted 3 times, so it stays as it is.
    bool mayRestart(StartFailure failure);
    uint8_t restarts() const { return memory_.restarts; } // in a row, before this start
    StartFailure lastFailure() const { return static_cast<StartFailure>(memory_.failure); }

private:
    void store(uint8_t restarts, StartFailure failure);
    StartFailure missing(const StartHealth &health, bool screen, bool ecu) const;

    StartMemory &memory_;
    StartFailure failure_ = StartFailure::None;
    bool done_ = false;
    uint32_t goodSinceMs_ = 0;
    uint32_t screenBeats_ = 0, ecuBeats_ = 0;
};
