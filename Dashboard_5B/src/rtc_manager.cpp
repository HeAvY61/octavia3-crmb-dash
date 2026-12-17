#include "rtc_manager.h"

#include "calendar.h"

#include <driver/i2c.h>

namespace {

constexpr i2c_port_t RTC_I2C_PORT = I2C_NUM_0;
constexpr uint8_t RTC_I2C_ADDRESS = 0x51;
constexpr uint8_t RTC_REGISTER_CONTROL_1 = 0x00;
constexpr uint8_t RTC_REGISTER_SECONDS = 0x04;
constexpr uint8_t RTC_CONTROL_1_STOP = 0x20;
// EXT_TEST disconnects the oscillator from the counters: the time reads back as
// valid but never advances. Found set (Control_1 = 0x88) on the board, 15.12.2026.
constexpr uint8_t RTC_CONTROL_1_EXT_TEST = 0x80;
constexpr uint8_t RTC_CONTROL_1_HALTED = RTC_CONTROL_1_STOP | RTC_CONTROL_1_EXT_TEST;
constexpr uint8_t RTC_CONTROL_1_12_HOUR = 0x02;
constexpr uint8_t RTC_SECONDS_OS = 0x80;
constexpr TickType_t RTC_I2C_TIMEOUT = pdMS_TO_TICKS(50);

uint8_t bcdToBinary(uint8_t value)
{
    return static_cast<uint8_t>(((value >> 4) * 10) + (value & 0x0F));
}

uint8_t binaryToBcd(uint8_t value)
{
    return static_cast<uint8_t>(((value / 10) << 4) | (value % 10));
}

bool isDateTimeValid(const RtcDateTime &value)
{
    if (value.year < 2000 || value.year > 2099 || value.month < 1 || value.month > 12 ||
        value.day < 1 || value.hour > 23 || value.minute > 59 || value.second > 59 ||
        value.weekday > 6) {
        return false;
    }

    return value.day <= daysInMonth(value.year, value.month);
}

uint8_t calculateWeekday(const RtcDateTime &value)
{
    return weekdayOf({value.year, value.month, value.day});
}

uint8_t buildMonth(const char *date)
{
    static const char monthNames[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    for (uint8_t month = 0; month < 12; ++month) {
        if (date[0] == monthNames[month * 3] && date[1] == monthNames[month * 3 + 1] &&
            date[2] == monthNames[month * 3 + 2]) {
            return month + 1;
        }
    }
    return 1;
}

RtcDateTime getBuildDateTime()
{
    const char *date = __DATE__;
    const char *time = __TIME__;

    RtcDateTime value;
    value.year = static_cast<uint16_t>((date[7] - '0') * 1000 + (date[8] - '0') * 100 +
                                       (date[9] - '0') * 10 + (date[10] - '0'));
    value.month = buildMonth(date);
    value.day = static_cast<uint8_t>((date[4] == ' ' ? 0 : date[4] - '0') * 10 + date[5] - '0');
    value.hour = static_cast<uint8_t>((time[0] - '0') * 10 + time[1] - '0');
    value.minute = static_cast<uint8_t>((time[3] - '0') * 10 + time[4] - '0');
    value.second = static_cast<uint8_t>((time[6] - '0') * 10 + time[7] - '0');
    value.weekday = calculateWeekday(value);
    return value;
}

} // namespace

RtcManager rtcManager;

bool RtcManager::readRegisters(uint8_t firstRegister, uint8_t *data, size_t length)
{
    if (data == nullptr || length == 0) {
        return false;
    }

    return i2c_master_write_read_device(
               RTC_I2C_PORT,
               RTC_I2C_ADDRESS,
               &firstRegister,
               1,
               data,
               length,
               RTC_I2C_TIMEOUT) == ESP_OK;
}

bool RtcManager::writeRegisters(uint8_t firstRegister, const uint8_t *data, size_t length)
{
    if (data == nullptr || length == 0 || length > 8) {
        return false;
    }

    uint8_t buffer[9];
    buffer[0] = firstRegister;
    memcpy(&buffer[1], data, length);
    return i2c_master_write_to_device(
               RTC_I2C_PORT,
               RTC_I2C_ADDRESS,
               buffer,
               length + 1,
               RTC_I2C_TIMEOUT) == ESP_OK;
}

bool RtcManager::read(RtcDateTime &dateTime)
{
    // CONTROL_1 (0x00) and the time registers (0x04..0x0A) are read in a
    // single transaction. This avoids two consecutive I2C commands on the
    // bus shared with the GT911 and gives a coherent capture of the time.
    uint8_t registerBlock[11] = {};
    if (!readRegisters(RTC_REGISTER_CONTROL_1, registerBlock, sizeof(registerBlock))) {
        return false;
    }
    const uint8_t control1 = registerBlock[0];
    const uint8_t *registers = &registerBlock[RTC_REGISTER_SECONDS - RTC_REGISTER_CONTROL_1];

    // The PCF85063 can hold a perfectly valid date while the STOP bit keeps
    // the oscillator off. Either condition means the time is not advancing.
    dateTime.oscillatorStopped = ((registers[0] & RTC_SECONDS_OS) != 0) ||
                                 ((control1 & RTC_CONTROL_1_HALTED) != 0);
    dateTime.second = bcdToBinary(registers[0] & 0x7F);
    dateTime.minute = bcdToBinary(registers[1] & 0x7F);

    if ((control1 & RTC_CONTROL_1_12_HOUR) != 0) {
        const bool isPm = (registers[2] & 0x20) != 0;
        uint8_t hour = bcdToBinary(registers[2] & 0x1F);
        if (hour == 12) {
            hour = 0;
        }
        dateTime.hour = static_cast<uint8_t>(hour + (isPm ? 12 : 0));
    } else {
        dateTime.hour = bcdToBinary(registers[2] & 0x3F);
    }

    dateTime.day = bcdToBinary(registers[3] & 0x3F);
    dateTime.weekday = registers[4] & 0x07;
    dateTime.month = bcdToBinary(registers[5] & 0x1F);
    dateTime.year = static_cast<uint16_t>(2000 + bcdToBinary(registers[6]));

    const bool valid = !dateTime.oscillatorStopped && isDateTimeValid(dateTime);
    if (valid) {
        lastDateTime_ = dateTime;
        hasLastDateTime_ = true;
    }
    return valid;
}

bool RtcManager::getLastDateTime(RtcDateTime &dateTime) const
{
    if (!hasLastDateTime_) {
        return false;
    }
    dateTime = lastDateTime_;
    return true;
}

bool RtcManager::setFromBuildTime()
{
    const RtcDateTime value = getBuildDateTime();
    uint8_t control1 = 0;
    if (!readRegisters(RTC_REGISTER_CONTROL_1, &control1, 1)) {
        return false;
    }

    const uint8_t stoppedControl = static_cast<uint8_t>((control1 | RTC_CONTROL_1_STOP) &
                                                         ~(RTC_CONTROL_1_12_HOUR | RTC_CONTROL_1_EXT_TEST));
    if (!writeRegisters(RTC_REGISTER_CONTROL_1, &stoppedControl, 1)) {
        return false;
    }

    const uint8_t registers[7] = {
        binaryToBcd(value.second),
        binaryToBcd(value.minute),
        binaryToBcd(value.hour),
        binaryToBcd(value.day),
        value.weekday,
        binaryToBcd(value.month),
        binaryToBcd(static_cast<uint8_t>(value.year - 2000)),
    };

    if (!writeRegisters(RTC_REGISTER_SECONDS, registers, sizeof(registers))) {
        return false;
    }

    const uint8_t runningControl = static_cast<uint8_t>(stoppedControl & ~RTC_CONTROL_1_STOP);
    return writeRegisters(RTC_REGISTER_CONTROL_1, &runningControl, 1);
}

bool RtcManager::setDateTime(const RtcDateTime &dateTime)
{
    RtcDateTime value = dateTime;
    value.weekday = 0;
    value.oscillatorStopped = false;
    if (!available_ || !isDateTimeValid(value)) {
        return false;
    }
    value.weekday = calculateWeekday(value);

    uint8_t control1 = 0;
    if (!readRegisters(RTC_REGISTER_CONTROL_1, &control1, 1)) return false;
    const uint8_t stoppedControl = static_cast<uint8_t>((control1 | RTC_CONTROL_1_STOP) &
                                                         ~(RTC_CONTROL_1_12_HOUR | RTC_CONTROL_1_EXT_TEST));
    if (!writeRegisters(RTC_REGISTER_CONTROL_1, &stoppedControl, 1)) return false;
    const uint8_t registers[7] = {
        binaryToBcd(value.second), binaryToBcd(value.minute), binaryToBcd(value.hour),
        binaryToBcd(value.day), value.weekday, binaryToBcd(value.month),
        binaryToBcd(static_cast<uint8_t>(value.year - 2000))
    };
    const bool written = writeRegisters(RTC_REGISTER_SECONDS, registers, sizeof(registers));
    // Restart the oscillator even if writing the time failed.
    const uint8_t runningControl = static_cast<uint8_t>(stoppedControl & ~RTC_CONTROL_1_STOP);
    if (!writeRegisters(RTC_REGISTER_CONTROL_1, &runningControl, 1) || !written) return false;
    // Read back what the chip really holds; one second may have passed meanwhile.
    RtcDateTime verified;
    return read(verified) && verified.year == value.year && verified.month == value.month &&
           verified.day == value.day && verified.hour == value.hour && verified.minute == value.minute &&
           (verified.second == value.second || verified.second == value.second + 1);
}

bool RtcManager::begin(bool allowInitialization)
{
    initialized_ = false;
    clockResumed_ = false;
    hasLastDateTime_ = false;

    uint8_t control1 = 0;
    available_ = readRegisters(RTC_REGISTER_CONTROL_1, &control1, 1);
    if (!available_) {
        return false;
    }

    // Safe repair, also after RESET: only STOP and EXT_TEST are cleared,
    // without changing the second, minute, hour or date registers. This
    // state can remain after a power loss during setFromBuildTime().
    if ((control1 & RTC_CONTROL_1_HALTED) != 0) {
        const uint8_t runningControl = static_cast<uint8_t>(control1 & ~RTC_CONTROL_1_HALTED);
        if (!writeRegisters(RTC_REGISTER_CONTROL_1, &runningControl, 1)) {
            return false;
        }
        clockResumed_ = true;
    }

    RtcDateTime current;
    const bool currentTimeValid = read(current);
    bool timeValid = currentTimeValid;
    if (!timeValid && allowInitialization) {
        initialized_ = setFromBuildTime();
        if (!initialized_) {
            return false;
        }
        timeValid = read(current);
    }

    return timeValid;
}
