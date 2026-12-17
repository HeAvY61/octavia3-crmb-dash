// Which identifier is used for each value of the DPF and EGT pages, and what a failure means.
#include "../obd_client.h"

#include <string.h>

#include "constants.h"
#include "tables.h"

using namespace obd;

// A refusal rests long. An ECU that asked for time and then said nothing held up all the other
// requests: rarely again. Lost and busy replies pass: after a few, once after each short rest.
void ObdClient::extraFailed(uint8_t index, Failure failure, uint32_t nowMs) {
    ExtraSample &sample = extraSamples_[index];
    if (sample.failures < MAX_EXTRA_FAILURES) ++sample.failures;
    sample.restMs = failure == Failure::Refused ? EXHAUSTED_RETRY_MS : pendingWait_ ? STUCK_SOURCE_WAIT_MS :
                    sample.failures >= MAX_EXTRA_FAILURES ? LOST_EXTRA_RETRY_MS : 0;
    sample.restFromMs = nowMs;
}

// The source to request now for the signal; NO_SOURCE if there is nothing to ask.
uint8_t ObdClient::activeCandidate(ObdSignal signal) const {
    const uint8_t source = track(signal).source;
    if (source != NO_SOURCE) {
        const Candidate &candidate = CANDIDATES[source];
        return candidate.service == MODE_01 && !supported(static_cast<uint8_t>(candidate.id)) ? NO_SOURCE : source;
    }
    for (uint8_t i = 0; i < CANDIDATE_COUNT; ++i) {
        const Candidate &candidate = CANDIDATES[i];
        if (candidate.signal != signal || (failed_ & bitOf(i))) continue;
        if (candidate.service == MODE_01 && !supported(static_cast<uint8_t>(candidate.id))) {
            // While the mask may still arrive, do not move on to a weaker source.
            if (maskWanted() && maskRetries_ < MASK_LOST_RETRIES) return NO_SOURCE;
            continue;
        }
        return i;
    }
    return NO_SOURCE;
}

// Counts consecutive replies without a good value; true when the source must be dropped.
bool ObdClient::badValue(uint8_t index, uint32_t nowMs) {
    Budget &bad = bad_[index];
    if (bad.used != 0 && static_cast<uint32_t>(nowMs - bad.atMs) < BAD_VALUE_INTERVAL_MS) return false;
    bad.atMs = nowMs;
    return ++bad.used >= MAX_BAD_VALUES;
}

void ObdClient::dropCandidate(uint8_t index, Failure failure, bool forGood) {
    Track &t = track(CANDIDATES[index].signal);
    // The attempts count the active source; dropping another one does not restart them from zero.
    const bool active = activeCandidate(CANDIDATES[index].signal) == index;
    failed_ |= bitOf(index);
    if (sessionOpen_) failedOpen_ |= bitOf(index);
    bad_[index].used = 0;
    if (forGood) banned_ |= bitOf(index);
    if (failure == Failure::Implausible) t.implausible = true;
    else if (failure == Failure::Session) t.session = true;
    else if (failure != Failure::Timeout) t.refused = true;
    if (t.source == index) {
        samples_[static_cast<size_t>(CANDIDATES[index].signal)].valid = false;
        t.source = NO_SOURCE;
        t.confirmed = false;
    }
    if (!active) return;
    t.timeouts = 0;
    t.busy = 0;
    t.waitMs = 0;
}

// Forgets the refusals when the ECU disappears; the source found stays, but must be reconfirmed.
void ObdClient::resetTracks() {
    failed_ = 0;
    banned_ = 0;
    failedOpen_ = 0;
    reopenedFor_ = 0;
    for (Round &round : rounds_) round.asked = 0;
    for (Budget &bad : bad_) bad.used = 0;
    rawRefused_ = rawConfirmed_ = false;
    rawTimeouts_ = rawBusy_ = 0;
    rawWaitMs_ = 0;
    for (ExtraSample &sample : extraSamples_) sample.rested();
    resetModules();
    for (Track &t : tracks_) {
        t.state = ObdState::Waiting;
        t.confirmed = t.exhausted = t.session = t.refused = t.implausible = false;
        t.timeouts = t.busy = 0;
        t.waitMs = 0;
    }
}

bool ObdClient::rawAllowed(uint32_t nowMs) const {
    if (rawRefused_) return static_cast<uint32_t>(nowMs - rawRefusedMs_) >= EXHAUSTED_RETRY_MS;
    return rawWaitMs_ == 0 || static_cast<uint32_t>(nowMs - rawWaitFromMs_) >= rawWaitMs_;
}

// The same steps as for the sources in requestFailed().
void ObdClient::rawFailed(Failure failure, uint32_t nowMs) {
    if (rawRefused_) { // the try after 10 minutes starts from the beginning
        rawRefused_ = rawConfirmed_ = false;
        rawTimeouts_ = rawBusy_ = 0;
    }
    rawWaitFromMs_ = nowMs;
    if (rawConfirmed_) {
        if (rawTimeouts_ < MAX_TIMEOUTS) ++rawTimeouts_;
        rawWaitMs_ = pendingWait_ ? STUCK_SOURCE_WAIT_MS : rawTimeouts_ >= MAX_TIMEOUTS ? KNOWN_SOURCE_WAIT_MS : 0;
    } else if (failure == Failure::Timeout && ++rawTimeouts_ < MAX_TIMEOUTS) {
        rawWaitMs_ = pendingWait_ ? SLOW_SOURCE_WAIT_MS : TIMEOUT_WAIT_MS;
    } else if (failure == Failure::Busy && ++rawBusy_ <= MAX_BUSY_RETRIES) {
        rawWaitMs_ = BUSY_WAIT_MS;
    } else {
        rawRefused_ = true;
        rawRefusedOpen_ = sessionOpen_;
        rawRefusedMs_ = nowMs;
        rawWaitMs_ = 0;
    }
}

