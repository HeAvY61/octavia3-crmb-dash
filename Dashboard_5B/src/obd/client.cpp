// The state of the client, the frames it receives and poll(), which sends the next one.
#include "../obd_client.h"

#include <string.h>

#include "constants.h"
#include "modules.h"
#include "tables.h"
#include "../steady_read.h"

using namespace obd;

namespace {

// The 0x700-0x7FF range is used by diagnostics. Any frame from there, request or
// reply of any module, shows that another tester is at work. The exception is
// 0x7E8-0x7EF: this is how ECUs also reply to our own functional 7DF requests. Frames
// sent by the board do not get here (the controller does not receive its own).
bool isOtherTesterTraffic(uint32_t id) {
    return id >= 0x700 && id <= 0x7FF && (id < 0x7E8 || id > 0x7EF);
}

} // namespace

void ObdClient::begin(SendFunction send, uint32_t nowMs) {
    static_assert(CANDIDATES_SIZE == CANDIDATE_COUNT && CANDIDATE_COUNT <= 32, "Source table");
    static_assert(PID_COUNT - FIRST_SLOW_PID == SLOW_PID_COUNT, "Slow PID table");
    static_assert(static_cast<uint8_t>(ObdSignal::Count) <= 32, "missing_ has 32 bits");
    send_ = send;
    searchStartedMs_ = nowMs;
    speedAskedMs_ = nowMs;
    backgroundMs_ = nowMs;
    for (uint32_t &askedMs : slowAskedMs_) askedMs = nowMs;
    restartDiscovery();
}

void ObdClient::restartDiscovery() {
    memset(masks_, 0, sizeof(masks_));
    maskStep_ = 0;
    maskRetries_ = 0;
    slot_ = 0;
    slowIndex_ = 0;
    updateMissing();
}

bool ObdClient::supported(uint8_t pid) const {
    if (pid == 0) return true;
    const uint8_t index = pid - 1;
    const uint8_t mask = index / 32;
    if (mask >= MASK_COUNT) return false;
    return (masks_[mask][(index % 32) / 8] >> (7 - index % 8)) & 1;
}

// There is still a mask offered by the ECU but not read.
bool ObdClient::maskWanted() const {
    return maskStep_ < MASK_COUNT && supported(static_cast<uint8_t>(maskStep_ * 0x20));
}

void ObdClient::updateMissing() {
    uint32_t missing = 0;
    if (!maskWanted()) {
        for (uint8_t i = FIRST_SLOW_PID; i < PID_COUNT; ++i) {
            if (!supported(PIDS[i].pid)) missing |= bitOf(static_cast<uint8_t>(PIDS[i].signal));
        }
    }
    missing_ = missing;
}

bool ObdClient::isOnline(uint32_t nowMs) const {
    return everOnline_ && ageMs(nowMs, lastResponseMs_) < SIGNAL_TIMEOUT_MS;
}

bool ObdClient::otherTesterActive(uint32_t nowMs) const {
    return testerSeen_ && ageMs(nowMs, lastTesterMs_) < OTHER_TESTER_HOLD_MS;
}

// The ECU has just reported 0 rpm. An old or missing rpm is not a stopped engine.
bool ObdClient::zeroRpm(uint32_t nowMs) const {
    float rpm = 0;
    return value(ObdSignal::Rpm, nowMs, rpm) && rpm < 1.0f;
}

bool ObdClient::value(ObdSignal signal, uint32_t nowMs, float &result) const {
    const Sample &sample = samples_[static_cast<size_t>(signal)];
    uint32_t maxAge = SLOW_VALUE_MAX_AGE_MS;
    if (signal == ObdSignal::Rpm || signal == ObdSignal::Speed) maxAge = FAST_VALUE_MAX_AGE_MS;
    // An open page must not show an old value from the log as current.
    else if (isPageSignal(signal) && background_ && !isAskedByPage(focus_, signal)) maxAge = BACKGROUND_VALUE_MAX_AGE_MS;
    if (!sample.valid || !isOnline(nowMs) || ageMs(nowMs, sample.atMs) >= maxAge) return false;
    if (sample.ecuDefault && (sample.defaultStopped || zeroRpm(nowMs))) return false;
    result = sample.value;
    return true;
}

