// Which request comes next. Only chooses: the frame is sent from poll(), in client.cpp.
#include "../obd_client.h"

#include <string.h>

#include "constants.h"
#include "modules.h"
#include "tables.h"

using namespace obd;

// The next slow PID offered by the ECU; slowIndex advances past it. 0 = none.
uint8_t ObdClient::nextSlow(uint8_t &slowIndex) const {
    for (uint8_t tries = 0; tries < SLOW_PID_COUNT; ++tries) {
        const uint8_t pid = PIDS[FIRST_SLOW_PID + slowIndex].pid;
        slowIndex = static_cast<uint8_t>((slowIndex + 1) % SLOW_PID_COUNT);
        if (supported(pid)) return pid;
    }
    return 0;
}

// The road speed or slow signal that could expire while the page's reply comes. 0 = none.
uint8_t ObdClient::overduePid(uint32_t nowMs, uint8_t &slowIndex) const {
    const uint32_t speedAsked = nowMs - speedAskedMs_;
    const uint32_t speedAge = ageMs(nowMs, samples_[static_cast<size_t>(ObdSignal::Speed)].atMs);
    if (speedAsked >= SPEED_GUARD_MS || (speedAsked >= SPEED_REPEAT_MS && speedAge >= SPEED_LATE_MS)) return 0x0D;

    uint8_t afterNext = slowIndex;
    const uint8_t next = nextSlow(afterNext);
    for (uint8_t n = 0; n < SLOW_PID_COUNT; ++n) {
        const uint8_t index = static_cast<uint8_t>((slowIndex + n) % SLOW_PID_COUNT);
        const PidDefinition &definition = PIDS[FIRST_SLOW_PID + index];
        if (!supported(definition.pid)) continue;
        const Sample &sample = samples_[static_cast<size_t>(definition.signal)];
        const uint32_t asked = nowMs - slowAskedMs_[index];
        const uint32_t age = ageMs(nowMs, sample.atMs);
        const bool expiring = sample.valid && age >= SLOW_LATE_MS && age < 2 * SLOW_LATE_MS;
        if (asked < SLOW_GUARD_MS && !(expiring && asked >= SLOW_REPEAT_MS)) continue;
        if (definition.pid == next) slowIndex = afterNext;
        return definition.pid;
    }
    return 0;
}

// Only chooses the request; the turn is consumed in sent(), after a successful transmission.
ObdClient::Choice ObdClient::choose(uint32_t nowMs, ObdFocus focus, bool background) const {
    Choice choice;
    choice.slowIndex = slowIndex_;
    const bool page = focus == ObdFocus::Dpf || focus == ObdFocus::Egt;
    const bool car = focus == ObdFocus::Car && static_cast<uint32_t>(nowMs - carMs_) >= CAR_INTERVAL_MS;
    const uint8_t slot = slot_ % 4;
    if (page && sinceRpm_ >= MAX_OTHERS_BETWEEN_RPM) {
        choice.id = 0x0C;
        choice.turn = slot % 2 == 0 ? Turn::Normal : Turn::ExtraRpm;
        return choice;
    }

    // After the quick attempts, a mask without a reply does not block reading the values.
    if (maskWanted() &&
        (maskRetries_ < MASK_MAX_RETRIES ||
         (static_cast<uint32_t>(nowMs - lastMaskMs_) >= MASK_RETRY_INTERVAL_MS && (!page || pageTurn_)))) {
        choice.id = static_cast<uint16_t>(maskStep_ * 0x20);
        choice.turn = Turn::Mask;
        return choice;
    }

    // The background request slips in between two ordinary requests, without consuming their turn.
    const bool due = background && static_cast<uint32_t>(nowMs - backgroundMs_) >= BACKGROUND_INTERVAL_MS;
    Choice extra = choice;
    const bool log = extras_ && chooseExtra(nowMs, extra);
    const bool study = !log && extras_ && study_ && chooseStudy(nowMs, extra);
    const bool pressure = background && static_cast<uint32_t>(nowMs - rawAskedMs_) >= STOPPED_PRESSURE_MS && zeroRpm(nowMs) &&
                          rawAllowed(nowMs) && activeCandidate(ObdSignal::DpfPressure) == NO_SOURCE;
    Choice module = choice;
    const bool other = chooseModule(nowMs, module);
    if ((page || car || due || log || study || pressure || other) && pageTurn_) {
        if (!guardUsed_) {
            choice.id = overduePid(nowMs, choice.slowIndex);
            choice.turn = Turn::Guard;
            if (choice.id != 0) return choice;
        }
        if (due && choosePage(nowMs, focus, true, choice)) return choice;
        if (other) return module;
        if (log || study) return extra;
        if (pressure) {
            choice.service = READ_DID;
            choice.id = RAW_DID;
            choice.turn = Turn::Pressure;
            return choice;
        }
        if (car) {
            // With nothing to request for the DPF, the turn goes to the turbo pressure.
            const bool boost = supported(BOOST_PID);
            if ((!carBoost_ || !boost) && choosePage(nowMs, focus, false, choice)) return choice;
            if (boost) {
                choice.id = BOOST_PID;
                choice.turn = Turn::Boost;
                return choice;
            }
        }
        if (page && choosePage(nowMs, focus, false, choice)) return choice;
        choice.turn = Turn::Normal;
    }

    if (slot == 3 && wishes_ != 0 && wishTurns_ < WISH_TURNS && chooseWish(nowMs, choice)) return choice;

    // RPM on every second request; between them, road speed and a slow signal alternate.
    choice.id = slot == 1 ? 0x0D : slot == 3 ? nextSlow(choice.slowIndex) : 0x0C;
    if (choice.id == 0) choice.id = 0x0C;
    return choice;
}

