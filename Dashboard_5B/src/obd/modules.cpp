// V13.9: the reads from other computers and the two that say who the car is. See modules.h.
#include "modules.h"

#include <string.h>

#include "constants.h"
#include "log_line.h"
#include "tables.h"

using namespace obd;

namespace obd {

const ModuleRead MODULES[OBD_MODULE_COUNT] = {
    {PHYSICAL_REQUEST_ID, ENGINE_RESPONSE_ID, READ_DID, 0xF1AD, 4, 0, "7E0 22 F1AD"},    // seen with VCDS on the 2.0 TDI
    {REQUEST_ID, ENGINE_RESPONSE_ID, VIN_SERVICE, 0x02, 17, 0, "7DF 09 02"},             // the same
    {0x714, 0x77E, READ_DID, 0x202F, 1, 10000, "714 22 202F"},                           // public lists, not seen on our cars
    {0x7E1, GEARBOX_RESPONSE_ID, READ_DID, 0x3816, 1, 500, "7E1 22 3816"},               // the same
    {0x7E1, GEARBOX_RESPONSE_ID, READ_DID, 0x102B, 1, 10000, "7E1 22 102B"},
    {0x7E1, GEARBOX_RESPONSE_ID, READ_DID, 0x102C, 1, 10000, "7E1 22 102C"},
};

} // namespace obd

namespace {

constexpr uint8_t LOGGED_VALUE = 1, LOGGED_SILENT = 2, LOGGED_LAYOUT = 3; // a refusal is logged as its NRC, all above 0x0F

} // namespace

bool ObdClient::module(ObdModule which, uint32_t nowMs, uint32_t maxAgeMs, ObdModuleData &result) const {
    const ModuleSample &sample = moduleSamples_[static_cast<uint8_t>(which)];
    if (!sample.known || (maxAgeMs != 0 && ageMs(nowMs, sample.atMs) >= maxAgeMs)) return false;
    result = sample.data;
    return true;
}

ObdState ObdClient::moduleState(ObdModule which) const {
    const ModuleSample &sample = moduleSamples_[static_cast<uint8_t>(which)];
    return sample.known ? ObdState::Value : sample.refused ? ObdState::Unsupported :
           sample.failures >= MODULE_MAX_FAILURES ? ObdState::NoReply : ObdState::Waiting;
}

bool ObdClient::masks(uint8_t mask20[4], uint8_t mask60[4]) const {
    if (maskStep_ != MASK_COUNT) return false; // also after a silence: they are being read again
    memcpy(mask20, masks_[1], 4);
    memcpy(mask60, masks_[3], 4);
    return true;
}

// Is this read wanted now? Each one only on the car that needs it, so that a car which gives
// everything through the engine ECU sees nothing new except the two questions about who it is.
bool ObdClient::moduleWanted(uint8_t index, uint32_t nowMs) const {
    const ModuleSample &sample = moduleSamples_[index];
    const ModuleRead &read = MODULES[index];
    if (sample.refused) return false;
    const uint32_t since = static_cast<uint32_t>(nowMs - sample.askedMs);
    if (sample.asked) {
        // Who the car is: three silences end it until the engine is started again.
        if (sample.failures >= MODULE_MAX_FAILURES && (read.intervalMs == 0 || since < MODULE_REST_MS)) return false;
        if (since < (read.intervalMs != 0 && sample.failures == 0 ? read.intervalMs : MODULE_RETRY_MS)) return false;
    }
    if (read.intervalMs == 0 && sample.known) return false;
    switch (static_cast<ObdModule>(index)) {
        case ObdModule::EngineCode: return true;
        case ObdModule::Vin: // after the engine code, never together
            return moduleState(ObdModule::EngineCode) != ObdState::Waiting;
        case ObdModule::ClusterOil: { // only where the engine has no oil temperature at all
            const Track &oil = track(ObdSignal::OilTempUds);
            return !supported(OIL_PID) && oil.source == NO_SOURCE && oil.exhausted;
        }
        default: return gearboxAnswers_;
    }
}

bool ObdClient::chooseModule(uint32_t nowMs, Choice &choice) const {
    if (!modules_ || maskStep_ != MASK_COUNT || !isOnline(nowMs)) return false;
    for (uint8_t tries = 0; tries < OBD_MODULE_COUNT; ++tries) {
        const uint8_t index = static_cast<uint8_t>((modulePos_ + tries) % OBD_MODULE_COUNT);
        if (!moduleWanted(index, nowMs)) continue;
        choice.service = MODULES[index].service;
        choice.id = MODULES[index].id;
        choice.turn = Turn::Module;
        choice.module = index;
        return true;
    }
    return false;
}