bool ObdClient::sample(ObdSignal signal, uint32_t nowMs, float &result, uint32_t &atMs) const {
    const Sample &stored = samples_[static_cast<size_t>(signal)];
    bool known = false;
    atMs = steadyRead([&] { return static_cast<uint32_t>(stored.atMs); },
                      [&] { known = value(signal, nowMs, result); });
    return known;
}

bool ObdClient::rawPressure(uint32_t nowMs, int16_t &raw, uint32_t &atMs) const {
    atMs = steadyRead([&] { return static_cast<uint32_t>(rawAtMs_); }, [&] { raw = rawValue_; });
    const bool rare = background_ && !isAskedByPage(focus_, ObdSignal::DpfPressure);
    const uint32_t maxAge = rare ? BACKGROUND_VALUE_MAX_AGE_MS : RAW_TIMEOUT_MS;
    return rawKnown_ && isOnline(nowMs) && static_cast<int32_t>(nowMs - atMs) < static_cast<int32_t>(maxAge);
}

bool ObdClient::rawPressureRpm(float &rpm) const {
    rpm = rawRpm_;
    return rawKnown_ && rawRpmKnown_;
}

bool ObdClient::extra(ObdExtra which, uint32_t nowMs, ObdExtraData &result) const {
    const ExtraSample &sample = extraSamples_[static_cast<uint8_t>(which)];
    if (!sample.known || !isOnline(nowMs) || ageMs(nowMs, sample.atMs) >= EXTRA_TIMEOUT_MS) return false;
    result = sample.data;
    return true;
}

ObdReading ObdClient::reading(ObdSignal signal, uint32_t nowMs) const {
    ObdReading result;
    if (isPageSignal(signal)) {
        if (!hasCandidate(signal)) {
            result.state = ObdState::NoIdentifier;
            return result;
        }
        const uint8_t source = track(signal).source;
        result.standard = source != NO_SOURCE && CANDIDATES[source].service == MODE_01;
        result.state = track(signal).state;
    } else {
        result.standard = true;
        if (missing_ & bitOf(static_cast<uint8_t>(signal))) result.state = ObdState::Unsupported;
    }
    if (value(signal, nowMs, result.value)) result.state = ObdState::Value;
    return result;
}

const char *ObdClient::source(ObdSignal signal) const {
    if (isPageSignal(signal)) {
        const uint8_t source = track(signal).source;
        return source == NO_SOURCE ? "-" : CANDIDATES[source].name;
    }
    if (samples_[static_cast<size_t>(signal)].valid) {
        for (const PidDefinition &definition : PIDS) {
            if (definition.signal == signal) return definition.name;
        }
    }
    return "-";
}

// ------------------------------------------------------------- Receiving

void ObdClient::alive(uint32_t nowMs) {
    lastResponseMs_ = nowMs;
    everOnline_ = true;
    ++responses_;
}

