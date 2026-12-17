#include "start_guard.h"

namespace {
constexpr uint32_t MARK = 0x0D5B1360;
uint8_t checkOf(const StartMemory &memory) { return static_cast<uint8_t>(0x5A ^ memory.restarts ^ (memory.failure << 3)); }
}

const char *startFailureName(StartFailure failure) {
    switch (failure) {
        case StartFailure::Board: return "placa sau ecranul nu a pornit";
        case StartFailure::Lvgl: return "interfata nu a pornit";
        case StartFailure::Setup: return "pornirea nu s-a terminat";
        case StartFailure::NoPicture: return "nu s-a desenat nimic";
        case StartFailure::ScreenStopped: return "ecranul s-a blocat";
        case StartFailure::EcuStopped: return "citirea ECU-ului s-a blocat";
        case StartFailure::NoCan: return "CAN-ul nu a pornit";
        default: return "";
    }
}

void StartGuard::store(uint8_t restarts, StartFailure failure) {
    memory_.mark = MARK;
    memory_.restarts = restarts;
    memory_.failure = static_cast<uint8_t>(failure);
    memory_.check = checkOf(memory_);
}

void StartGuard::begin() {
    const bool known = memory_.mark == MARK && memory_.check == checkOf(memory_) && memory_.restarts <= MAX_RESTARTS &&
                       memory_.failure < static_cast<uint8_t>(StartFailure::Count);
    if (!known) store(0, StartFailure::None);
}

StartFailure StartGuard::missing(const StartHealth &health, bool screen, bool ecu) const {
    if (!health.started) return StartFailure::Setup;
    if (!screen) return StartFailure::ScreenStopped;
    if (!ecu) return StartFailure::EcuStopped;
    if (!health.drawn) return StartFailure::NoPicture;
    if (health.newVersion && !health.canRunning) return StartFailure::NoCan;
    return StartFailure::None;
}

StartVerdict StartGuard::update(uint32_t nowMs, const StartHealth &health) {
    if (done_) return StartVerdict::Waiting;
    const StartFailure now = missing(health, health.screenBeats != screenBeats_, health.ecuBeats != ecuBeats_);
    screenBeats_ = health.screenBeats;
    ecuBeats_ = health.ecuBeats;
    if (now != StartFailure::None) {
        failure_ = now;
        goodSinceMs_ = nowMs;
        if (nowMs < DEADLINE_MS) return StartVerdict::Waiting;
        done_ = true;
        return StartVerdict::Failed;
    }
    if (nowMs - goodSinceMs_ < GOOD_AFTER_MS) return StartVerdict::Waiting;
    done_ = true;
    failure_ = StartFailure::None;
    store(0, StartFailure::None);
    return StartVerdict::Good;
}

bool StartGuard::mayRestart(StartFailure failure) {
    if (memory_.restarts >= MAX_RESTARTS) return false;
    store(static_cast<uint8_t>(memory_.restarts + 1), failure);
    return true;
}
