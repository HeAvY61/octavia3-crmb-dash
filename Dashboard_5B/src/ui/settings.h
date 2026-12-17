#pragma once
// The Setari (Settings) page and the buzzer. Included once, from the sketch, in the order given there.

void buzzer_feedback_on_page_navigation() {
#if DASH_BUZZER_OUTPUT_INSTALLED
    if (!buzzer_enabled || active_board == nullptr) return;
    auto expander = active_board->getIO_Expander()->getBase();
    if (expander != nullptr && expander->digitalWrite(BUZZER_CH422G_OUTPUT, 1)) {
        buzzer_pulse_started_ms = millis();
        buzzer_pulse_active = true;
    }
#endif
}

void stop_buzzer() {
    if (!buzzer_pulse_active || active_board == nullptr) return;
    active_board->getIO_Expander()->getBase()->digitalWrite(BUZZER_CH422G_OUTPUT, 0);
    buzzer_pulse_active = false;
}

void buzzer_pulse_timer_cb(lv_timer_t *timer) {
    (void)timer;
    if (static_cast<uint32_t>(millis() - buzzer_pulse_started_ms) >= 40U) stop_buzzer();
}

// ---- Two controls that are only drawn: the touches come to tap_settings_page().
class SwitchView {
public:
    void make(lv_obj_t *parent, lv_coord_t x, lv_coord_t y) {
        track_ = make_box(parent, &style_ui_band, x, y, 92, 52);
        lv_obj_set_style_radius(track_, 26, 0);
        knob_ = make_box(track_, &style_ui_band, 0, 6, 40, 40);
        lv_obj_set_style_radius(knob_, 20, 0);
        lv_obj_set_style_bg_color(knob_, palette_white, 0);
    }
    void show(bool on) {
        set_box_color(track_, lv_color_hex(on ? COLOR_ON : 0x455A64));
        lv_obj_set_x(knob_, on ? 46 : 6);
    }

private:
    lv_obj_t *track_ = nullptr, *knob_ = nullptr;
};

// One of two, side by side.
class ChoiceView {
public:
    static constexpr lv_coord_t WIDTH = 300;
    void make(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, const char *first, const char *second) {
        lv_obj_t *track = make_box(parent, &style_ui_button, x, y, WIDTH, 52);
        lv_obj_set_style_radius(track, 26, 0);
        const char *const names[2] = {first, second};
        for (uint8_t i = 0; i < 2; ++i) {
            halves_[i] = make_box(track, &style_ui_band, i * 147, 0, 147, 46);
            lv_obj_set_style_radius(halves_[i], 23, 0);
            lv_obj_center(make_label(halves_[i], names[i], &style_ui_item, 0, 0));
        }
    }
    void show(uint8_t which) {
        for (uint8_t i = 0; i < 2; ++i) set_box_color(halves_[i], lv_color_hex(i == which ? COLOR_ON : COLOR_BUTTON));
    }

private:
    lv_obj_t *halves_[2] = {};
};

// ---- The page. The touch areas have 70 px or more; the drawn rows leave a gap between them.
constexpr HitArea SETTINGS_TILES[3] = {{12, 76, 343, 185}, {344, 76, 679, 185}, {680, 76, 1011, 185}};
constexpr uint8_t SETTINGS_TILE_PAGES[3] = {PAGE_PLACES, PAGE_BOARD, PAGE_CLOCK};
constexpr lv_coord_t CHOICE_X = 700, CHOICE_MIDDLE = CHOICE_X + ChoiceView::WIDTH / 2; // both choices
constexpr bool BUZZER_FITTED = DASH_BUZZER_OUTPUT_INSTALLED != 0; // without it there is no row for the sound
constexpr HitArea CONNECTION_HIT = {12, 187, BUZZER_FITTED ? 315 : 511, 256};
constexpr HitArea SOUND_HIT = {316, 187, CHOICE_X - 21, 256};
constexpr HitArea LANGUAGE_HIT = {CHOICE_X - 20, 187, 1011, 256}; // not the word beside it
constexpr HitArea SESSION_HIT = {12, 257, 511, 326};
constexpr HitArea DEMO_HIT = {512, 257, 1011, 326};
constexpr HitArea SHOT_ROW_HIT = {12, 327, 1011, 396};
constexpr HitArea LIGHT_MODE_HIT = {CHOICE_X - 20, 399, 1011, 468};
constexpr HitArea LIGHT_SLIDER_HIT = {12, 470, 860, 543};
constexpr lv_coord_t SLIDER_X = 40, SLIDER_W = 760;