bool ObdClient::extraAllowed(uint8_t index, uint32_t nowMs) const {
    const ExtraSample &sample = extraSamples_[index];
    // 01 24 is the same lambda as 01 34, from an ECU with another kind of probe: never both.
    if (index == static_cast<uint8_t>(ObdExtra::LambdaVoltage) && supported(EXTRA_PIDS[static_cast<uint8_t>(ObdExtra::Lambda)])) return false;
    return supported(EXTRA_PIDS[index]) && static_cast<uint32_t>(nowMs - sample.restFromMs) >= sample.restMs;
}

// The next value of EXTRA_ORDER or STUDY_ORDER, if its second has passed and the ECU offers one.
bool ObdClient::chooseExtra(uint32_t nowMs, Choice &choice) const {
    if (static_cast<uint32_t>(nowMs - extraMs_) < EXTRA_INTERVAL_MS) return false;
    return chooseFrom(EXTRA_ORDER, EXTRA_ORDER_SIZE, extraPos_, Turn::Extra, nowMs, choice);
}

// V13.3: what is only studied later. A slow ECU is asked less often, and only for the rail and the pedal.
bool ObdClient::chooseStudy(uint32_t nowMs, Choice &choice) const {
    if (static_cast<uint32_t>(nowMs - studyMs_) < (quick_ ? STUDY_INTERVAL_MS : SLOW_STUDY_INTERVAL_MS)) return false;
    return chooseFrom(STUDY_ORDER, quick_ ? STUDY_ORDER_SIZE : STUDY_ALWAYS, studyPos_, Turn::Study, nowMs, choice);
}

bool ObdClient::chooseFrom(const ObdExtra *order, uint8_t size, uint8_t from, Turn turn, uint32_t nowMs, Choice &choice) const {
    for (uint8_t tries = 0; tries < size; ++tries) {
        const uint8_t pos = static_cast<uint8_t>((from + tries) % size);
        const uint8_t index = static_cast<uint8_t>(order[pos]);
        if (!extraAllowed(index, nowMs)) continue;
        choice.id = EXTRA_PIDS[index];
        choice.turn = turn;
        choice.roundPos = static_cast<uint8_t>((pos + 1) % size);
        return true;
    }
    return false;
}