void ObdClient::refreshTracks(uint32_t nowMs) {
    const bool masksKnown = !maskWanted();
    for (uint8_t k = 0; k < PAGE_SIGNAL_COUNT; ++k) {
        const ObdSignal signal = static_cast<ObdSignal>(FIRST_PAGE_SIGNAL + k);
        Track &t = tracks_[k];
        uint32_t all = 0;
        for (uint8_t i = 0; i < CANDIDATE_COUNT; ++i) {
            if (CANDIDATES[i].signal == signal) all |= bitOf(i);
        }
        if (t.exhausted && static_cast<uint32_t>(nowMs - t.exhaustedMs) >= EXHAUSTED_RETRY_MS) {
            failed_ &= ~all;
            banned_ &= ~all;
            failedOpen_ &= ~all;
            t.exhausted = t.session = t.refused = t.implausible = false;
        }
        for (uint8_t i = 0; masksKnown && i < CANDIDATE_COUNT; ++i) {
            const Candidate &candidate = CANDIDATES[i];
            if (candidate.signal == signal && candidate.service == MODE_01 && !(failed_ & bitOf(i)) &&
                (t.source == NO_SOURCE || t.source == i) && !supported(static_cast<uint8_t>(candidate.id))) {
                dropCandidate(i, Failure::Refused, false);
            }
        }
        const bool waitingForMask = !masksKnown && maskRetries_ < MASK_LOST_RETRIES && (failed_ & all) != all;
        if (t.source != NO_SOURCE || waitingForMask || activeCandidate(signal) != NO_SOURCE) {
            t.exhausted = false;
            t.state = ObdState::Waiting;
            continue;
        }
        if (!t.exhausted) {
            t.exhausted = true;
            t.exhaustedMs = nowMs;
        }
        // A source replies, but without good values: neither a refusal nor a session problem.
        t.state = t.implausible ? ObdState::NoReply : t.session ? ObdState::NeedsSession : t.refused ? ObdState::Unsupported : ObdState::NoReply;
    }
}

// The pending request got no value: refusal, interrupted reply or timeout.
void ObdClient::requestFailed(Failure failure, uint32_t nowMs) {
    const uint8_t service = pendingService_;
    const uint16_t id = pendingId_;
    if (modulePending()) return moduleFailed(failure, 0, nowMs);
    if (service == SESSION_CONTROL) return sessionFailed(0, nowMs);
    pending_ = false;
    longActive_ = false;
    // Only the requests sent after the opening say anything about the session.
    if (service == MODE_01 && sessionOpen_ && modeLost_ < MAX_MODE_LOST &&
        static_cast<int32_t>(lastSendMs_ - sessionOpenedMs_) >= 0) ++modeLost_;
    if (service == READ_DID && id == RAW_DID) rawFailed(failure, nowMs);
    if (service == MODE_01 && extraIndex(id) < OBD_EXTRA_COUNT) return extraFailed(extraIndex(id), failure, nowMs);
    if (service == MODE_01 && id % 0x20 == 0) {
        if (maskRetries_ < MASK_LOST_RETRIES) ++maskRetries_;
        return;
    }
    const uint8_t request = findRequest(service, id);
    bool silent = service == READ_DID && id == RAW_DID && failure == Failure::Timeout;
    for (uint8_t k = 0; k < PAGE_SIGNAL_COUNT; ++k) {
        const ObdSignal signal = static_cast<ObdSignal>(FIRST_PAGE_SIGNAL + k);
        const uint8_t active = activeCandidate(signal);
        if (active == NO_SOURCE || CANDIDATES[active].service != service || CANDIDATES[active].id != id) {
            // A foreign reply has changed the source meanwhile; the refusal stays with the requested source.
            if (service == READ_DID && failure != Failure::Timeout && failure != Failure::Busy && request != NO_SOURCE &&
                CANDIDATES[request].signal == signal && !(failed_ & bitOf(request))) dropCandidate(request, failure, false);
            continue;
        }
        Track &t = tracks_[k];
        t.waitFromMs = nowMs;
        t.lateSource = failure == Failure::Timeout && pendingWait_ ? active : NO_SOURCE;
        t.lateMs = nowMs;
        if (t.confirmed) { // good source, but busy: keep requesting it, less often
            if (t.timeouts < MAX_TIMEOUTS) ++t.timeouts;
            t.waitMs = pendingWait_ ? STUCK_SOURCE_WAIT_MS : t.timeouts >= MAX_TIMEOUTS ? KNOWN_SOURCE_WAIT_MS : 0;
        } else if (failure == Failure::Timeout && ++t.timeouts < MAX_TIMEOUTS) {
            t.waitMs = pendingWait_ ? SLOW_SOURCE_WAIT_MS : TIMEOUT_WAIT_MS;
        } else if (failure == Failure::Busy && ++t.busy <= MAX_BUSY_RETRIES) {
            t.waitMs = BUSY_WAIT_MS;
        } else {
            silent |= failure == Failure::Timeout;
            dropCandidate(active, failure, false);
        }
    }
    if (silent) logFailure(service, id, RESULT_NO_REPLY, nowMs);
}