void ObdClient::onFrame(uint32_t id, bool extended, const uint8_t *data, uint8_t length, uint32_t nowMs) {
    if (extended || data == nullptr) return;
    // V13.9: the answer of the cluster or of the gearbox to our own request is not a tester.
    if (id != ENGINE_RESPONSE_ID && moduleFrame(id, data, length, nowMs)) return;
    if (isOtherTesterTraffic(id)) {
        lastTesterMs_ = nowMs; // before the index: another task may read them in between
        testerSeen_ = true;
        pending_ = false;
        longActive_ = false;
        // VCDS uses the same address: the session open now belongs to it. We no longer
        // keep it alive and do not close it; after the 5 s of silence we request it again.
        sessionLost("another tester on the bus", nowMs);
        if (id == PHYSICAL_REQUEST_ID) vcds_.request(data, length, nowMs);
        return;
    }
    // An automatic gearbox answers the functional requests too; a manual one has no computer.
    if (id == GEARBOX_RESPONSE_ID && length >= 3 && data[0] >= 2 && data[0] <= 7 && data[1] == 0x41) gearboxAnswers_ = true;
    if (id != ENGINE_RESPONSE_ID || length < 3) return;
    if (otherTesterActive(nowMs)) vcds_.reply(data, length, nowMs);

    const uint8_t frameType = data[0] >> 4;
    if (frameType == 1) return firstFrame(data, length, nowMs);
    if (frameType == 2) return consecutiveFrame(data, length, nowMs);
    if (frameType != 0) return;
    // A simple reply interrupts the reception of the long one; it keeps its own meaning.
    if (longActive_) requestFailed(Failure::Timeout, nowMs);

    const uint8_t size = data[0];
    if (size < 2 || size > 7 || size + 1 > length) return;

    if (data[1] == 0x41) {
        modeReply(data[2], &data[3], size - 2, nowMs);
    } else if (data[1] == 0x62 && size >= 3) {
        // 62 F4 PID is the UDS mirror of the standard PIDs, used by VCDS.
        if (data[2] == 0xF4) modeReply(data[3], &data[4], size - 3, nowMs);
        else if (!moduleFrame(id, data, length, nowMs)) pageReply(READ_DID, word16(&data[2]), &data[4], size - 3, nowMs);
    } else if (data[1] == (SESSION_CONTROL | 0x40)) {
        if (!otherTesterActive(nowMs)) sessionReply(data[2], nowMs);
    } else if (data[1] == 0x7F && pending_ && data[2] == pendingService_) {
        // Asked from another computer: a refusal from the engine is not about it.
        if (modulePending() && MODULES[pendingModule_].replyId != ENGINE_RESPONSE_ID) return;
        // The negative reply does not contain the identifier, so it belongs only to the pending request.
        negativeReply(size >= 3 ? data[3] : 0, nowMs);
    }
}

void ObdClient::modeReply(uint8_t pid, const uint8_t *payload, uint8_t length, uint32_t nowMs) {
    const bool own = pending_ && pendingService_ == MODE_01 && pendingId_ == pid;
    if (extraIndex(pid) < OBD_EXTRA_COUNT) {
        if (own) extraReply(extraIndex(pid), payload, length, nowMs);
        return;
    }
    if (isLongPid(pid)) {
        // A single frame cannot hold the whole reply: unknown format.
        if (own) pageReply(MODE_01, pid, payload, length, nowMs);
        return;
    }
    if (pid % 0x20 == 0 && pid / 0x20 < MASK_COUNT) {
        if (length < 4) return;
        const uint8_t mask = pid / 0x20;
        memcpy(masks_[mask], payload, 4);
        if (mask == maskStep_) {
            maskRetries_ = 0;
            const uint8_t next = maskStep_ + 1;
            maskStep_ = next < MASK_COUNT && supported(static_cast<uint8_t>(next * 0x20)) ? next : MASK_COUNT;
            if (maskStep_ == MASK_COUNT) logMasks();
        }
        updateMissing();
    } else {
        const PidDefinition *definition = nullptr;
        for (const PidDefinition &candidate : PIDS) {
            if (candidate.pid == pid) definition = &candidate;
        }
        if (definition == nullptr || length < definition->length) return;
        Sample &sample = samples_[static_cast<size_t>(definition->signal)];
        sample.value = decode(pid, payload);
        sample.atMs = nowMs;
        sample.valid = true;
        if (definition->signal == ObdSignal::Rpm) noteRpm(sample.value, nowMs);
    }
    if (own) {
        pending_ = false;
        modeInSession_ = true;
    }
    alive(nowMs);
}

