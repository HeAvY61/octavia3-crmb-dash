// The extended session: 10 03, 3E 80 and 10 01. Nothing else is ever sent from here.
#include "../obd_client.h"

#include <string.h>

#include "constants.h"
#include "log_line.h"
#include "tables.h"

using namespace obd;

ObdSession ObdClient::session(uint32_t nowMs) const {
    if (!sessionWanted_) return ObdSession::Off;
    if (otherTesterActive(nowMs)) return ObdSession::OtherTester;
    if (sessionOpen_ && !sessionStale_ && isOnline(nowMs)) return ObdSession::Open;
    return sessionNrc_ != 0 || sessionHarmful_ ? ObdSession::Refused : ObdSession::Waiting;
}

// Only fresh readings count: after a pause, the count starts over.
void ObdClient::noteRpm(float rpm, uint32_t nowMs) {
    const bool running = rpm > 0;
    if (!rpmKnown_ || running != rpmRunning_ || static_cast<uint32_t>(nowMs - rpmAtMs_) >= FAST_VALUE_MAX_AGE_MS) {
        rpmSinceMs_ = nowMs;
    }
    rpmKnown_ = true;
    rpmRunning_ = running;
    rpmAtMs_ = nowMs;
}

bool ObdClient::engineRunning(uint32_t nowMs) const {
    return rpmKnown_ && rpmRunning_ && static_cast<uint32_t>(nowMs - rpmAtMs_) < FAST_VALUE_MAX_AGE_MS &&
           static_cast<uint32_t>(rpmAtMs_ - rpmSinceMs_) >= ENGINE_RUNNING_MS;
}

// A missing engine speed does not mean the engine is off.
bool ObdClient::engineStopped(uint32_t nowMs) const {
    return rpmKnown_ && !rpmRunning_ && static_cast<uint32_t>(nowMs - rpmAtMs_) < FAST_VALUE_MAX_AGE_MS &&
           static_cast<uint32_t>(rpmAtMs_ - rpmSinceMs_) >= ENGINE_STOPPED_MS;
}

// 3E 80 has no reply, so it is sent between two requests, without taking the turn of either.
bool ObdClient::keepAlive(uint32_t nowMs) {
    if (!sessionOpen_ || !sessionWanted_ || sessionClosing_ ||
        static_cast<uint32_t>(nowMs - keepAliveMs_) < KEEP_ALIVE_MS) return false;
    const uint8_t frame[8] = {0x02, TESTER_PRESENT, 0x80, 0x55, 0x55, 0x55, 0x55, 0x55};
    // If it was not sent, try again after 100 ms.
    const bool ok = send_(PHYSICAL_REQUEST_ID, frame, sizeof(frame));
    keepAliveMs_ = ok ? nowMs : nowMs - KEEP_ALIVE_MS + 100;
    keepAlivePause_ = ok;
    return ok;
}

// Opens or closes the session, in place of an ordinary request. It is sent only after
// an engine speed request, so that the latter does not wait more than one turn.
bool ObdClient::sessionTurn(uint32_t nowMs) {
    const bool wanted = sessionWanted_;
    if (!wanted) { // on a restart nothing remains of the old refusals
        sessionNrc_ = 0;
        sessionHarmful_ = false;
        sessionTries_ = harmCount_ = 0;
    }
    if (sessionOpen_ && !sessionClosing_ && !modeInSession_ && modeLost_ >= MAX_MODE_LOST) {
        sessionHarmful_ = true;
        harmMs_ = nowMs;
        if (harmCount_ < sizeof(HARM_RETRY_MS) / sizeof(HARM_RETRY_MS[0])) ++harmCount_;
        sessionClosing_ = true;
        logSession("closed", "the ECU no longer answers the usual requests", 0, nowMs);
    } else if (sessionOpen_ && modeInSession_) {
        sessionHarmful_ = false;
        harmCount_ = 0;
    }
    if ((sessionOpen_ || sessionUnsure_) && !sessionClosing_ && (!wanted || engineStopped(nowMs))) {
        sessionClosing_ = true;
        logSession("closed", wanted ? "the engine is stopped" : "turned off in the settings", 0, nowMs);
    }
    if (sinceRpm_ != 0) return false;

    uint8_t type = DEFAULT_SESSION;
    if (!sessionClosing_) {
        if (!wanted || sessionOpen_ || !engineRunning(nowMs)) return false;
        if (sessionHarmful_ && static_cast<uint32_t>(nowMs - harmMs_) < HARM_RETRY_MS[harmCount_ - 1]) return false;
        if (sessionTries_ > 0 && static_cast<uint32_t>(nowMs - sessionTriedMs_) < SESSION_RETRY_MS[sessionTries_ - 1]) return false;
        type = EXTENDED_SESSION;
    }
    const uint8_t frame[8] = {0x02, SESSION_CONTROL, type, 0x55, 0x55, 0x55, 0x55, 0x55};
    lastSendMs_ = nowMs;
    everSent_ = true;
    // Before transmitting, as for the other requests.
    pending_ = true;
    pendingWait_ = false;
    pendingService_ = SESSION_CONTROL;
    pendingId_ = type;
    if (!send_(PHYSICAL_REQUEST_ID, frame, sizeof(frame))) {
        pending_ = false;
        return true;
    }
    ++sinceRpm_; // the next attempt waits for an engine speed request
    return true;
}

void ObdClient::sessionReply(uint8_t type, uint32_t nowMs) {
    const bool own = pending_ && pendingService_ == SESSION_CONTROL && pendingId_ == type;
    if (type == EXTENDED_SESSION) {
        // With no pending request it is the late reply to 10 03; otherwise it is not ours.
        if (!own && !sessionUnsure_) return;
        if (own) pending_ = false;
        if (!sessionOpen_) sessionOpened(nowMs);
    } else if (own) {
        pending_ = false;
        sessionOpen_ = sessionUnsure_ = sessionClosing_ = false;
        closeTries_ = 0;
    }
}

