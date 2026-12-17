#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * V13: the date and time that the user is setting, with + and - or with the digits of a
 * keypad. Never before 2026 and always a day that exists.
 *
 * No Arduino dependency: tests/test_date_editor.cpp.
 */
enum class DateField : uint8_t { Day, Month, Year, Hour, Minute, Count };
constexpr uint8_t DATE_FIELD_COUNT = static_cast<uint8_t>(DateField::Count);

struct DateValue {
    uint16_t year = 2026;
    uint8_t month = 1, day = 1, hour = 0, minute = 0;
};

class DateEditor {
public:
    static constexpr uint16_t FIRST_YEAR = 2026, LAST_YEAR = 2099;

    // A year outside the limits is brought inside. Nothing counts as changed by the user.
    void set(const DateValue &value);
    // The clock goes on: what the user has not changed, the date or the time, goes with it.
    void follow(const DateValue &clock);
    bool dateChanged() const { return dateChanged_; }
    bool timeChanged() const { return timeChanged_; }
    const DateValue &value() const { return value_; }
    uint16_t get(DateField field) const;
    uint16_t lowest(DateField field) const;
    uint16_t highest(DateField field) const; // the day depends on the month and the year
    void step(DateField field, int direction); // goes round, except the year

    // The keypad
    void openKeypad(DateField field);
    DateField field() const { return field_; }
    void digit(uint8_t digit);
    void erase();
    const char *typed() const { return typed_; } // "202"
    bool accept(); // nothing typed: the number stays; false: outside the limits, and nothing is changed

private:
    void put(DateField field, uint16_t number);
    void change(DateField field, uint16_t number); // by the user
    DateValue value_;
    DateField field_ = DateField::Day;
    char typed_[5] = "";
    bool dateChanged_ = false, timeChanged_ = false;
};

// What the page starts from. A clock that is right wins. If not: the last time that the
// board has stored (trip, regenerations) or the day of this version, the later one.
// Seconds since 2000; 0 = not known.
uint32_t dateStartSeconds(bool clockTrusted, uint32_t clockSec, uint32_t storedSec, uint32_t versionSec);

// A button that is held: one step at once, the next after 0.5 s, then 5 each second.
class HoldRepeat {
public:
    static constexpr uint32_t FIRST_MS = 500, NEXT_MS = 200;
    bool update(bool pressed, uint32_t nowMs); // true = one step

private:
    bool pressed_ = false;
    uint32_t nextMs_ = 0;
};
