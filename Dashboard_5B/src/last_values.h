#pragma once

#include <stddef.h>
#include <stdint.h>

#include "obd_client.h"

/*
 * V13.4: the last real values, shown while the ECU is silent and kept in flash for the next
 * start. Only those that still mean something later: temperatures, battery, filter, errors.
 * The rpm, the speed, the load, the turbo and the DPF pressure are never kept: an old one
 * could be taken for the present one.
 *
 * No Arduino dependency: tests/test_last_values.cpp.
 */
struct LastValuesData { // stored as bytes: without padding, and each change means a new VERSION
    static constexpr uint8_t VERSION = 1;
    static constexpr uint8_t SIGNALS = static_cast<uint8_t>(ObdSignal::Count);
    uint8_t version = VERSION;
    uint8_t count = SIGNALS; // another list of signals: the positions no longer match
    uint16_t reserved = 0;
    uint32_t known = 0;      // one bit for each signal, then one for the outside temperature
    uint32_t clockSec = 0;   // when they were read; 0: the clock was not trusted
    float values[SIGNALS] = {};
    float ambientC = 0;
};
static_assert(LastValuesData::SIGNALS < 32, "The bits of \"known\" are not enough");

class LastValues {
public:
    static bool keeps(ObdSignal signal);
    static bool valid(const LastValuesData &data);

    // In this time the ECU is asked for everything at least once.
    static constexpr uint32_t ROUND_MS = 60000;

    // What the ECU says now. A reading without a value changes nothing.
    void note(ObdSignal signal, const ObdReading &reading, uint32_t nowMs);
    void noteAmbient(float celsius, uint32_t nowMs);
    // After the notes, each second while the ECU answers: they become the last values, with this
    // date. There is one date for all, so only values of the last ROUND_MS are taken, and those of
    // an earlier drive stay together until everything could be read again.
    void keep(uint32_t nowMs, uint32_t clockSec);

    bool empty() const { return data_.known == 0; }
    ObdReading at(ObdSignal signal) const;
    bool ambient(float &celsius) const;
    uint32_t clockSec() const { return data_.clockSec; }

    const LastValuesData &data() const { return data_; }
    bool restore(const LastValuesData &data); // false: not good, nothing changes

private:
    void seen(uint8_t index, float value, uint32_t nowMs);
    LastValuesData data_;
    float now_[LastValuesData::SIGNALS + 1] = {}; // the last one is the outside temperature
    uint32_t atMs_[LastValuesData::SIGNALS + 1] = {};
    uint32_t seen_ = 0;      // bits as in LastValuesData::known
    bool started_ = false;   // keep() was called, last at keptMs_
    bool earlier_ = false;   // data_ is from before this drive, which began at startMs_
    uint32_t keptMs_ = 0, startMs_ = 0;
};
