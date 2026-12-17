#pragma once

#include <Arduino.h>

struct RtcDateTime {
    uint16_t year = 0;
    uint8_t month = 0;
    uint8_t day = 0;
    uint8_t weekday = 0;
    uint8_t hour = 0;
    uint8_t minute = 0;
    uint8_t second = 0;
    bool oscillatorStopped = false;
};

class RtcManager {
public:
    /**
     * Detects the PCF85063 and reads its state.
     *
     * allowInitialization must be true only on a start caused by power-on. On RESET
     * it does not rewrite the date or time; it can only clear the STOP or EXT_TEST
     * bit if the RTC was left stopped by accident after an incomplete write.
     */
    bool begin(bool allowInitialization);

    /** Reads the date and time without changing the RTC registers. */
    bool read(RtcDateTime &dateTime);

    /** Writes the date/time only on an explicit user command; true only if reading back confirms it. */
    bool setDateTime(const RtcDateTime &dateTime);

    /** Returns the last valid value read, without a new I2C transaction. */
    bool getLastDateTime(RtcDateTime &dateTime) const;

    bool isAvailable() const { return available_; }
    bool wasInitialized() const { return initialized_; }
    bool wasClockResumed() const { return clockResumed_; }

private:
    bool readRegisters(uint8_t firstRegister, uint8_t *data, size_t length);
    bool writeRegisters(uint8_t firstRegister, const uint8_t *data, size_t length);
    bool setFromBuildTime();

    bool available_ = false;
    bool initialized_ = false;
    bool clockResumed_ = false;
    bool hasLastDateTime_ = false;
    RtcDateTime lastDateTime_{};
};

extern RtcManager rtcManager;
