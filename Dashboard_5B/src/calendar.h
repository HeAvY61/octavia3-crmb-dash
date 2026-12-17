#pragma once

#include <stdint.h>

/*
 * V13.5: the calendar in one place, for the clock, the log and the page Date and time.
 * The board counts seconds since 2000-01-01 00:00:00, a Saturday. Header only, without
 * Arduino: tests/test_calendar.cpp.
 */
struct CalendarTime {
    uint16_t year = 2000;
    uint8_t month = 1, day = 1, hour = 0, minute = 0, second = 0;
};

constexpr bool isLeapYear(uint16_t year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }

constexpr uint8_t daysInMonth(uint16_t year, uint8_t month) {
    if (month == 2) return isLeapYear(year) ? 29 : 28;
    return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
}

constexpr uint32_t secondsSince2000(const CalendarTime &time) {
    uint32_t days = time.day - 1U;
    for (uint16_t year = 2000; year < time.year; ++year) days += isLeapYear(year) ? 366 : 365;
    for (uint8_t month = 1; month < time.month; ++month) days += daysInMonth(time.year, month);
    return days * 86400U + time.hour * 3600U + time.minute * 60U + time.second;
}

constexpr CalendarTime calendarTime(uint32_t seconds) {
    CalendarTime time;
    uint32_t days = seconds / 86400U;
    time.hour = static_cast<uint8_t>(seconds / 3600U % 24U);
    time.minute = static_cast<uint8_t>(seconds / 60U % 60U);
    time.second = static_cast<uint8_t>(seconds % 60U);
    for (uint32_t length = 366; days >= length; length = isLeapYear(time.year) ? 366 : 365) {
        days -= length;
        ++time.year;
    }
    while (days >= daysInMonth(time.year, time.month)) days -= daysInMonth(time.year, time.month++);
    time.day = static_cast<uint8_t>(days + 1);
    return time;
}

// 0 = Sunday ... 6 = Saturday, as the PCF85063 keeps it.
constexpr uint8_t weekdayOf(const CalendarTime &time) {
    return static_cast<uint8_t>((secondsSince2000(time) / 86400U + 6U) % 7U);
}
