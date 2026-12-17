#pragma once

#include <stdint.h>

/*
 * V13.4: where the values on the screen come from. One state for the whole program.
 *
 * The ECU always wins: its first answer ends everything else. Without it the board shows the
 * last real values; invented ones appear only in the tour that the user starts from Settings.
 * Only Live may reach the log, the trips, the regenerations, the offset and the warnings.
 *
 * No Arduino dependency: tests/test_data_mode.cpp.
 */
enum class DataMode : uint8_t {
    Waiting,    // the first seconds after the start or after listening: "--"
    Live,       // the ECU answers
    LastValues, // it does not: what it said last, grey, with its date
    Tour,       // DEMO, one pass through the pages
    Listening   // the board sends nothing
};

struct DataModeInput {
    uint32_t nowMs = 0;
    bool listening = false;
    bool ecuOnline = false;   // ObdClient::isOnline(): an answer in the last 3 s
    bool otherTester = false; // someone else asks the ECU
    bool tourWanted = false;  // started from Settings and not finished yet
};

class DataModeChooser {
public:
    static constexpr uint32_t WAIT_MS = 3000;
    static constexpr uint32_t JUST_LOST_MS = 60000;

    void begin(uint32_t nowMs) { waitingSinceMs_ = nowMs; }
    bool update(const DataModeInput &in); // true: another mode
    DataMode mode() const { return mode_; }
    bool canTour(const DataModeInput &in) const;
    // For a minute after its last answer: "the ECU does not answer", not yet "last values".
    bool ecuJustLost(uint32_t nowMs) const { return lost_ && nowMs - lostAtMs_ < JUST_LOST_MS; }

private:
    DataMode next(const DataModeInput &in) const;
    DataMode mode_ = DataMode::Waiting;
    uint32_t waitingSinceMs_ = 0, lostAtMs_ = 0;
    bool lost_ = false;
};
