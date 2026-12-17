#include "vcds_listener.h"

#include <string.h>

#include "constants.h"
#include "log_line.h"
#include "tables.h"

namespace obd {

namespace {
constexpr uint32_t LEARN_INTERVAL_MS = 500;
constexpr uint32_t MULTI_INTERVAL_MS = 1000;
constexpr uint32_t MULTI_REPEAT_MS = 5000;
constexpr uint8_t MULTI_MAX_LINES = 12;
constexpr uint8_t LEARN_NRC = 0xF0;      // instead of a length
constexpr uint8_t LEARN_NO_REPLY = 0xF1;
} // namespace

// Learning mode: what VCDS requests from the engine ECU and what it replies. The services
// that help to find the identifiers are written: 22, 2C (dynamic definitions), 10 and the
// first 3E. For 27 only the function and the result are written, never the seed or the key.
void VcdsListener::request(const uint8_t *data, uint8_t length, uint32_t nowMs) {
    if (log_ == nullptr || length < 3) return;
    const uint8_t frameType = data[0] >> 4;
    if (frameType == 2) { // the rest of a long request
        if (multiRequest_) logMulti("7E0", data, length);
        return;
    }
    const bool single = frameType == 0 && data[0] >= 2 && data[0] <= 7 && data[0] + 1 <= length;
    const bool first = frameType == 1 && length == 8; // a First Frame always has 8 bytes
    if (!single && !first) return;
    const uint8_t service = single ? data[1] : data[2];
    if (service == TESTER_PRESENT) { // does not interrupt the exchange in progress
        if (testerPresentLogged_) return;
        testerPresentLogged_ = true;
        Line line;
        log_(line.text("VCDS: 3E ").hex(single ? data[2] : data[3]).c_str());
        return;
    }

    // A new request ends the old exchange. The raw frames stop here,
    // otherwise the continuation of a 67 reply would reach the log.
    if (asked_) learn(askedDid_, LEARN_NO_REPLY, nullptr, nowMs); // the previous request got no reply
    if (askedService_ != 0) learnService(askedService_, nullptr, 0, nowMs);
    asked_ = multiRequest_ = multiLogged_ = false;
    multiFrames_ = 0;
    askedService_ = 0;

    if (service == SESSION_CONTROL || service == SECURITY_ACCESS) {
        askedService_ = service;
        askedSub_ = single ? data[2] : data[3];
    } else if (service == DEFINE_DID) {
        // Several definitions come one after another, so they have their own limit.
        multiRequest_ = true;
        multiLogged_ = spend(defineBudget_, nowMs, 10, 1000);
        multiLines_ = 0;
        logMulti("7E0", data, length);
    } else if (service == READ_DID && (first || data[0] >= 3)) {
        asked_ = single && data[0] == 3;
        multiRequest_ = !asked_;
        if (asked_) {
            askedDid_ = word16(&data[2]);
        } else {
            openMulti(data, nowMs);
            logMulti("7E0", data, length);
        }
    }
}

void VcdsListener::reply(const uint8_t *data, uint8_t length, uint32_t nowMs) {
    if (log_ == nullptr) return; // length >= 3, checked in ObdClient::onFrame()
    const uint8_t frameType = data[0] >> 4;
    if (frameType == 2) return logMulti("7E8", data, length);
    if (frameType == 1) {
        multiFrames_ = 0;
        if (length != 8) return;
        if (askedService_ != 0 && data[2] == (askedService_ | 0x40)) return learnService(askedService_, &data[3], 1, nowMs);
        if (data[2] != (READ_DID | 0x40) && data[2] != (DEFINE_DID | 0x40)) return;
        asked_ = false;
        if (!multiRequest_) openMulti(data, nowMs);
        return logMulti("7E8", data, length);
    }
    const uint8_t size = data[0];
    if (frameType != 0 || size < 2 || size > 7 || size + 1 > length) return;
    if (askedService_ != 0) {
        if (data[1] == (askedService_ | 0x40)) return learnService(askedService_, &data[2], size - 1, nowMs);
        if (data[1] == 0x7F && size >= 3 && data[2] == askedService_) {
            if (data[3] != 0x78) learnService(askedService_, &data[3], 0, nowMs);
            return;
        }
    }
    if (size < 3) return;
    const bool negative = data[1] == 0x7F && (data[2] == READ_DID || data[2] == DEFINE_DID);
    if (data[1] != (READ_DID | 0x40) && data[1] != (DEFINE_DID | 0x40) && !negative) return;
    if (multiRequest_) return logMulti("7E8", data, length);
    if (data[1] == (DEFINE_DID | 0x40) || (negative && data[2] == DEFINE_DID)) return;
    if (negative) {
        if (!asked_ || data[3] == 0x78) return;
        asked_ = false;
        learn(askedDid_, LEARN_NRC, &data[3], nowMs);
    } else {
        const uint16_t did = word16(&data[2]);
        if (did == askedDid_) asked_ = false;
        learn(did, size - 3, &data[4], nowMs);
    }
}

// The result of a 10 or 27 request. length = 0: reply is the NRC or, if it is
// missing, the ECU did not reply. Otherwise reply starts with the confirmed function.
void VcdsListener::learnService(uint8_t service, const uint8_t *reply, uint8_t length, uint32_t nowMs) {
    askedService_ = 0;
    const uint8_t result = length > 0 ? 0 : reply != nullptr ? reply[0] : 0xFF;
    const uint32_t hash = static_cast<uint32_t>(service) << 16 | static_cast<uint32_t>(askedSub_) << 8 | result;
    if (hash == serviceHash_ && static_cast<uint32_t>(nowMs - serviceMs_) < MULTI_REPEAT_MS) return;
    if (!spend(serviceBudget_, nowMs, 10, 1000)) return;
    serviceHash_ = hash;
    serviceMs_ = nowMs;
    Line line;
    line.text("VCDS: ").hex(service).text(" ").hex(askedSub_).text(" -> ");
    if (length > 0) {
        // After the function of 27 comes the seed: it never leaves this frame.
        line.hex(static_cast<uint8_t>(service | 0x40)).bytes(reply, service == SECURITY_ACCESS ? 1 : length);
    } else if (reply != nullptr) {
        line.text("NRC ").hex(reply[0]);
    } else {
        line.text("fara raspuns");
    }
    log_(line.c_str());
}

// Writes a DID when it first appears and when its data changes, at most every 500 ms.
void VcdsListener::learn(uint16_t did, uint8_t length, const uint8_t *data, uint32_t nowMs) {
    const uint8_t count = length <= 4 ? length : length == LEARN_NRC ? 1 : 0;
    Learned *entry = nullptr;
    for (Learned &candidate : learned_) {
        if (candidate.length != EMPTY && candidate.did == did) entry = &candidate;
    }
    if (entry != nullptr) {
        if (length == LEARN_NO_REPLY) return;
        if (entry->length == length && memcmp(entry->data, data, count) == 0) return;
        if (static_cast<uint32_t>(nowMs - entry->loggedMs) < LEARN_INTERVAL_MS) return;
    }
    // Without budget nothing is stored: the line will be written on the next reply.
    if (!spend(learnBudget_, nowMs, 12, 100)) return;
    if (entry == nullptr) { // a free slot or the oldest one
        entry = &learned_[0];
        for (Learned &candidate : learned_) {
            if (entry->length == EMPTY) break;
            if (candidate.length == EMPTY ||
                static_cast<uint32_t>(nowMs - candidate.loggedMs) > static_cast<uint32_t>(nowMs - entry->loggedMs)) {
                entry = &candidate;
            }
        }
    }
    entry->did = did;
    entry->length = length;
    entry->loggedMs = nowMs;
    if (count > 0) memcpy(entry->data, data, count);

    Line line;
    line.text("VCDS: 22 ").hex16(did).text(" -> ");
    if (length == LEARN_NRC) line.text("NRC ").hex(data[0]);
    else if (length == LEARN_NO_REPLY) line.text("fara raspuns");
    else line.text("62 ").hex16(did).bytes(data, count);
    log_(line.c_str());
}

// Multi-frame exchanges are written raw and whole, at most one per second; the
// same exchange is repeated only after 5 s, so that the others show up too.
void VcdsListener::openMulti(const uint8_t *data, uint32_t nowMs) {
    uint32_t hash = 0;
    for (uint8_t i = 0; i < 4; ++i) hash = hash << 8 | data[i + 1];
    const uint32_t since = nowMs - multiMs_;
    multiLogged_ = multiHash_ == 0 || since >= (hash == multiHash_ ? MULTI_REPEAT_MS : MULTI_INTERVAL_MS);
    if (!multiLogged_) return;
    multiMs_ = nowMs;
    multiHash_ = hash;
    multiLines_ = 0;
}

void VcdsListener::logMulti(const char *address, const uint8_t *data, uint8_t length) {
    // Only the continuations announced by the first frame of the same message are written.
    const uint8_t frameType = data[0] >> 4;
    if (frameType == 2) {
        if (multiFrames_ == 0) return;
        --multiFrames_;
    } else {
        const uint16_t total = static_cast<uint16_t>(((data[0] & 0x0F) << 8) | data[1]);
        multiFrames_ = frameType == 1 ? static_cast<uint16_t>(total / 7) : 0; // 6 bytes are already in the first frame
    }
    if (!multiLogged_ || multiLines_ >= MULTI_MAX_LINES) return;
    ++multiLines_;
    Line line;
    line.text("VCDS multi ").text(address).text(":").bytes(data, length < 8 ? length : 8);
    log_(line.c_str());
}

} // namespace obd
