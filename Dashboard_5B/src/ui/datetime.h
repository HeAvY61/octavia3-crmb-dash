#pragma once
// Data si ora (Date and time): + and -, or the digits of the keypad. Included once, from the sketch, in the order given there.

DateEditor date_editor;
lv_obj_t *clock_now = nullptr, *clock_note = nullptr;
lv_obj_t *date_values[DATE_FIELD_COUNT] = {};
const char *clock_message = ""; // English; under the clock
bool clock_message_bad = false;
constexpr HitArea CLOCK_SAVE_HIT = {312, 478, 711, 541};

enum class DatePart : uint8_t { Plus, Number, Minus };

HitArea date_area(uint8_t field, DatePart part) {
    const lv_coord_t x = static_cast<lv_coord_t>(32 + field * 196 + (field > 2 ? 16 : 0)); // the time is apart
    const lv_coord_t y = static_cast<lv_coord_t>(232 + static_cast<uint8_t>(part) * 80);
    return {x, y, static_cast<lv_coord_t>(x + 159), static_cast<lv_coord_t>(y + 73)};
}

const char *date_field_name(DateField field) {
    static const char *const names[DATE_FIELD_COUNT] = {TEXT("Day"), TEXT("Month"), TEXT("Year"), TEXT("Hour"), TEXT("Minute")};
    return tr(names[static_cast<uint8_t>(field)]);
}

// The date and the time of the board now, if they can be trusted.
bool trusted_clock(RtcDateTime &now) {
    uint32_t seconds = 0;
    if (!clock_is_trusted(current_log_time()) || !get_current_rtc_seconds(seconds)) return false;
    const CalendarTime time = calendarTime(seconds);
    now.year = time.year;
    now.month = time.month;
    now.day = time.day;
    now.hour = time.hour;
    now.minute = time.minute;
    now.second = time.second;
    return true;
}

void open_clock_page(uint8_t from) {
    if (from == PAGE_KEYPAD) return; // the number has just been typed
    LogTime built;
    const uint32_t versionSec = parseBuildDate(__DATE__, built) ? static_cast<uint32_t>(logTimeSeconds(built)) : 0;
    uint32_t storedSec = 0;
    for (const TripData &trip : journey_shown.trips) storedSec = max(storedSec, trip.lastSec);
    if (journey_shown.regens.count > 0) storedSec = max(storedSec, journey_shown.regens.records[0].endSec);
    const LogTime clock = current_log_time();
    const bool trusted = clock_is_trusted(clock);
    const uint32_t clockSec = trusted ? static_cast<uint32_t>(logTimeSeconds(clock)) : 0;
    const CalendarTime time = calendarTime(dateStartSeconds(trusted, clockSec, storedSec, versionSec));
    date_editor.set({time.year, time.month, time.day, time.hour, time.minute});
    clock_message = trusted ? TEXT("The clock runs") : TEXT("Started from the last known time");
    clock_message_bad = !trusted;
}

void refresh_clock_page(bool force) {
    (void)force;
    char text[16] = "--:--:--";
    uint32_t seconds = 0;
    if (get_current_rtc_seconds(seconds))
        snprintf(text, sizeof(text), "%02u:%02u:%02u", static_cast<unsigned>(seconds / 3600 % 24), static_cast<unsigned>(seconds / 60 % 60),
                 static_cast<unsigned>(seconds % 60));
    set_label(clock_now, text, palette_white);
    RtcDateTime clock;
    if (trusted_clock(clock)) date_editor.follow({clock.year, clock.month, clock.day, clock.hour, clock.minute});
    set_label(clock_note, tr(clock_message), clock_message_bad ? value_color(ValueColor::Yellow) : lv_color_hex(COLOR_CAPTION), true);
    for (uint8_t i = 0; i < DATE_FIELD_COUNT; ++i) {
        const DateField field = static_cast<DateField>(i);
        snprintf(text, sizeof(text), field == DateField::Year ? "%u" : "%02u", date_editor.get(field));
        set_label(date_values[i], text, palette_white);
    }
}

void make_clock_page(lv_obj_t *page) {
    clock_now = make_label(page, "--:--:--", &style_ui_card, 0, 0);
    lv_obj_align(clock_now, LV_ALIGN_TOP_MID, 0, 82);
    clock_note = make_label(page, "", &style_ui_caption, 0, 0);
    lv_obj_align(clock_note, LV_ALIGN_TOP_MID, 0, 150);
    for (uint8_t i = 0; i < DATE_FIELD_COUNT; ++i) {
        const HitArea plus = date_area(i, DatePart::Plus);
        lv_obj_align(make_label(page, date_field_name(static_cast<DateField>(i)), &style_ui_caption, 0, 0),
                     LV_ALIGN_TOP_MID, plus.x1 + 80 - 512, 196);
        make_button(page, LV_SYMBOL_PLUS, &style_ui_text, plus);
        lv_obj_t *number = make_box(page, &style_ui_tile, date_area(i, DatePart::Number));
        date_values[i] = make_label(number, "", &style_ui_value, 0, 0);
        lv_obj_center(date_values[i]);
        make_button(page, LV_SYMBOL_MINUS, &style_ui_text, date_area(i, DatePart::Minus));
    }
    set_box_color(make_button(page, tr("Save the time"), &style_ui_text, CLOCK_SAVE_HIT), lv_color_hex(COLOR_ON));
}

