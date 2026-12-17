#pragma once

#include <atomic>
#include <stdint.h>

#include "obd_client.h"

/*
 * "Ascultare": the board only listens to the bus, for recording what another
 * tester (VCDS) and the car exchange.
 *
 * request() may come from any task (the LVGL buttons); everything else runs in
 * loop(). Entering: our diagnostic session is closed first, with the usual
 * 10 01, unless another tester is active or the ECU is silent. Then the polling
 * stops and the controller is reinstalled in LISTEN_ONLY. Leaving: the
 * controller returns to NORMAL and ObdClient starts again, with its own rule of
 * 5 s of silence after another tester.
 *
 * The mode is not stored: after a restart the board is in normal mode.
 * No Arduino dependency: tests/test_listen_mode.cpp.
 */
enum class ListenState : uint8_t {
    Normal,
    Closing,   // ObdClient still runs, only to close the session
    Entering,  // nothing is sent any more; waiting for LISTEN_ONLY
    Listening,
    Leaving    // waiting for NORMAL
};

class ListenMode {
public:
    using SetListen = void (*)(bool listen); // asks the CAN driver for a mode
    using ModeReady = bool (*)();            // the driver runs in the mode asked last

    // The ECU ends a session by itself after 5 s; this is only for a polite end.
    static constexpr uint32_t CLOSE_TIMEOUT_MS = 1500;

    void begin(ObdClient &client, SetListen setListen, ModeReady modeReady) {
        client_ = &client;
        setListen_ = setListen;
        modeReady_ = modeReady;
    }
    void request(bool listen) { wanted_ = listen; }
    bool requested() const { return wanted_; }

    // From loop(), after the received frames were handled. sessionWanted: the
    // user's setting, restored on return. true: ObdClient::poll() may run.
    bool poll(uint32_t nowMs, bool sessionWanted);

    ListenState state() const { return state_; }
    // From the press on the button until normal mode is back.
    bool active() const { return wanted_ || state_ != ListenState::Normal; }

private:
    ObdClient *client_ = nullptr;
    SetListen setListen_ = nullptr;
    ModeReady modeReady_ = nullptr;
    std::atomic<bool> wanted_{false};
    std::atomic<ListenState> state_{ListenState::Normal};
    uint32_t sinceMs_ = 0;
};
