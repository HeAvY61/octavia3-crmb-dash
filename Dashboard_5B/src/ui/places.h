#pragma once
// What the main page shows: its eight places and the list of values. Included once, from the sketch, in the order given there.

ValueTile place_tiles[SlotData::SLOTS];
uint8_t place_chosen = 0; // the one that the list changes
constexpr HitArea PLACES_RESET_HIT = {352, 470, 671, 541};

HitArea place_area(uint8_t i) {
    const lv_coord_t x = i < 4 ? 12 : 692, y = static_cast<lv_coord_t>(112 + (i % 4) * 108);
    return {x, y, static_cast<lv_coord_t>(x + 319), static_cast<lv_coord_t>(y + 99)};
}

void store_places() {
    if (settings_preferences_ready) settings_preferences.putBytes("slots", &main_page_places.data(), sizeof(SlotData));
}

void restore_places() {
    SlotData data;
    if (read_stored("slots", &data, sizeof(data))) main_page_places.restore(data);
}

void refresh_places_page(bool force) {
    (void)force;
    for (uint8_t i = 0; i < SlotData::SLOTS; ++i) {
        const ValueId value = main_page_places.at(i); // the chosen one, also while regenerating
        place_tiles[i].show(value, value_source);
        if (value == ValueId::None) set_label(place_tiles[i].title(), tr("Nothing"), lv_color_hex(COLOR_CAPTION), true);
    }
}

void make_places_page(lv_obj_t *page) {
    lv_obj_align(make_label(page, tr("Touch a place to choose what it shows"), &style_ui_caption, 0, 0), LV_ALIGN_TOP_MID, 0, 76);
    for (uint8_t i = 0; i < SlotData::SLOTS; ++i) {
        lv_obj_t *box = make_box(page, &style_ui_tile, place_area(i));
        place_tiles[i].make(box, 18, 6, &style_ui_value, 38);
        lv_obj_align(make_label(box, LV_SYMBOL_RIGHT, &style_ui_item, 0, 0), LV_ALIGN_RIGHT_MID, -14, 0);
    }
    // Where the gauge is.
    lv_obj_t *gauge = make_box(page, &style_ui_band, 382, 170, 260, 260);
    lv_obj_set_style_radius(gauge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(gauge, 6, 0);
    lv_obj_set_style_border_color(gauge, lv_color_hex(COLOR_LINE), 0);
    make_centered_label(gauge, "rpm\nkm/h", &style_ui_caption, 0);
    make_button(page, tr("Restore the defaults"), &style_ui_item, PLACES_RESET_HIT);
}

void tap_places_page(const lv_point_t &point) {
    if (hit(PLACES_RESET_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        main_page_places.reset();
        store_places();
        refresh_places_page(true);
        return;
    }
    for (uint8_t i = 0; i < SlotData::SLOTS; ++i) {
        if (!hit(place_area(i), point)) continue;
        buzzer_feedback_on_page_navigation();
        place_chosen = i;
        open_page(PAGE_VALUES);
        return;
    }
}

// ---- The list. "Nothing" is the last one.
constexpr uint8_t VALUE_CHOICES = sizeof(CHOICE_VALUES) / sizeof(CHOICE_VALUES[0]) + 1;
static_assert(VALUE_CHOICES <= 20, "The list has room for 20");
lv_obj_t *value_choices[VALUE_CHOICES] = {};

HitArea choice_area(uint8_t i) { return grid_area(i, 4, 12, 80, 244, 84, 8); }
ValueId choice_value(uint8_t i) { return i + 1 < VALUE_CHOICES ? CHOICE_VALUES[i] : ValueId::None; }

void refresh_values_page(bool force) {
    (void)force;
    for (uint8_t i = 0; i < VALUE_CHOICES; ++i) set_chosen(value_choices[i], choice_value(i) == main_page_places.at(place_chosen));
}

void make_values_page(lv_obj_t *page) {
    for (uint8_t i = 0; i < VALUE_CHOICES; ++i) {
        value_choices[i] = make_box(page, &style_ui_tile, choice_area(i));
        lv_obj_center(make_label(value_choices[i], tr(valueInfo(choice_value(i)).name), &style_ui_item, 0, 0));
    }
}

void tap_values_page(const lv_point_t &point) {
    for (uint8_t i = 0; i < VALUE_CHOICES; ++i) {
        if (!hit(choice_area(i), point)) continue;
        buzzer_feedback_on_page_navigation();
        main_page_places.choose(place_chosen, choice_value(i));
        store_places();
        go_back();
        return;
    }
}

// "Left, place 4"
const char *values_page_title() {
    static char text[32]; // only in the LVGL task
    snprintf(text, sizeof(text), place_chosen < 4 ? tr("Left, place %u") : tr("Right, place %u"), static_cast<unsigned>(place_chosen % 4 + 1));
    return text;
}
