#pragma once

#include <stdint.h>

#include "../calendar.h"

/*
 * The time from the internet: from UTC to the time of the zone, with the summer time of the
 * European Union, and which time is believed. The zone is in src/config.h.
 * Header only, no Arduino dependency: tests/test_wifi_link.cpp.
 */
constexpr uint32_t UNIX_TO_2000 = 946684800UL; // seconds from 1970 to 2000
constexpr uint32_t CLOCK_YEARS_AHEAD = 10;

// The last Sunday of March or of October, at 01:00 UTC; seconds since 2000.
constexpr uint32_t lastSundayAtOne(uint16_t year, uint8_t month) {
    CalendarTime day;
    day.year = year;
    day.month = month;
    day.day = 31;
    day.hour = 1;
    return secondsSince2000(day) - weekdayOf(day) * 86400UL;
}

// utc and the result: seconds since 2000.
constexpr uint32_t localSeconds(uint32_t utc, int8_t zoneHours, bool summerTime) {
    const uint16_t year = calendarTime(utc).year;
    const bool summer = summerTime && utc >= lastSundayAtOne(year, 3) && utc < lastSundayAtOne(year, 10);
    return utc + static_cast<uint32_t>((zoneHours + (summer ? 1 : 0)) * 3600);
}

// built: the day of the program. A time before it, or much later, is a mistake or a trick.
constexpr bool believableTime(uint32_t seconds, uint32_t built) {
    return seconds >= built && seconds - built < CLOCK_YEARS_AHEAD * 366UL * 86400UL;
}

// Writing the clock of the board for a smaller difference would only move its seconds.
constexpr bool worthWriting(uint32_t clock, uint32_t fromNet) {
    return (clock > fromNet ? clock - fromNet : fromNet - clock) >= 2;
}
