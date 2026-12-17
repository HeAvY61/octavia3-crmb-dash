#include "listen_mode.h"

bool ListenMode::poll(uint32_t nowMs, bool sessionWanted) {
    const bool wanted = wanted_;
    switch (state_) {
        case ListenState::Normal:
            if (!wanted) return true;
            client_->setExtendedSession(false);
            sinceMs_ = nowMs;
            state_ = ListenState::Closing;
            break;
        case ListenState::Closing: break;
        case ListenState::Entering:
        case ListenState::Listening:
            if (!wanted) {
                setListen_(false);
                state_ = ListenState::Leaving;
            } else if (state_ == ListenState::Entering && modeReady_()) {
                state_ = ListenState::Listening;
            }
            return false;
        case ListenState::Leaving:
            if (wanted) {
                setListen_(true);
                state_ = ListenState::Entering;
                return false;
            }
            if (!modeReady_()) return false;
            client_->resume(nowMs);
            client_->setExtendedSession(sessionWanted);
            state_ = ListenState::Normal;
            return true;
    }
    // Closing
    if (!wanted) {
        client_->setExtendedSession(sessionWanted);
        state_ = ListenState::Normal;
        return true;
    }
    // With another tester ObdClient is already silent and has dropped the session.
    if (client_->quiet() || client_->otherTesterActive(nowMs) ||
        static_cast<uint32_t>(nowMs - sinceMs_) >= CLOSE_TIMEOUT_MS) {
        setListen_(true);
        state_ = ListenState::Entering;
        return false;
    }
    return true;
}