// The next value that is on the screen, if the ECU offers it.
bool ObdClient::chooseWish(uint32_t nowMs, Choice &choice) const {
    const uint8_t wishes = wishes_;
    for (uint8_t i = 0; wishTurns_ == 0 && i < SLOW_PID_COUNT; ++i) {
        const uint8_t pid = PIDS[FIRST_SLOW_PID + i].pid;
        if ((pid != WARNING_PIDS[0] && pid != WARNING_PIDS[1]) || !supported(pid)) continue;
        if (static_cast<uint32_t>(nowMs - slowAskedMs_[i]) < WARNING_INTERVAL_MS) continue;
        choice.id = pid;
        choice.turn = Turn::Wish;
        choice.wishStep = wishStep_;
        return true;
    }
    for (uint8_t tries = 0; tries < WISH_COUNT; ++tries) {
        const uint8_t step = static_cast<uint8_t>((wishStep_ + tries) % WISH_COUNT);
        const Wish &wish = WISHES[step];
        if (!(wishes & wish.bit)) continue;
        if (wish.pid == 0) {
            const uint8_t active = activeCandidate(wish.signal);
            const Track &t = track(wish.signal);
            if (active == NO_SOURCE || !t.confirmed || t.waitMs != 0) continue; // found in the background round
            choice.service = CANDIDATES[active].service;
            choice.id = CANDIDATES[active].id;
        } else {
            const uint8_t extra = extraIndex(wish.pid);
            if (extra < OBD_EXTRA_COUNT ? !extraAllowed(extra, nowMs) : !supported(wish.pid)) continue;
            choice.id = wish.pid;
        }
        choice.turn = Turn::Wish;
        choice.wishStep = static_cast<uint8_t>((step + 1) % WISH_COUNT);
        return true;
    }
    return false;
}

// The sources of the page, one by one. A request shared by several signals is sent once per round.
// The rare reading has its own list, with all of them; it skips the signals that the open page
// already asks for often, and has the oil in addition; its round is kept in the place of None.
bool ObdClient::choosePage(uint32_t nowMs, ObdFocus focus, bool rare, Choice &choice) const {
    const bool dpf = rare || focus == ObdFocus::Dpf || focus == ObdFocus::Car;
    const bool asksAll = focus == ObdFocus::Dpf || focus == ObdFocus::Car; // then only the oil is left for the rare one
    const ObdSignal *signals = rare ? RARE_PAGE : dpf ? DPF_PAGE : EGT_PAGE;
    const size_t size = rare ? sizeof(RARE_PAGE) : dpf ? sizeof(DPF_PAGE) : sizeof(EGT_PAGE);
    const uint8_t count = static_cast<uint8_t>(size / sizeof(ObdSignal));
    const Round &round = rounds_[static_cast<uint8_t>(rare ? ObdFocus::None : focus)];
    choice.turn = rare ? Turn::Rare : Turn::Page;
    choice.roundPos = round.pos;
    choice.roundAsked = round.asked;
    // A background round takes ~16 s: the lost reply of a good source is
    // requested again, only once, on the next turn, so that the log has no gaps.
    for (uint8_t i = 0; rare && i < count; ++i) {
        if (isAskedByPage(focus, signals[i])) continue;
        const uint8_t active = activeCandidate(signals[i]);
        const Track &t = track(signals[i]);
        if (active == NO_SOURCE || !t.confirmed || t.timeouts != 1 || t.waitMs != 0) continue;
        choice.service = CANDIDATES[active].service;
        choice.id = CANDIDATES[active].id;
        return true;
    }
    for (uint8_t tries = 0; tries < 2 * (count + 1); ++tries) {
        if (choice.roundPos >= count) {
            // V12.5: 22 14F5 answered on this ECU. While the DPF page is open it is
            // asked once per round, so its scale can be found from the capture.
            // V12.7: only while it is not refused. V12.8: on the other pages and in the
            // background too, if the ECU gives no pressure in hPa.
            if (dpf && !(rare && asksAll) && rawAllowed(nowMs) && (!rawAsked_ || (focus == ObdFocus::Dpf && !rare) ||
                                             activeCandidate(ObdSignal::DpfPressure) == NO_SOURCE)) {
                choice.roundPos = 0;
                choice.roundAsked = 0;
                choice.service = READ_DID;
                choice.id = RAW_DID;
                return true;
            }
            choice.roundPos = 0;
            choice.roundAsked = 0;
        }
        const ObdSignal signal = signals[choice.roundPos++];
        if (rare && isAskedByPage(focus, signal)) continue;
        if (signal == ObdSignal::OilTempUds && supported(OIL_PID)) continue;
        const uint8_t active = activeCandidate(signal);
        if (active == NO_SOURCE) continue;
        const Track &t = track(signal);
        if (t.waitMs != 0 && static_cast<uint32_t>(nowMs - t.waitFromMs) < t.waitMs) continue;
        const uint32_t request = bitOf(findRequest(CANDIDATES[active].service, CANDIDATES[active].id));
        if (choice.roundAsked & request) continue;
        choice.roundAsked |= request;
        choice.service = CANDIDATES[active].service;
        choice.id = CANDIDATES[active].id;
        return true;
    }
    return false;
}