lv_obj_t *demo_button = nullptr, *demo_note = nullptr;
lv_obj_t *settings_clock_note = nullptr, *settings_connection_note = nullptr, *light_note = nullptr, *light_value = nullptr, *light_knob = nullptr;
PartBar light_bar;
SwitchView sound_switch, session_switch, shot_switch;
ChoiceView language_choice, light_choice;

void refresh_settings_page(bool force) {
    (void)force;
    char text[32] = "--";
    uint32_t seconds = 0;
    if (get_current_rtc_seconds(seconds)) {
        const CalendarTime now = calendarTime(seconds);
        snprintf(text, sizeof(text), "%02u.%02u.%04u %02u:%02u", now.day, now.month, now.year, now.hour, now.minute);
    }
    set_label(settings_clock_note, text, lv_color_hex(COLOR_CAPTION));
    if (BUZZER_FITTED) sound_switch.show(buzzer_enabled);
    set_label(settings_connection_note, net_joined() ? tr("connected") : net_shown.on ? tr("On") : tr("Off"), lv_color_hex(COLOR_CAPTION), true);
    session_switch.show(extended_session_enabled);
    if (DASH_SD_LOG) shot_switch.show(shot_button_enabled);
    const bool demoPossible = tour_possible();
    set_label(demo_note, demoPossible ? tr("1 minute") : tr("only without the car"), lv_color_hex(COLOR_CAPTION), true);
    set_visible(demo_button, demoPossible);
    language_choice.show(currentLanguage() == Language::Ro ? 0 : 1);
    light_choice.show(brightness.automatic ? 1 : 0);
    const bool byClock = light_night_share < 0.0f;
    const char *note = !brightness.automatic ? "" :
                       byClock && !light_moment().trusted ? tr("day: the clock is not set") :
                       night_now() ? (byClock ? tr("night, by the clock") : tr("night, by the light sensor")) :
                                     (byClock ? tr("day, by the clock") : tr("day, by the light sensor"));
    set_label(light_note, note, lv_color_hex(COLOR_CAPTION), true);
    const uint8_t level = edited_brightness();
    snprintf(text, sizeof(text), "%u%%", level);
    set_label(light_value, text, palette_amber);
    light_bar.show(level / 100.0f, palette_amber);
    lv_obj_set_x(light_knob, SLIDER_X - 12 + level * SLIDER_W / 100 - 24);
}

// ---- The language. The texts that are already on the pages change where they are.
void translate_labels(lv_obj_t *parent) {
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(parent); ++i) {
        lv_obj_t *child = lv_obj_get_child(parent, i);
        if (lv_obj_check_type(child, &lv_label_class)) {
            const char *text = translateShown(lv_label_get_text(child));
            if (text != nullptr) lv_label_set_text_static(child, text);
        }
        translate_labels(child);
    }
}

void change_language(Language language) {
    if (language == currentLanguage()) return;
    setLanguage(language);
    if (settings_preferences_ready) settings_preferences.putUChar("lang", static_cast<uint8_t>(language));
    translate_labels(lv_scr_act());
    refresh_page_values(true);
    refresh_header();
    refresh_current_page_footer();
}

void set_shot_button(bool enabled) {
    shot_button_enabled = enabled;
    shot_button_used_ms = millis();
    refresh_shot_button();
}