void save_clock() {
    const DateValue &value = date_editor.value();
    RtcDateTime time;
    const bool running = trusted_clock(time); // a time that was not changed keeps its seconds
    if (running && !date_editor.dateChanged() && !date_editor.timeChanged()) {
        clock_message_bad = false; // writing it again would lose the part of the second
        clock_message = TEXT("The time is saved");
        return;
    }
    time.year = value.year;
    time.month = value.month;
    time.day = value.day;
    if (!running || date_editor.timeChanged()) {
        time.hour = value.hour;
        time.minute = value.minute;
        time.second = 0;
    }
    clock_message_bad = !rtcManager.setDateTime(time);
    clock_message = clock_message_bad ? TEXT("The clock of the board does not answer") : TEXT("The time is saved");
    if (clock_message_bad) return;
    sync_rtc_clock(time);
    date_editor.set({time.year, time.month, time.day, time.hour, time.minute});
    rtc_check_restart = true;
    capture_rtc_set = true;
    refresh_current_page_footer();
}

void tap_clock_page(const lv_point_t &point) {
    if (hit(CLOCK_SAVE_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        save_clock();
        refresh_clock_page(true);
        return;
    }
    for (uint8_t i = 0; i < DATE_FIELD_COUNT; ++i) {
        if (!hit(date_area(i, DatePart::Number), point)) continue;
        buzzer_feedback_on_page_navigation();
        date_editor.openKeypad(static_cast<DateField>(i));
        open_page(PAGE_KEYPAD);
        return;
    }
}

// + and -: one step at once, more while they are held.
bool press_clock_page(const lv_point_t &start, const lv_point_t &point, bool pressed) {
    (void)point;
    static HoldRepeat hold;
    for (uint8_t i = 0; i < DATE_FIELD_COUNT; ++i) {
        const bool plus = hit(date_area(i, DatePart::Plus), start);
        if (!plus && !hit(date_area(i, DatePart::Minus), start)) continue;
        if (hold.update(pressed, millis())) {
            date_editor.step(static_cast<DateField>(i), plus ? 1 : -1);
            refresh_clock_page(true);
        }
        return true;
    }
    return false;
}

// ---- The keypad
constexpr HitArea KEYPAD_CANCEL_HIT = {60, 424, 239, 525};
constexpr HitArea KEYPAD_OK_HIT = {260, 424, 439, 525};
constexpr uint8_t KEYPAD_ERASE = 9, KEYPAD_KEYS = 11; // 1...9, erase, 0
lv_obj_t *keypad_number = nullptr, *keypad_note = nullptr;
bool keypad_refused = false;

HitArea key_area(uint8_t i) { return grid_area(i, 3, 500, 84, 156, 104, 12); }

void open_keypad_page(uint8_t from) {
    (void)from;
    keypad_refused = false;
}

void refresh_keypad_page(bool force) {
    (void)force;
    const DateField field = date_editor.field();
    char text[48];
    const bool typed = date_editor.typed()[0] != 0;
    if (typed) snprintf(text, sizeof(text), "%s", date_editor.typed());
    else snprintf(text, sizeof(text), "%u", date_editor.get(field)); // grey: what it is now
    set_label(keypad_number, text, typed ? palette_white : lv_palette_main(LV_PALETTE_GREY));
    snprintf(text, sizeof(text), tr("Between %u and %u"), date_editor.lowest(field), date_editor.highest(field));
    set_label(keypad_note, text, keypad_refused ? value_color(ValueColor::Red) : lv_color_hex(COLOR_CAPTION));
}

void make_keypad_page(lv_obj_t *page) {
    lv_obj_t *box = make_box(page, &style_ui_tile, 60, 96, 380, 120);
    lv_obj_set_style_border_color(box, palette_amber, 0);
    keypad_number = make_label(box, "", &style_ui_card, 0, 0);
    lv_obj_center(keypad_number);
    make_label(page, tr("Touch the digits, then OK"), &style_ui_item, 60, 240);
    keypad_note = make_label(page, "", &style_ui_item, 60, 284);
    static const char *const digits[KEYPAD_KEYS] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0"};
    for (uint8_t i = 0; i < KEYPAD_KEYS; ++i) {
        if (i == KEYPAD_ERASE) make_button(page, LV_SYMBOL_BACKSPACE, &style_ui_word, key_area(i));
        else make_button(page, digits[i], &style_ui_word, key_area(i));
    }
    make_button(page, tr("Cancel"), &style_ui_item, KEYPAD_CANCEL_HIT);
    set_box_color(make_button(page, "OK", &style_ui_text, KEYPAD_OK_HIT), lv_color_hex(COLOR_ON));
}

void tap_keypad_page(const lv_point_t &point) {
    int8_t key = -1;
    for (uint8_t i = 0; i < KEYPAD_KEYS; ++i)
        if (hit(key_area(i), point)) key = static_cast<int8_t>(i);
    const bool ok = hit(KEYPAD_OK_HIT, point), cancel = hit(KEYPAD_CANCEL_HIT, point);
    if (key < 0 && !ok && !cancel) return;
    buzzer_feedback_on_page_navigation();
    if (key == KEYPAD_ERASE) date_editor.erase();
    else if (key >= 0) date_editor.digit(static_cast<uint8_t>((key + 1) % 11)); // the last key is 0
    if (cancel || (ok && date_editor.accept())) {
        go_back();
        return;
    }
    keypad_refused = ok;
    refresh_keypad_page(true);
}

const char *keypad_page_title() { return date_field_name(date_editor.field()); }
