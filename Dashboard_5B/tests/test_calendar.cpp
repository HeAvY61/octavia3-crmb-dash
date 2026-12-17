// PC test: g++ -std=c++17 -Wall -Wextra tests/test_calendar.cpp -o test_calendar
#include "../src/calendar.h"
#include <cstdio>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static CalendarTime at(uint16_t y, uint8_t m, uint8_t d, uint8_t h = 0, uint8_t min = 0, uint8_t s = 0) { return {y, m, d, h, min, s}; }
static bool same(const CalendarTime &a, const CalendarTime &b) {
    return a.year == b.year && a.month == b.month && a.day == b.day && a.hour == b.hour && a.minute == b.minute && a.second == b.second;
}

static_assert(secondsSince2000(CalendarTime{2000, 1, 1, 0, 0, 0}) == 0, "the first second");

static void months_and_leap_years() {
    const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    for (uint8_t m = 1; m <= 12; ++m) { CHECK(daysInMonth(2026, m) == days[m - 1]); CHECK(daysInMonth(2028, m) == days[m - 1] + (m == 2)); }
    CHECK(isLeapYear(2000)); CHECK(!isLeapYear(2100)); CHECK(!isLeapYear(2026));
    CHECK(daysInMonth(2026, 0) == 31); CHECK(daysInMonth(2026, 13) == 31); // a damaged month does not read past a table
}
// Each day of the century, there and back, with the weekday.
static void each_day_there_and_back() {
    uint32_t seconds = 0; uint8_t weekday = 6; bool good = true;
    for (uint16_t y = 2000; y < 2100; ++y) for (uint8_t m = 1; m <= 12; ++m) for (uint8_t d = 1; d <= daysInMonth(y, m); ++d) {
        const CalendarTime first = at(y, m, d), last = at(y, m, d, 23, 59, 59);
        good = good && secondsSince2000(first) == seconds && secondsSince2000(last) == seconds + 86399 && weekdayOf(last) == weekday;
        good = good && same(calendarTime(seconds), first) && same(calendarTime(seconds + 86399), last);
        seconds += 86400; weekday = static_cast<uint8_t>((weekday + 1) % 7);
    }
    CHECK(good); CHECK(seconds == 36525u * 86400u);
}
static void known_days() {
    CHECK(secondsSince2000(at(2026, 12, 16, 15, 39, 17)) == 850750757u); // 1797435557 in Unix time
    CHECK(weekdayOf(at(2026, 12, 16)) == 3); CHECK(weekdayOf(at(2028, 2, 29)) == 2);
}

int main() {
    months_and_leap_years(); each_day_there_and_back(); known_days();
    printf("calendar: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