// Complete reply for the DPF and EGT pages, to our own request or to that of VCDS.
void ObdClient::pageReply(uint8_t service, uint16_t id, const uint8_t *payload, uint8_t length, uint32_t nowMs) {
    const bool own = pending_ && pendingService_ == service && pendingId_ == id;
    const bool raw = service == READ_DID && id == RAW_DID;
    const uint8_t request = findRequest(service, id);
    if (request == NO_SOURCE && !raw) return;

    for (uint8_t i = raw ? CANDIDATE_COUNT : request; i < CANDIDATE_COUNT; ++i) {
        const Candidate &candidate = CANDIDATES[i];
        if (candidate.service != service || candidate.id != id) continue;
        Track &t = track(candidate.signal);
        const bool selected = t.source == i;
        // A source that was found is not replaced by another; a rejected one does not come back.
        if (!selected && (t.source != NO_SOURCE || (banned_ & bitOf(i)))) continue;
        // A reply requested for another signal does not skip a better, untried source.
        if (own && !selected) {
            const uint8_t active = activeCandidate(candidate.signal);
            if (active != NO_SOURCE && active != i) continue;
        }
        float decoded = 0;
        const bool offered = decode(candidate, payload, length, decoded);
        const bool good = offered && plausible(candidate.signal, decoded);
        if (!offered && !selected) {
            // An unannounced sensor may appear later; a wrong format stays wrong.
            if (!(failed_ & bitOf(i))) dropCandidate(i, Failure::BadReply, length != candidate.length);
            continue;
        }
        const bool late = !own && t.lateSource == i && !otherTesterActive(nowMs) &&
                          static_cast<uint32_t>(nowMs - t.lateMs) < LATE_REPLY_MS;
        if (own || late) {
            t.lateSource = NO_SOURCE;
            t.timeouts = 0;
            t.busy = 0;
            t.waitMs = late || pendingWait_ ? SLOW_SOURCE_WAIT_MS : candidate.signal == ObdSignal::OilTempUds ? OIL_WAIT_MS : 0;
            t.waitFromMs = late ? t.lateMs : nowMs; // otherwise the value would expire between requests
        }
        if (!good) {
            if (!(failed_ & bitOf(i)) && badValue(i, nowMs)) dropCandidate(i, offered ? Failure::Implausible : Failure::BadReply, false);
            continue;
        }
        bad_[i].used = 0;
        if (own || late || !selected) t.confirmed = own || late;
        if (!selected) {
            failed_ &= ~bitOf(i);
            t.exhausted = t.implausible = false;
            t.source = i;
            t.state = ObdState::Waiting;
        }
        Sample &sample = samples_[static_cast<size_t>(candidate.signal)];
        sample.value = decoded;
        sample.atMs = nowMs;
        sample.ecuDefault = service == READ_DID && id == EGT4_DID && word16(payload) == EGT4_DEFAULT;
        sample.defaultStopped = sample.ecuDefault && zeroRpm(nowMs);
        sample.valid = true;
    }

    if (raw && own && length != RAW_DID_LENGTH) rawFailed(Failure::BadReply, nowMs);
    if (raw && own && length == RAW_DID_LENGTH) {
        rawConfirmed_ = true;
        rawRefused_ = false;
        rawTimeouts_ = rawBusy_ = 0;
        rawWaitFromMs_ = nowMs;
        rawWaitMs_ = pendingWait_ ? SLOW_SOURCE_WAIT_MS : 0;
    }
    if (raw && length == RAW_DID_LENGTH) {
        rawRpmKnown_ = rpmKnown_ && static_cast<uint32_t>(nowMs - rpmAtMs_) < RAW_RPM_MAX_AGE_MS;
        rawRpm_ = samples_[static_cast<size_t>(ObdSignal::Rpm)].value;
        rawValue_ = static_cast<int16_t>(word16(payload));
        rawAtMs_ = nowMs;
        rawKnown_ = true;
    }
    if (own) {
        pending_ = false;
        if (service == MODE_01) modeInSession_ = true;
        else if (!raw && sessionOpen_) answeredOpen_ |= bitOf(request);
        logReply(service, id, payload, length, nowMs);
    }
    if (length == (raw ? RAW_DID_LENGTH : CANDIDATES[request].length)) alive(nowMs);
}

void ObdClient::negativeReply(uint8_t code, uint32_t nowMs) {
    if (modulePending()) {
        if (code != 0x78) moduleFailed(code == 0x21 || code == 0x22 ? Failure::Busy : Failure::Refused, code, nowMs);
        return;
    }
    // The ECU is working; wait without sending anything else. For an ordinary
    // request we do not wait, as in V11: the silence would blank the whole screen.
    const bool extra = pendingService_ == MODE_01 && extraIndex(pendingId_) < OBD_EXTRA_COUNT;
    if (code == 0x78 && (extra || isPageRequest(pendingService_, pendingId_))) {
        pendingWait_ = true;
        return;
    }
    const uint8_t service = pendingService_;
    const uint16_t id = pendingId_;
    if (service == SESSION_CONTROL) {
        if (code == 0x78) pendingWait_ = true;
        else sessionFailed(code, nowMs);
        return;
    }
    if (!extra && sessionExpired(service, id, code, nowMs)) return;
    Failure failure = Failure::Refused;
    if (code == 0x7F || code == 0x7E || code == 0x33) failure = Failure::Session;
    if (code == 0x21 || code == 0x22) failure = Failure::Busy;
    requestFailed(failure, nowMs);
    logFailure(service, id, code, nowMs);
}