// Refusal (code) or missing reply (0) to 10 03 or 10 01.
void ObdClient::sessionFailed(uint8_t code, uint32_t nowMs) {
    pending_ = false;
    if (pendingId_ == DEFAULT_SESSION) {
        // Our ordinary requests would keep the session open, so we insist a little.
        sessionOpen_ = false;
        sessionUnsure_ = sessionClosing_ = ++closeTries_ < MAX_CLOSE_TRIES;
        if (!sessionClosing_) closeTries_ = 0;
        return;
    }
    sessionTriedMs_ = nowMs;
    if (sessionTries_ < sizeof(SESSION_RETRY_MS) / sizeof(SESSION_RETRY_MS[0])) ++sessionTries_;
    if (code == 0) {
        sessionUnsure_ = true;
        logSession("no answer to 10 03", nullptr, 0, nowMs);
        return;
    }
    sessionNrc_ = code;
    logSession("refused", nullptr, code, nowMs);
}

void ObdClient::sessionOpened(uint32_t nowMs) {
    sessionOpen_ = true;
    sessionUnsure_ = false;
    sessionNrc_ = 0;
    sessionTries_ = closeTries_ = 0;
    sessionOpenedMs_ = keepAliveMs_ = nowMs;
    modeInSession_ = false;
    sessionStale_ = false;
    modeLost_ = 0;
    answeredOpen_ = 0;
    retryRefused();
    logSession("opened", nullptr, 0, nowMs);
}

// Sends nothing: the session is no longer ours or the ECU is absent.
void ObdClient::sessionLost(const char *reason, uint32_t nowMs) {
    if (sessionOpen_) logSession("lost", reason, 0, nowMs);
    sessionOpen_ = sessionUnsure_ = sessionClosing_ = false;
    keepAlivePause_ = false;
    sessionTries_ = closeTries_ = 0;
    sessionNrc_ = 0;
    sessionStale_ = false;
    reopenedFor_ = 0;
}

// 7F/7E with the session open means one of two things. If the source has already replied
// in this session, the ECU has left it: we reopen it, less and less often when it is lost
// quickly. If it has never replied, it may want another session: we reopen only once for
// it, and if the refusal repeats, the source is dropped like any refused source.
bool ObdClient::sessionExpired(uint8_t service, uint16_t id, uint8_t code, uint32_t nowMs) {
    if ((code != 0x7F && code != 0x7E) || !sessionOpen_ || sessionClosing_ || !sessionWanted_) return false;
    const uint8_t request = findRequest(service, id);
    const uint32_t bit = service == READ_DID && request != NO_SOURCE ? bitOf(request) : OTHER_SOURCES;
    const uint32_t lasted = nowMs - sessionOpenedMs_;
    if (answeredOpen_ & bit) {
        if (!sessionStale_) {
            sessionStale_ = true;
            sessionShort_ = lasted < SHORT_SESSION_MS;
            if (!sessionShort_) reopenLevel_ = 0;
        }
        if (lasted < SESSION_REOPEN_MS[reopenLevel_]) return false;
        if (sessionShort_ && reopenLevel_ + 1u < sizeof(SESSION_REOPEN_MS) / sizeof(SESSION_REOPEN_MS[0])) ++reopenLevel_;
    } else {
        const bool again = (reopenedFor_ & bit) != 0;
        reopenedFor_ |= bit;
        // Refusal right after a fresh 50 03: the lost session is not the cause.
        if (again || lasted < SESSION_REOPEN_MS[0]) return false;
    }
    pending_ = false;
    longActive_ = false;
    sessionOpen_ = false;
    if (service == READ_DID && id == RAW_DID) rawAsked_ = false; // asked again, like the others
    logSession("lost", "the ECU asks for the session again", code, nowMs);
    return true;
}

// The 22 sources dropped without a session deserve a new attempt, also those with NRC 31: some ECUs reply
// that way instead of 7F. Those dropped within a session stay so, otherwise we would retry endlessly.
void ObdClient::retryRefused() {
    for (uint8_t i = 0; i < CANDIDATE_COUNT; ++i) {
        const uint32_t bit = bitOf(i);
        if (CANDIDATES[i].service != READ_DID || !(failed_ & bit) || ((failedOpen_ | banned_) & bit)) continue;
        failed_ &= ~bit;
        bad_[i].used = 0;
        Track &t = track(CANDIDATES[i].signal);
        t.exhausted = t.session = t.refused = t.implausible = false;
        if (t.source == NO_SOURCE) {
            t.state = ObdState::Waiting;
            t.timeouts = t.busy = 0;
            t.waitMs = 0;
        }
    }
    if (rawRefused_ && !rawRefusedOpen_) {
        rawRefused_ = rawAsked_ = false;
        rawTimeouts_ = rawBusy_ = 0;
        rawWaitMs_ = 0;
    }
}

void ObdClient::logSession(const char *text, const char *detail, uint8_t code, uint32_t nowMs) {
    // The same refusal repeats every minute; it is written once.
    if (log_ == nullptr || (loggedSession_ != nullptr && strcmp(loggedSession_, text) == 0 && loggedSessionCode_ == code)) return;
    if (!spend(sessionBudget_, nowMs, 10, 10000)) return;
    loggedSession_ = text;
    loggedSessionCode_ = code;
    Line line;
    line.text("Session: ").text(text);
    if (code != 0) line.text(", NRC ").hex(code);
    if (detail != nullptr) line.text(" (").text(detail).text(")");
    log_(line.c_str());
}