void tap_settings_page(const lv_point_t &point) {
    for (uint8_t i = 0; i < 3; ++i) {
        if (!hit(SETTINGS_TILES[i], point)) continue;
        buzzer_feedback_on_page_navigation();
        open_page(SETTINGS_TILE_PAGES[i]);
        return;
    }
    if (hit(CONNECTION_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        open_page(PAGE_CONNECTION);
        return;
    }
    const bool second = point.x >= CHOICE_MIDDLE;
    if (BUZZER_FITTED && hit(SOUND_HIT, point)) {
        buzzer_enabled = !buzzer_enabled;
        if (settings_preferences_ready) settings_preferences.putBool("buzzer", buzzer_enabled);
        if (!buzzer_enabled) stop_buzzer();
    } else if (hit(LANGUAGE_HIT, point)) {
        change_language(second ? Language::En : Language::Ro);
    } else if (hit(SESSION_HIT, point)) { // the frames are sent from loop(); only the wish changes here
        extended_session_enabled = !extended_session_enabled;
        obdClient.setExtendedSession(extended_session_enabled);
        if (settings_preferences_ready) settings_preferences.putBool("session", extended_session_enabled);
    } else if (hit(DEMO_HIT, point)) {
        if (!tour_possible()) return;
        start_tour(); // the pages change from update_data_mode()
    } else if (DASH_SD_LOG && hit(SHOT_ROW_HIT, point)) {
        set_shot_button(!shot_button_enabled);
    } else if (hit(LIGHT_MODE_HIT, point)) {
        brightness.automatic = second;
        apply_brightness(wanted_brightness());
        save_brightness();
    } else {
        return;
    }
    buzzer_feedback_on_page_navigation();
    refresh_settings_page(true);
}

// The slider follows the finger; the level is stored when the finger is lifted. With the wire
// the light follows too; without it the whole screen is drawn again, so it waits for the finger.
bool press_settings_page(const lv_point_t &start, const lv_point_t &point, bool pressed) {
    if (!hit(LIGHT_SLIDER_HIT, start)) return false;
    edited_brightness() = brightnessLimit((point.x - SLIDER_X) * 100 / SLIDER_W);
    const bool settled = brightness_drag.update(edited_brightness(), pressed, millis());
    if (settled || BACKLIGHT_PIN >= 0) apply_brightness(edited_brightness()); // at dusk the timer mixes it again with the other one
    if (!pressed) save_brightness();
    refresh_settings_page(true);
    return true;
}

void make_settings_page(lv_obj_t *page) {
    const char *const names[3] = {tr("Main page"), tr("Board load"), tr("Date and time")};
    const char *const notes[3] = {tr("choose the values"), tr("work, memory"), ""};
    const lv_img_dsc_t *const icons[3] = {&icon_gauge_48, &icon_board_48, &icon_clock_48};
    for (uint8_t i = 0; i < 3; ++i) {
        lv_obj_t *tile = make_box(page, &style_ui_button, 12 + i * 336, 78, 328, 104);
        set_box_color(tile, lv_color_hex(COLOR_TILE));
        make_icon(tile, *icons[i], 13, 25);
        make_label(tile, names[i], &style_ui_item, 75, 17);
        lv_obj_t *note = make_label(tile, notes[i], &style_ui_small, 75, 56);
        if (i == 2) settings_clock_note = note;
    }
    if (BUZZER_FITTED) {
        lv_obj_t *sound = make_box(page, &style_ui_band, 320, 190, 364, 64);
        make_label(sound, tr("Touch sound"), &style_ui_item, 16, 18);
        sound_switch.make(sound, 264, 6);
    }
    lv_obj_t *connection = make_box(page, &style_ui_button, CONNECTION_HIT.x1, 190, BUZZER_FITTED ? 300 : 496, 64);
    set_box_color(connection, lv_color_hex(COLOR_TILE));
    make_label(connection, "Wi-Fi", &style_ui_item, 17, 15);
    settings_connection_note = make_label(connection, "", &style_ui_small, 117, 18);
    const lv_coord_t languageX = BUZZER_FITTED ? CHOICE_X - 8 : 516;
    lv_obj_t *language = make_box(page, &style_ui_band, languageX, 190, 1012 - languageX, 64);
    if (!BUZZER_FITTED) make_label(language, tr("Language"), &style_ui_item, 20, 18); // beside the sound there is room only for the choice
    language_choice.make(language, CHOICE_X - languageX, 6, "Romana", "English");
    lv_obj_t *session = make_box(page, &style_ui_band, 12, 260, 496, 64);
    make_label(session, tr("Extended session"), &style_ui_item, 20, 18);
    session_switch.make(session, 388, 6);
    lv_obj_t *demo = make_box(page, &style_ui_band, 516, 260, 496, 64);
    make_label(demo, "Demo", &style_ui_item, 20, 18);
    demo_note = make_label(demo, "", &style_ui_small, 120, 21);
    demo_button = make_button(demo, tr("Begin"), &style_ui_item, 274, 6, 210, 52);
    lv_obj_set_style_radius(demo_button, 26, 0);
    if (DASH_SD_LOG) {
        lv_obj_t *shot = make_box(page, &style_ui_band, 12, 330, 1000, 64);
        make_label(shot, tr("Button for a picture of the screen"), &style_ui_item, 20, 18);
        make_right_label(shot, tr("stops by itself after 10 minutes"), &style_ui_small, 870, 21);
        shot_switch.make(shot, 892, 6);
    }
    lv_obj_t *light = make_box(page, &style_ui_band, 12, 400, 1000, 143);
    make_icon(light, icon_light_44, 18, 14, 0xFFB74D);
    make_label(light, tr("Brightness"), &style_ui_item, 76, 22);
    light_note = make_label(light, "", &style_ui_small, 270, 26);
    light_choice.make(light, CHOICE_X - 12, 10, "Manual", "Auto");
    light_bar.make(light, SLIDER_X - 12, 96, SLIDER_W, 20);
    light_knob = make_box(light, &style_ui_band, 0, 82, 48, 48);
    lv_obj_set_style_radius(light_knob, 24, 0);
    lv_obj_set_style_bg_color(light_knob, palette_white, 0);
    light_value = make_right_label(light, "", &style_ui_word, 984, 78);
}
