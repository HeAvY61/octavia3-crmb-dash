#pragma once
// The Trip, Istoric trip-uri (Trip history) and Regenerari pages. Included once, from the sketch, in the order given there.
// They always show what the board has counted, also without the ECU and in the DEMO tour.

// "15.12 16:49"; "--" if the clock was not trusted then.
void format_moment(char *out, size_t size, uint32_t seconds) {
    if (seconds == 0) {
        snprintf(out, size, "--");
        return;
    }
    const CalendarTime time = calendarTime(seconds);
    snprintf(out, size, "%02u.%02u %02u:%02u", time.day, time.month, time.hour, time.minute);
}

// "1h05", as on the main page.
void format_hours(char *out, size_t size, uint32_t seconds) {
    snprintf(out, size, "%luh%02lu", static_cast<unsigned long>(seconds / 3600), static_cast<unsigned long>(seconds / 60 % 60));
}

void format_fuel(char *out, size_t size, bool known, bool upperLimit, float value) {
    if (known) snprintf(out, size, "%s%.1f", upperLimit ? "<" : "", static_cast<double>(value));
    else snprintf(out, size, "--");
}

// ---- Trip: the one that runs now, A and B
constexpr HitArea TRIP_TABS[TripHistory::TRIPS] = {{12, 74, 339, 143}, {348, 74, 675, 143}, {684, 74, 1011, 143}};
constexpr HitArea TRIP_HISTORY_HIT = {12, 458, 507, 541};
constexpr HitArea TRIP_RESET_HIT = {516, 458, 1011, 541};
constexpr uint32_t TRIP_RESET_ARM_MS = 4000;
uint8_t trip_shown = 0;
bool trip_reset_armed = false; // the first touch asks, the second one resets
uint32_t trip_reset_armed_ms = 0;
lv_obj_t *trip_tabs[TripHistory::TRIPS] = {};
NumberCell trip_fuel_now, trip_fuel_average, trip_distance, trip_speed, trip_time;
lv_obj_t *trip_start = nullptr, *trip_reset_text = nullptr;

void refresh_trip_page(bool force) {
    (void)force;
    if (trip_reset_armed && static_cast<uint32_t>(millis() - trip_reset_armed_ms) >= TRIP_RESET_ARM_MS) trip_reset_armed = false;
    const JourneyView &view = journey_shown;
    const TripData &trip = view.trips[trip_shown];
    for (uint8_t i = 0; i < TripHistory::TRIPS; ++i) set_chosen(trip_tabs[i], i == trip_shown);

    char text[40];
    format_fuel(text, sizeof(text), view.hasFuelNow, view.fuelNowLimit, view.fuelNow);
    trip_fuel_now.show(text, palette_amber);
    trip_fuel_now.setUnit(view.fuelPerHour && view.hasFuelNow ? "l/h" : "l/100 km");
    float average = 0;
    bool upperLimit = false;
    const bool known = TripMeter::consumption(trip, average, upperLimit);
    format_fuel(text, sizeof(text), known, upperLimit, average);
    trip_fuel_average.show(text);
    snprintf(text, sizeof(text), "%.1f", trip.distanceM / 1000.0);
    trip_distance.show(text);
    if (trip.runningS < 60) snprintf(text, sizeof(text), "--");
    else snprintf(text, sizeof(text), "%.0f", static_cast<double>(TripMeter::averageKmh(trip)));
    trip_speed.show(text);
    format_hours(text, sizeof(text), trip.runningS);
    trip_time.show(text);

    char moment[16];
    format_moment(moment, sizeof(moment), trip.startSec);
    snprintf(text, sizeof(text), tr("Start: %s"), moment);
    set_label(trip_start, text, palette_white);
    const char *const resets[TripHistory::TRIPS] = {tr("New trip"), tr("Reset A"), tr("Reset B")};
    set_label(trip_reset_text, trip_reset_armed ? tr("Sure? Touch again") : resets[trip_shown], palette_white, true);
}

void open_trip_page(uint8_t from) {
    (void)from;
    trip_reset_armed = false;
}

