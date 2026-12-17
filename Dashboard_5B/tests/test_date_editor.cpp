// PC test: g++ -std=c++17 -Wall -Wextra tests/test_date_editor.cpp src/date_editor.cpp -o test_date
#include "../src/date_editor.h"
#include <cstdio>
#include <cstring>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static DateValue date(int y, int mo, int d, int h = 10, int mi = 3) { DateValue v; v.year = y; v.month = mo; v.day = d; v.hour = h; v.minute = mi; return v; }
static void type(DateEditor &e, DateField f, const char *digits) { e.openKeypad(f); for (const char *c = digits; *c; ++c) e.digit(*c - '0'); }

static void steps_go_round_but_not_the_year() {
    DateEditor e; e.set(date(2026, 12, 31, 23, 59));
    e.step(DateField::Minute, 1); CHECK(e.get(DateField::Minute) == 0); CHECK(e.get(DateField::Hour) == 23);
    e.step(DateField::Minute, -1); CHECK(e.get(DateField::Minute) == 59); e.step(DateField::Hour, 1); CHECK(e.get(DateField::Hour) == 0);
    e.step(DateField::Day, 1); CHECK(e.get(DateField::Day) == 1); e.step(DateField::Day, -1); CHECK(e.get(DateField::Day) == 31);
    e.step(DateField::Month, 1); CHECK(e.get(DateField::Month) == 1);
    e.step(DateField::Year, -1); CHECK(e.get(DateField::Year) == 2026); e.set(date(2099, 1, 1)); e.step(DateField::Year, 1); CHECK(e.get(DateField::Year) == 2099);
}
static void the_day_always_exists() {
    DateEditor e; e.set(date(2026, 1, 31)); e.step(DateField::Month, 1); CHECK(e.value().day == 28); CHECK(e.highest(DateField::Day) == 28);
    e.set(date(2028, 1, 31)); e.step(DateField::Month, 1); CHECK(e.value().day == 29); e.step(DateField::Year, 1); CHECK(e.value().day == 28);
    e.set(date(2027, 2, 31)); CHECK(e.value().day == 28);
}
static void an_old_year_is_brought_inside() {
    DateEditor e; e.set(date(2000, 5, 6)); CHECK(e.value().year == 2026 && e.value().month == 5 && e.value().day == 6); e.set(date(2150, 0, 0, 30, 77));
    CHECK(e.value().year == 2099 && e.value().month == 1 && e.value().day == 1 && e.value().hour == 23 && e.value().minute == 59);
}
static void the_keypad() {
    DateEditor e; e.set(date(2026, 12, 15)); type(e, DateField::Year, "2031"); CHECK(strcmp(e.typed(), "2031") == 0); CHECK(e.value().year == 2026); CHECK(e.accept()); CHECK(e.value().year == 2031);
    type(e, DateField::Year, "19"); CHECK(!e.accept()); CHECK(e.value().year == 2031); type(e, DateField::Year, "2025"); CHECK(!e.accept());
    type(e, DateField::Minute, "7"); CHECK(e.accept()); CHECK(e.value().minute == 7); type(e, DateField::Hour, "24"); CHECK(!e.accept()); type(e, DateField::Hour, "00"); CHECK(e.accept()); CHECK(e.value().hour == 0);
    e.openKeypad(DateField::Hour); CHECK(e.typed()[0] == 0); CHECK(e.accept()); CHECK(e.value().hour == 0); // nothing typed: what is there stays
}
static void digits_and_erase() {
    DateEditor e; type(e, DateField::Day, "123"); CHECK(strcmp(e.typed(), "12") == 0); e.erase(); CHECK(strcmp(e.typed(), "1") == 0); e.erase(); e.erase(); CHECK(e.typed()[0] == 0);
    type(e, DateField::Year, "20265"); CHECK(strcmp(e.typed(), "2026") == 0); e.digit(12); CHECK(strcmp(e.typed(), "2026") == 0);
}
static void day_typed_for_a_short_month() { DateEditor e; e.set(date(2026, 2, 1)); type(e, DateField::Day, "30"); CHECK(!e.accept()); type(e, DateField::Month, "3"); CHECK(e.accept()); type(e, DateField::Day, "30"); CHECK(e.accept()); CHECK(e.value().day == 30); }
// V13.6: the boxes go with the clock, until the user changes the date or the time.
static void it_follows_the_clock() {
    DateEditor e; e.set(date(2026, 12, 16, 23, 58)); e.follow(date(2026, 12, 17, 0, 1)); CHECK(e.value().day == 17 && e.value().hour == 0 && e.value().minute == 1); CHECK(!e.dateChanged() && !e.timeChanged());
    e.step(DateField::Day, 1); CHECK(e.dateChanged() && !e.timeChanged()); e.follow(date(2026, 12, 17, 0, 5)); CHECK(e.value().day == 18 && e.value().minute == 5); // only the date is his
    type(e, DateField::Minute, "40"); CHECK(!e.timeChanged()); CHECK(e.accept()); CHECK(e.timeChanged()); e.follow(date(2026, 12, 17, 0, 6)); CHECK(e.value().day == 18 && e.value().hour == 0 && e.value().minute == 40);
    e.set(date(2026, 12, 18, 0, 40)); CHECK(!e.dateChanged() && !e.timeChanged()); e.follow(date(2026, 12, 18, 0, 41)); CHECK(e.value().minute == 41); // saved: it goes on
    e.openKeypad(DateField::Hour); CHECK(e.accept()); type(e, DateField::Hour, "99"); CHECK(!e.accept()); CHECK(!e.timeChanged()); // looked at, or refused
    e.step(DateField::Hour, 1); e.follow(date(2026, 12, 19, 5, 5)); CHECK(e.value().day == 19 && e.value().hour == 1 && e.value().minute == 41);
    DateEditor f; f.set(date(2026, 12, 31, 10, 0)); f.step(DateField::Month, 1); f.follow(date(2027, 1, 1, 0, 0)); CHECK(f.value().year == 2026 && f.value().month == 1 && f.value().day == 31);
}
static void where_it_starts() {
    CHECK(dateStartSeconds(true, 500, 900, 700) == 500); CHECK(dateStartSeconds(false, 500, 900, 700) == 900); CHECK(dateStartSeconds(false, 5000, 600, 700) == 700); CHECK(dateStartSeconds(false, 0, 0, 700) == 700);
    CHECK(dateStartSeconds(true, 0, 900, 700) == 900);
}
static void a_held_button() {
    HoldRepeat h; int steps = 0; uint32_t t = 0xFFFFFF00u; CHECK(!h.update(false, t)); CHECK(h.update(true, t));
    for (int ms = 10; ms < 500; ms += 10) steps += h.update(true, t + ms);
    CHECK(steps == 0);
    for (int ms = 500; ms < 1500; ms += 10) steps += h.update(true, t + ms);
    CHECK(steps == 5);
    CHECK(!h.update(false, t + 1500)); CHECK(h.update(true, t + 1510));
    HoldRepeat late; late.update(true, 0); CHECK(late.update(true, 5000)); CHECK(!late.update(true, 5010)); // no burst after a pause
}
int main() {
    steps_go_round_but_not_the_year(); the_day_always_exists(); an_old_year_is_brought_inside(); the_keypad(); digits_and_erase(); day_typed_for_a_short_month(); it_follows_the_clock(); where_it_starts(); a_held_button();
    printf("test_date_editor: %d checks, %d failures\n", checks, failures); return failures != 0;
}
