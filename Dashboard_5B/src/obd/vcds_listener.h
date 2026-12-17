#pragma once

#include <stdint.h>

#include "budget.h"

/*
 * Learning mode: writes to the log what VCDS asks the engine ECU and what it answers.
 * It can only listen: nothing here knows how to transmit, so it can never disturb VCDS.
 * The seed and the key of service 27 never reach the log.
 * No Arduino dependency: tests/test_vcds_listener.cpp.
 */
namespace obd {

class VcdsListener {
public:
    using LogFunction = void (*)(const char *line);

    void setLog(LogFunction log) { log_ = log; }
    // At least 3 bytes for reply(), as ObdClient::onFrame() checks.
    void request(const uint8_t *data, uint8_t length, uint32_t nowMs); // 7E0
    void reply(const uint8_t *data, uint8_t length, uint32_t nowMs);   // 7E8

private:
    static constexpr uint8_t LEARN_COUNT = 40; // VCDS DIDs remembered
    static constexpr uint8_t EMPTY = 0xFF;     // length of a free place
    struct Learned { uint16_t did = 0; uint8_t length = EMPTY; uint8_t data[4] = {}; uint32_t loggedMs = 0; };

    void learnService(uint8_t service, const uint8_t *reply, uint8_t length, uint32_t nowMs);
    void learn(uint16_t did, uint8_t length, const uint8_t *data, uint32_t nowMs);
    void openMulti(const uint8_t *data, uint32_t nowMs);
    void logMulti(const char *address, const uint8_t *data, uint8_t length);

    LogFunction log_ = nullptr;
    Budget learnBudget_;
    Learned learned_[LEARN_COUNT];
    bool asked_ = false;        // VCDS is waiting for a reply to askedDid_
    uint16_t askedDid_ = 0;
    bool multiRequest_ = false; // the last VCDS request has several DIDs
    bool multiLogged_ = false;  // the current multi-frame exchange is written to the log
    uint8_t multiLines_ = 0;
    uint16_t multiFrames_ = 0;  // continuations expected from the current message
    uint32_t multiMs_ = 0;
    uint32_t multiHash_ = 0;
    uint8_t askedService_ = 0;  // 10, 27 or 2C requested by VCDS, no reply yet
    uint8_t askedSub_ = 0;
    uint32_t serviceHash_ = 0;  // the last result written
    uint32_t serviceMs_ = 0;
    bool testerPresentLogged_ = false;
    Budget serviceBudget_;
    Budget defineBudget_;
};

} // namespace obd