void make_trip_page(lv_obj_t *page) {
    const char *const names[TripHistory::TRIPS] = {tr("Now"), "Trip A", "Trip B"};
    for (uint8_t i = 0; i < TripHistory::TRIPS; ++i) {
        HitArea area = TRIP_TABS[i];
        area.y1 += 4;
        area.y2 -= 5;
        trip_tabs[i] = make_box(page, &style_ui_tile, area);
        lv_obj_center(make_label(trip_tabs[i], names[i], &style_ui_item, 0, 0));
    }
    trip_fuel_now.make(page, {12, 146, 507, 279}, tr("Fuel now"), "l/100 km", &style_ui_number);
    trip_fuel_average.make(page, {516, 146, 1011, 279}, tr("Fuel average"), "l/100 km", &style_ui_number);
    trip_distance.make(page, {12, 288, 339, 403}, tr("Distance"), "km", &style_ui_value);
    trip_speed.make(page, {348, 288, 675, 403}, tr("Average speed"), "km/h", &style_ui_value);
    trip_time.make(page, {684, 288, 1011, 403}, tr("Time with the engine on"), "", &style_ui_value);
    trip_start = make_label(page, "", &style_ui_item, 32, 414);
    lv_obj_align(make_label(page, tr("fuel: estimated from air and lambda"), &style_ui_small, 0, 0), LV_ALIGN_TOP_RIGHT, -32, 418);
    make_button(page, tr("Trip history"), &style_ui_text, TRIP_HISTORY_HIT);
    lv_obj_t *reset = make_button(page, "", &style_ui_text, TRIP_RESET_HIT);
    set_box_color(reset, lv_color_hex(COLOR_CHOSEN));
    trip_reset_text = button_text(reset);
}