// First frame of a long reply. Flow control is sent only here, only for
// our own pending request; the replies meant for VCDS are left alone.
void ObdClient::firstFrame(const uint8_t *data, uint8_t length, uint32_t nowMs) {
    if (longActive_) return requestFailed(Failure::Timeout, nowMs);
    if (!pending_ || length < 8 || send_ == nullptr || otherTesterActive(nowMs)) return;

    const uint16_t total = static_cast<uint16_t>(((data[0] & 0x0F) << 8) | data[1]);
    const bool ownDid = pendingService_ == READ_DID && data[2] == 0x62 && word16(&data[3]) == pendingId_;
    const bool ownPid = pendingService_ == MODE_01 && (isLongPid(pendingId_) || extraIndex(pendingId_) < OBD_EXTRA_COUNT) &&
                        data[2] == 0x41 && data[3] == pendingId_;
    // V13.9: the VIN, the only long answer taken outside Mode 01.
    const bool ownVin = modulePending() && pendingService_ == VIN_SERVICE && data[2] == (VIN_SERVICE | 0x40) && data[3] == pendingId_;
    if (!ownDid && !ownPid && !ownVin) return;
    if (ownDid || total < 8 || total > LONG_CAPACITY) { // longer than any known format
        const uint8_t service = pendingService_;
        const uint16_t id = pendingId_;
        requestFailed(Failure::BadReply, nowMs);
        return logFailure(service, id, RESULT_LAYOUT, nowMs);
    }

    memcpy(long_, &data[2], 6);
    longTotal_ = static_cast<uint8_t>(total);
    longHave_ = 6;
    longNext_ = 1;
    longAtMs_ = nowMs;
    longActive_ = true; // before transmitting: the continuation can arrive from send_()
    const uint8_t flowControl[8] = {0x30, 0, 0, 0x55, 0x55, 0x55, 0x55, 0x55};
    if (!send_(PHYSICAL_REQUEST_ID, flowControl, sizeof(flowControl)) && longActive_) {
        requestFailed(Failure::Timeout, nowMs);
    }
}

void ObdClient::consecutiveFrame(const uint8_t *data, uint8_t length, uint32_t nowMs) {
    if (!longActive_) return;
    const uint8_t left = longTotal_ - longHave_;
    const uint8_t count = left < 7 ? left : 7;
    if ((data[0] & 0x0F) != longNext_ || count + 1 > length ||
        static_cast<uint32_t>(nowMs - longAtMs_) >= LONG_FRAME_TIMEOUT_MS) {
        return requestFailed(Failure::Timeout, nowMs);
    }
    memcpy(&long_[longHave_], &data[1], count);
    longHave_ = static_cast<uint8_t>(longHave_ + count);
    longNext_ = (longNext_ + 1) & 0x0F;
    longAtMs_ = nowMs;
    if (longHave_ < longTotal_) return;
    longActive_ = false;
    if (modulePending()) return moduleReply(pendingModule_, &long_[3], static_cast<uint8_t>(longTotal_ - 3), nowMs); // after 49 02 and the count
    if (extraIndex(long_[1]) < OBD_EXTRA_COUNT) extraReply(extraIndex(long_[1]), &long_[2], longTotal_ - 2, nowMs);
    else pageReply(MODE_01, long_[1], &long_[2], longTotal_ - 2, nowMs);
}

// The bytes are kept whatever their number: what they mean is decided in obd_extra, and an
// unknown format is still in the log.
void ObdClient::extraReply(uint8_t index, const uint8_t *payload, uint8_t length, uint32_t nowMs) {
    static_assert(sizeof(ObdExtraData::data) == LONG_CAPACITY - 2, "The longest accepted answer must fit");
    ExtraSample &sample = extraSamples_[index];
    memcpy(sample.data.data, payload, length);
    sample.data.length = length;
    sample.atMs = nowMs;
    sample.known = true;
    sample.rested();
    pending_ = false;
    modeInSession_ = true;
    alive(nowMs);
}