// A frame from a computer we have just asked, about what it was asked: the answer to our own
// request, also when it comes after our wait has ended. Anything else from there belongs to
// another tester. The engine's refusals and long answers go the usual way.
bool ObdClient::moduleFrame(uint32_t id, const uint8_t *data, uint8_t length, uint32_t nowMs) {
    if (length < 5) return false;
    const uint8_t size = data[0];
    const bool first = (size >> 4) == 1 && data[2] == 0x62;
    const bool plain = size >= 3 && size <= 7 && size + 1 <= length;
    const bool negative = plain && data[1] == 0x7F && data[2] == READ_DID;
    const bool positive = plain && size >= 4 && data[1] == 0x62;
    if (!first && !negative && !positive) return false;
    if (id == ENGINE_RESPONSE_ID && !positive) return false;
    const uint16_t said = word16(first ? &data[3] : &data[2]);
    const bool pendingHere = modulePending() && MODULES[pendingModule_].replyId == id;
    for (uint8_t index = 0; index < OBD_MODULE_COUNT; ++index) {
        const ModuleRead &read = MODULES[index];
        const ModuleSample &sample = moduleSamples_[index];
        if (read.replyId != id || read.service != READ_DID) continue;
        const bool own = pendingHere && pendingModule_ == index;
        if (!own && !(sample.asked && static_cast<uint32_t>(nowMs - sample.askedMs) < LATE_REPLY_MS)) continue;
        // A refusal does not say what it refuses: it belongs to the pending request, if there is one.
        if (negative ? pendingHere && !own : said != read.id) continue;
        if (positive) moduleReply(index, &data[4], static_cast<uint8_t>(size - 3), nowMs);
        // A long answer is not the format we know, and gets no flow control. "Wait" (78) changes nothing.
        else if (own && first) moduleFailed(Failure::BadReply, 0, nowMs);
        else if (own && data[3] != 0x78) moduleFailed(data[3] == 0x21 || data[3] == 0x22 ? Failure::Busy : Failure::Refused, data[3], nowMs);
        return true;
    }
    return false;
}

void ObdClient::moduleReply(uint8_t index, const uint8_t *payload, uint8_t length, uint32_t nowMs) {
    const ModuleRead &read = MODULES[index];
    const bool own = modulePending() && pendingModule_ == index;
    if (length != read.length) {
        if (own) moduleFailed(Failure::BadReply, 0, nowMs);
        return;
    }
    ModuleSample &sample = moduleSamples_[index];
    memcpy(sample.data.data, payload, length);
    sample.data.length = length;
    sample.atMs = nowMs;
    sample.known = true;
    if (own) {
        sample.failures = 0; // a late answer stays "too slow": it is asked rarely
        pending_ = false;
    }
    if (read.replyId == ENGINE_RESPONSE_ID) alive(nowMs);
    else ++responses_;
    if (log_ == nullptr || sample.logged == LOGGED_VALUE) return;
    sample.logged = LOGGED_VALUE;
    Line line;
    line.text("MODUL: ").text(read.name).text(" ->");
    if (read.service == VIN_SERVICE) line.text(" 49 02, 17 caractere"); // the VIN itself is written once, by the sketch
    else line.text(" 62 ").hex16(read.id).bytes(payload, length);
    log_(line.c_str());
}

// The pending read got nothing. A refusal or an unknown format ends it until the ECU has been
// silent; without an answer it is tried three times, then once a minute.
void ObdClient::moduleFailed(Failure failure, uint8_t code, uint32_t nowMs) {
    (void)nowMs;
    const uint8_t index = pendingModule_;
    pending_ = false;
    longActive_ = false;
    if (index >= OBD_MODULE_COUNT) return;
    ModuleSample &sample = moduleSamples_[index];
    const bool final = failure == Failure::Refused || failure == Failure::Session || failure == Failure::BadReply;
    if (final) sample.refused = true;
    else if (sample.failures < MODULE_MAX_FAILURES) ++sample.failures;
    const uint8_t result = failure == Failure::BadReply ? LOGGED_LAYOUT : final || failure == Failure::Busy ? code : LOGGED_SILENT;
    if (log_ == nullptr || sample.logged == result || (!final && sample.failures < MODULE_MAX_FAILURES)) return;
    sample.logged = result;
    Line line;
    line.text("MODUL: ").text(MODULES[index].name).text(" -> ");
    if (result == LOGGED_LAYOUT) line.text("format necunoscut");
    else if (result == LOGGED_SILENT) line.text("fara raspuns");
    else line.text("NRC ").hex(code);
    log_(line.c_str());
}

// After the ECU has been silent (ignition off): what was refused may be asked once more.
void ObdClient::resetModules() {
    for (ModuleSample &sample : moduleSamples_) {
        sample.refused = false;
        sample.failures = 0;
    }
}
