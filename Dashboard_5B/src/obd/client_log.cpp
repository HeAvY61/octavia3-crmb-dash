// What the client itself writes to the log: first answers, refusals and the masks.
#include "../obd_client.h"

#include <string.h>

#include "constants.h"
#include "log_line.h"
#include "tables.h"

using namespace obd;

// The first reply of each source, then only if the result changes.
void ObdClient::logReply(uint8_t service, uint16_t id, const uint8_t *payload, uint8_t length, uint32_t nowMs) {
    if (log_ == nullptr) return;
    const bool raw = service == READ_DID && id == RAW_DID;
    const uint8_t request = findRequest(service, id);
    Line line;
    line.text(service == READ_DID ? "UDS: 22 " : "OBD: 01 ");
    if (service == READ_DID) line.hex16(id).text(" -> 62 ").hex16(id);
    else line.hex(static_cast<uint8_t>(id)).text(" -> 41 ").hex(static_cast<uint8_t>(id));
    line.bytes(payload, length);

    uint8_t result = RESULT_LAYOUT;
    if (raw) {
        if (length == RAW_DID_LENGTH) line.text(" = ").integer(static_cast<int16_t>(word16(payload))).text(" brut (1 hPa pe unitate, neconfirmat)");
    } else if (length == CANDIDATES[request].length) {
        result = RESULT_NO_VALUE;
        line.text(" =");
        for (const Candidate &candidate : CANDIDATES) {
            if (candidate.service != service || candidate.id != id) continue;
            float decoded = 0;
            if (!decode(candidate, payload, length, decoded)) { line.text(" -"); continue; }
            line.text(" ").number(decoded, candidate.divisor == 1 ? 0 : candidate.divisor == 100 ? 2 : 1);
            if (plausible(candidate.signal, decoded)) result = RESULT_VALUE;
            else line.text("(imposibil)");
        }
        line.text(unit(CANDIDATES[request].signal));
    } else {
        line.text(" format necunoscut");
    }
    if (raw) {
        if (rawLogged_) return; // every value is in the USB stream
        rawLogged_ = true;
    } else {
        if (loggedResult_[request] == result || !spend(pageBudget_, nowMs, 24, 1000)) return;
        loggedResult_[request] = result;
    }
    log_(line.c_str());
}

void ObdClient::logFailure(uint8_t service, uint16_t id, uint8_t code, uint32_t nowMs) {
    const uint8_t request = findRequest(service, id);
    const bool raw = service == READ_DID && id == RAW_DID;
    if (log_ == nullptr || (request == NO_SOURCE && !raw)) return;
    if (raw) {
        if (rawFailureLogged_ == code) return;
        rawFailureLogged_ = code;
    } else {
        if (loggedResult_[request] == code || !spend(pageBudget_, nowMs, 24, 1000)) return;
        loggedResult_[request] = code;
    }
    Line line;
    line.text(service == READ_DID ? "UDS: " : "OBD: ").text(raw ? "22 14F5" : CANDIDATES[request].name).text(" -> ");
    if (code == RESULT_NO_REPLY) line.text("fara raspuns");
    else if (code == RESULT_LAYOUT) line.text("raspuns lung, format necunoscut");
    else line.text("NRC ").hex(code);
    log_(line.c_str());
}

void ObdClient::logMasks() {
    if (log_ == nullptr || masksLogged_) return;
    masksLogged_ = true;
    Line line;
    line.text("OBD: masti");
    for (uint8_t mask = 0; mask < MASK_COUNT; ++mask) {
        line.text(" ").hex(static_cast<uint8_t>(mask * 0x20)).text("=");
        if (!supported(static_cast<uint8_t>(mask * 0x20))) line.text("-");
        else for (uint8_t value : masks_[mask]) line.hex(value);
    }
    line.text(";");
    constexpr uint8_t LONG_PIDS[] = {0x78, 0x7A, 0x7C, 0x8B};
    for (uint8_t pid : LONG_PIDS) line.text(" ").hex(pid).text(supported(pid) ? "=da" : "=nu");
    log_(line.c_str());
}
