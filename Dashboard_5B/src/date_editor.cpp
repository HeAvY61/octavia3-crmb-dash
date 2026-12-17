#include "date_editor.h"

#include "calendar.h"

#include <string.h>

uint16_t DateEditor::get(DateField field) const {
    switch (field) {
        case DateField::Day: return value_.day;
        case DateField::Month: return value_.month;
        case DateField::Year: return value_.year;
        case DateField::Hour: return value_.hour;
        default: return value_.minute;
    }
}

uint16_t DateEditor::lowest(DateField field) const {
    return field == DateField::Year ? FIRST_YEAR : field == DateField::Day || field == DateField::Month ? 1 : 0;
}

uint16_t DateEditor::highest(DateField field) const {
    switch (field) {
        case DateField::Day: return daysInMonth(value_.year, value_.month);
        case DateField::Month: return 12;
        case DateField::Year: return LAST_YEAR;
        case DateField::Hour: return 23;
        default: return 59;
    }
}

// Brings the number inside its limits; the day follows the month and the year.
void DateEditor::put(DateField field, uint16_t number) {
    if (number < lowest(field)) number = lowest(field);
    if (number > highest(field)) number = highest(field);
    switch (field) {
        case DateField::Day: value_.day = static_cast<uint8_t>(number); break;
        case DateField::Month: value_.month = static_cast<uint8_t>(number); break;
        case DateField::Year: value_.year = number; break;
        case DateField::Hour: value_.hour = static_cast<uint8_t>(number); break;
        default: value_.minute = static_cast<uint8_t>(number); break;
    }
    const uint8_t days = daysInMonth(value_.year, value_.month);
    if (value_.day > days) value_.day = days;
}

void DateEditor::change(DateField field, uint16_t number) {
    (field == DateField::Hour || field == DateField::Minute ? timeChanged_ : dateChanged_) = true;
    put(field, number);
}

void DateEditor::set(const DateValue &value) {
    dateChanged_ = timeChanged_ = false;
    follow(value);
}

void DateEditor::follow(const DateValue &clock) {
    if (!dateChanged_) {
        put(DateField::Year, clock.year);
        put(DateField::Month, clock.month);
        put(DateField::Day, clock.day);
    }
    if (!timeChanged_) {
        put(DateField::Hour, clock.hour);
        put(DateField::Minute, clock.minute);
    }
}

void DateEditor::step(DateField field, int direction) {
    const int low = lowest(field), high = highest(field);
    int next = get(field) + (direction > 0 ? 1 : -1);
    if (field != DateField::Year) next = next > high ? low : next < low ? high : next;
    else if (next < low) next = low;
    change(field, static_cast<uint16_t>(next));
}

void DateEditor::openKeypad(DateField field) {
    field_ = field;
    typed_[0] = 0;
}

void DateEditor::digit(uint8_t digit) {
    const size_t length = strlen(typed_), room = field_ == DateField::Year ? 4 : 2;
    if (digit > 9 || length >= room) return;
    typed_[length] = static_cast<char>('0' + digit);
    typed_[length + 1] = 0;
}

void DateEditor::erase() {
    const size_t length = strlen(typed_);
    if (length > 0) typed_[length - 1] = 0;
}

bool DateEditor::accept() {
    if (typed_[0] == 0) return true;
    uint16_t number = 0;
    for (const char *c = typed_; *c != 0; ++c) number = static_cast<uint16_t>(number * 10 + (*c - '0'));
    if (number < lowest(field_) || number > highest(field_)) return false;
    change(field_, number);
    return true;
}

uint32_t dateStartSeconds(bool clockTrusted, uint32_t clockSec, uint32_t storedSec, uint32_t versionSec) {
    if (clockTrusted && clockSec != 0) return clockSec;
    return storedSec > versionSec ? storedSec : versionSec;
}

bool HoldRepeat::update(bool pressed, uint32_t nowMs) {
    const bool first = pressed && !pressed_;
    pressed_ = pressed;
    if (first) {
        nextMs_ = nowMs + FIRST_MS;
        return true;
    }
    if (!pressed || static_cast<int32_t>(nowMs - nextMs_) < 0) return false;
    nextMs_ = nowMs - nextMs_ < NEXT_MS ? nextMs_ + NEXT_MS : nowMs + NEXT_MS; // no burst after a pause
    return true;
}