void ObdClient::sent(const Choice &choice, ObdFocus focus, uint32_t nowMs) {
    ++requests_;
    if (requests_ % PACE_REQUESTS == 0) {
        quick_ = static_cast<uint32_t>(nowMs - paceMs_) <= PACE_MS;
        paceMs_ = nowMs;
    }
    const bool rpm = choice.service == MODE_01 && choice.id == 0x0C;
    if (rpm) sinceRpm_ = 0;
    else if (sinceRpm_ < MAX_OTHERS_BETWEEN_RPM) ++sinceRpm_;

    if (choice.turn == Turn::Normal && slot_ % 4 == 3) wishTurns_ = 0;
    if (choice.turn == Turn::Normal || choice.turn == Turn::Guard || choice.turn == Turn::Wish) {
        if (choice.service == MODE_01 && choice.id == 0x0D) speedAskedMs_ = nowMs;
        for (uint8_t i = 0; i < SLOW_PID_COUNT; ++i) {
            if (choice.service == MODE_01 && PIDS[FIRST_SLOW_PID + i].pid == choice.id) slowAskedMs_[i] = nowMs;
        }
        slowIndex_ = choice.slowIndex;
    }
    if (choice.service == READ_DID && choice.id == RAW_DID) rawAskedMs_ = nowMs;
    pageTurn_ = choice.turn == Turn::Normal || choice.turn == Turn::ExtraRpm || choice.turn == Turn::Wish;
    switch (choice.turn) {
        case Turn::Mask:     lastMaskMs_ = nowMs; break;
        case Turn::Normal:   ++slot_; break;
        case Turn::ExtraRpm: break;
        case Turn::Wish:
            ++slot_;
            ++wishTurns_;
            wishStep_ = choice.wishStep;
            break;
        case Turn::Guard:    guardUsed_ = true; break;
        case Turn::Boost:
            guardUsed_ = false;
            carBoost_ = false;
            carMs_ = nowMs;
            break;
        case Turn::Extra:
            guardUsed_ = false;
            extraMs_ = nowMs;
            extraPos_ = choice.roundPos;
            break;
        case Turn::Pressure: guardUsed_ = false; break;
        case Turn::Module: {
            guardUsed_ = false;
            ModuleSample &sample = moduleSamples_[choice.module];
            sample.asked = true;
            sample.askedMs = nowMs;
            modulePos_ = static_cast<uint8_t>((choice.module + 1) % OBD_MODULE_COUNT);
            break;
        }
        case Turn::Study:
            guardUsed_ = false;
            studyMs_ = nowMs;
            studyPos_ = choice.roundPos;
            break;
        case Turn::Rare:
        case Turn::Page: {
            guardUsed_ = false;
            const bool rare = choice.turn == Turn::Rare;
            if (rare) backgroundMs_ = nowMs;
            else if (focus == ObdFocus::Car) {
                carBoost_ = true;
                carMs_ = nowMs;
            }
            Round &round = rounds_[static_cast<uint8_t>(rare ? ObdFocus::None : focus)];
            round.pos = choice.roundPos;
            round.asked = choice.roundAsked;
            if (choice.service == READ_DID && choice.id == RAW_DID) rawAsked_ = true;
            break;
        }
    }
}