void ObdClient::resume(uint32_t nowMs) {
    sessionLost("Listening mode", nowMs);
    pending_ = false;
    pendingWait_ = false;
    longActive_ = false;
    searchStartedMs_ = nowMs; // the ECU is searched again at the fast rate
}

// --------------------------------------------------------------- Polling

void ObdClient::poll(uint32_t nowMs) {
    if (send_ == nullptr || otherTesterActive(nowMs)) return;

    const bool online = isOnline(nowMs);
    if (online) {
        searchStartedMs_ = nowMs;
        wasOnline_ = true;
    } else {
        // The silence we impose after NRC 78 does not mean the ECU has gone. The
        // masks and refusals stay until the failure is blamed on the source;
        // otherwise the same source would block the board again, endlessly. If
        // the search that follows gets no reply either, the ECU is really absent.
        sessionLost("the ECU no longer answers", nowMs);
        rpmKnown_ = false;
        if (maskStep_ != 0 && !(pending_ && pendingWait_)) restartDiscovery();
        if (wasOnline_ && !pending_) {
            wasOnline_ = false;
            resetTracks();
        }
    }

    if (pending_) {
        const uint32_t since = longActive_ ? longAtMs_ : lastSendMs_;
        const uint32_t limit = longActive_ ? LONG_FRAME_TIMEOUT_MS : pendingWait_ ? RESPONSE_PENDING_MS :
            RESPONSE_TIMEOUT_MS;
        if (static_cast<uint32_t>(nowMs - since) < limit) return;
        requestFailed(Failure::Timeout, nowMs);
        // Without any reply the ECU is absent: the search stays at PID 00.
        if (!online) {
            if (maskStep_ != 0) restartDiscovery();
            maskRetries_ = 0;
        }
    }

    if (online && keepAlive(nowMs)) return;
    if (keepAlivePause_) {
        if (static_cast<uint32_t>(nowMs - keepAliveMs_) < KEEP_ALIVE_PAUSE_MS) return;
        keepAlivePause_ = false;
    }

    const uint32_t interval = online ? ONLINE_INTERVAL_MS :
        (static_cast<uint32_t>(nowMs - searchStartedMs_) < SEARCH_DURATION_MS ?
            SEARCH_INTERVAL_MS : IDLE_INTERVAL_MS);
    if (everSent_ && static_cast<uint32_t>(nowMs - lastSendMs_) < interval) return;

    if (online && sessionTurn(nowMs)) return;

    // Read only once: another task can change them at any time.
    const ObdFocus focus = online ? static_cast<ObdFocus>(focus_) : ObdFocus::None;
    // The DPF and Car pages already request everything.
    const bool background = online && background_;
    if (focus != ObdFocus::None || background) refreshTracks(nowMs);
    const Choice choice = choose(nowMs, focus, background);

    const uint8_t low = static_cast<uint8_t>(choice.id & 0xFF);
    const uint8_t standard[8] = {0x02, MODE_01, low, 0, 0, 0, 0, 0};
    const uint8_t did[8] = {0x03, READ_DID, static_cast<uint8_t>(choice.id >> 8), low, 0x55, 0x55, 0x55, 0x55};
    const uint8_t vin[8] = {0x02, VIN_SERVICE, low, 0, 0, 0, 0, 0};
    const bool uds = choice.service == READ_DID;
    const bool other = choice.module != NO_MODULE;
    lastSendMs_ = nowMs;
    everSent_ = true;
    // Before transmitting: the reply can arrive from inside send_() itself.
    pending_ = true;
    pendingWait_ = false;
    pendingService_ = choice.service;
    pendingId_ = choice.id;
    pendingModule_ = choice.module;
    if (!send_(other ? MODULES[choice.module].requestId : uds ? PHYSICAL_REQUEST_ID : REQUEST_ID,
               uds ? did : choice.service == VIN_SERVICE ? vin : standard, 8)) {
        pending_ = false; // the same request will be sent again after the minimum interval
        return;
    }
    sent(choice, focus, nowMs);
}