void tap_trip_page(const lv_point_t &point) {
    for (uint8_t i = 0; i < TripHistory::TRIPS; ++i) {
        if (!hit(TRIP_TABS[i], point)) continue;
        buzzer_feedback_on_page_navigation();
        trip_shown = i;
        trip_reset_armed = false;
        refresh_trip_page(true);
        return;
    }
    if (hit(TRIP_HISTORY_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        open_page(PAGE_TRIP_HISTORY);
    } else if (hit(TRIP_RESET_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        if (trip_reset_armed) trip_resets_requested.fetch_or(static_cast<uint8_t>(1U << trip_shown)); // done in loop()
        trip_reset_armed = !trip_reset_armed;
        trip_reset_armed_ms = millis();
        refresh_trip_page(true);
    }
}

// ---- A table of which each column is one label: a row for each entry.
constexpr lv_coord_t TABLE_Y = 80, TABLE_FIRST_Y = 124, TABLE_ROW = 50;

template <size_t COLUMNS, size_t SIZE> class TableText {
public:
    TableText() { for (auto &column : text_) column[0] = 0; }
    void add(uint8_t column, const char *cell) {
        char *text = text_[column];
        const size_t used = strlen(text);
        snprintf(text + used, SIZE - used, "%s%s", used == 0 ? "" : "\n", cell);
    }
    const char *column(uint8_t column) const { return text_[column]; }

private:
    char text_[COLUMNS][SIZE];
};

void make_table_columns(lv_obj_t *page, const char *const *names, const lv_coord_t *x, lv_obj_t **columns, uint8_t count, lv_coord_t row = TABLE_ROW) {
    for (uint8_t i = 0; i < count; ++i) {
        make_label(page, names[i], &style_ui_caption, x[i], TABLE_Y);
        columns[i] = make_label(page, "", &style_ui_caption, x[i], TABLE_FIRST_Y);
        lv_obj_set_style_text_line_space(columns[i], row - lv_font_get_line_height(&lv_font_montserrat_24), 0);
    }
}

// ---- The trips that have ended
constexpr uint8_t HISTORY_COLUMNS = 6;
lv_obj_t *history_columns[HISTORY_COLUMNS] = {};
lv_obj_t *history_empty = nullptr;

void refresh_trip_history_page(bool force) {
    (void)force;
    const TripHistoryData &history = journey_shown.history;
    static const char *const names[TripHistory::TRIPS] = {TEXT("Now"), "A", "B"};
    TableText<HISTORY_COLUMNS, 160> table;
    for (uint32_t i = 0; i < history.count; ++i) {
        const TripData &trip = history.trips[i];
        char cell[24];
        table.add(0, history.which[i] == 0 ? tr(names[0]) : names[history.which[i]]);
        format_moment(cell, sizeof(cell), trip.startSec);
        table.add(1, cell);
        snprintf(cell, sizeof(cell), "%.1f km", trip.distanceM / 1000.0);
        table.add(2, cell);
        format_hours(cell, sizeof(cell), trip.runningS);
        table.add(3, cell);
        snprintf(cell, sizeof(cell), "%.0f km/h", static_cast<double>(TripMeter::averageKmh(trip)));
        table.add(4, cell);
        float fuel = 0;
        bool upperLimit = false;
        const bool known = TripMeter::consumption(trip, fuel, upperLimit);
        format_fuel(cell, sizeof(cell), known, upperLimit, fuel);
        table.add(5, cell);
    }
    for (uint8_t i = 0; i < HISTORY_COLUMNS; ++i) set_label(history_columns[i], table.column(i), palette_white);
    set_visible(history_empty, history.count == 0);
}

void make_trip_history_page(lv_obj_t *page) {
    const char *const names[HISTORY_COLUMNS] = {"Trip", tr("Start"), tr("Distance"), tr("Duration"), tr("Average"), "l/100 km"};
    static const lv_coord_t x[HISTORY_COLUMNS] = {30, 130, 320, 500, 650, 840};
    make_table_columns(page, names, x, history_columns, HISTORY_COLUMNS);
    history_empty = make_centered_label(page, tr("The trips that have ended come here, from 0.5 km up"), &style_ui_text, 0);
}

// ---- Regenerations
void refresh_regen_page(bool force) {
    (void)force;
    const JourneyView &view = journey_shown;
    TableText<REGEN_COLUMN_COUNT, 160> table;
    for (uint32_t i = 0; i < view.regens.count; ++i) {
        const RegenRecord &record = view.regens.records[i];
        char cell[DURATION_SIZE];
        format_moment(cell, sizeof(cell), record.startSec);
        table.add(0, cell);
        formatDuration(cell, sizeof(cell), record.durationS);
        table.add(1, cell);
        snprintf(cell, sizeof(cell), "%.1f km", record.distanceM / 1000.0);
        table.add(2, cell);
        if (record.sootStart == RegenRecord::NO_VALUE) snprintf(cell, sizeof(cell), "--");
        else snprintf(cell, sizeof(cell), "%.1f > %.1f", record.sootStart / 10.0, record.sootEnd / 10.0);
        table.add(3, cell);
        if (record.hottestC == RegenRecord::NO_VALUE) snprintf(cell, sizeof(cell), "--");
        else snprintf(cell, sizeof(cell), "%d C", record.hottestC);
        table.add(4, cell);
        table.add(5, tr(regenResultName(record.result)));
    }
    for (uint8_t i = 0; i < REGEN_COLUMN_COUNT; ++i) set_label(regen_columns[i], table.column(i), palette_white);

    char text[128];
    if (view.regens.count == 0) snprintf(text, sizeof(text), tr("The board has not seen a regeneration yet"));
    else if (view.regens.records[0].result == RegenResult::Running) snprintf(text, sizeof(text), tr("Regeneration running. Do not stop the engine if possible"));
    else {
        char distance[24] = "--", time[DURATION_SIZE] = "--";
        if (view.sinceM != RegenRecord::UNKNOWN) snprintf(distance, sizeof(distance), "%.1f km", view.sinceM / 1000.0);
        if (view.sinceS != RegenRecord::UNKNOWN) formatDuration(time, sizeof(time), view.sinceS);
        snprintf(text, sizeof(text), tr("Since the last one seen by the board: %s, %s"), distance, time);
    }
    set_label(regen_summary, text, palette_white);

    float lowest = 0, highest = 0;
    text[0] = '\0';
    if (RegenHistory::sootAtStart(view.regens, lowest, highest)) {
        char started[24];
        if (highest - lowest < 0.05f) snprintf(started, sizeof(started), "%.1f", static_cast<double>(highest));
        else snprintf(started, sizeof(started), "%.1f-%.1f", static_cast<double>(lowest), static_cast<double>(highest));
        const ObdReading &now = value_source.at(ObdSignal::SootMeasured);
        if (mode_is(DataMode::Live) && now.state == ObdState::Value) snprintf(text, sizeof(text), tr("They started at %s g; now %.1f g"), started, static_cast<double>(now.value));
        else snprintf(text, sizeof(text), tr("They started at %s g"), started);
    }
    set_label(regen_soot, text, palette_white);
}

void make_regen_page(lv_obj_t *page) {
    const char *const names[REGEN_COLUMN_COUNT] = {tr("Start"), tr("Duration"), tr("Distance"), tr("Soot g"), "Max C", tr("End")};
    static const lv_coord_t columnX[REGEN_COLUMN_COUNT] = {24, 200, 376, 510, 688, 800};
    make_table_columns(page, names, columnX, regen_columns, REGEN_COLUMN_COUNT, 45); // two lines stay under eight rows
    regen_summary = make_centered_label(page, "", &style_ui_item, 195);
    regen_soot = make_centered_label(page, "", &style_ui_item, 230);
}
