#pragma once
// The header and the footer. Included once, from the sketch, in the order given there.

void make_header_and_footer(lv_obj_t *root) {
    header_bar = make_box(root, &style_ui_band, 0, 0, 1024, HEADER_H);
    lv_obj_set_style_radius(header_bar, 0, 0);
    lv_obj_set_style_bg_color(header_bar, lv_color_hex(COLOR_HEADER), 0);
    header_title = make_label(header_bar, "", &style_ui_text, 0, 0);
    lv_obj_align(header_title, LV_ALIGN_CENTER, 0, 0);
    header_left = make_button(header_bar, "", &style_ui_text, 7, 5, 187, 58);
    header_right = make_button(header_bar, "", &style_ui_text, 829, 5, 187, 58);
    static const lv_img_dsc_t *const icons[TELLTALE_COUNT] = {
        &icon_engine_52, &icon_dpf_52, &icon_regen_52, &icon_water_52, &icon_egt_52, &icon_battery_52, &icon_card_52
    };
    for (uint8_t i = 0; i < TELLTALE_COUNT; ++i) header_lights[i] = make_icon(header_bar, *icons[i], 30 + i * LIGHT_STEP, 8, COLOR_LINE);

    header_flame = make_icon(header_bar, icon_regen_52, FLAME_HIT.x1 + 26, 8, 0x42A5F5);

    footer_can_label = lv_label_create(root);
    lv_label_set_text(footer_can_label, "");
    lv_obj_add_style(footer_can_label, &style_ui_text, 0);
    lv_obj_align(footer_can_label, LV_ALIGN_BOTTOM_LEFT, 18, -12);
    footer_clock_label = lv_label_create(root);
    lv_label_set_text(footer_clock_label, "--:--:--");
    lv_obj_add_style(footer_clock_label, &style_ui_text, 0);
    lv_obj_align(footer_clock_label, LV_ALIGN_BOTTOM_RIGHT, -18, -12);

    message_bar = make_box(root, &style_ui_band, MESSAGE_HIT);
    lv_obj_set_style_radius(message_bar, 0, 0);
    message_text = make_label(message_bar, "", &style_ui_text, 0, 0);
    lv_obj_center(message_text);
    lv_obj_add_flag(message_bar, LV_OBJ_FLAG_HIDDEN);
}

// The picture button is never on a page with private texts. V13.9: next to the message of the
// main page, not hidden by it: the message is shortened and the button takes its right end.
void refresh_shot_button() {
    const bool shown = shot_button_enabled && pictures_allowed();
    const bool message = shown && !lv_obj_has_flag(message_bar, LV_OBJ_FLAG_HIDDEN);
    if (message != shot_button_by_message || lv_obj_get_width(message_bar) != (message ? SHOT_MESSAGE_HIT.x1 : MESSAGE_HIT.x2 + 1)) {
        shot_button_by_message = message;
        lv_obj_set_width(message_bar, message ? SHOT_MESSAGE_HIT.x1 : MESSAGE_HIT.x2 + 1);
        lv_obj_set_pos(shot_button, shot_hit().x1 + 4, shot_hit().y1 + 4);
    }
    set_visible(shot_button, shown);
}

// The title and the buttons of the visible page; on the main page the warning lights are in
// place of the title. In the DEMO tour the title says where the values are invented.
void refresh_header() {
    const uint8_t page = current_page_index;
    const bool dash = page == PAGE_DASH, menu = menu_on_the_left(page);
    set_visible(header_title, !dash);
    set_visible(header_left, !dash && !screen_is_held());
    set_visible(header_right, !screen_is_held());
    for (lv_obj_t *light : header_lights) set_visible(light, dash);
    set_visible(dash ? header_flame : message_bar, false);
    refresh_shot_button();

    const bool demo = mode_is(DataMode::Tour) && (page_info(page).flags & ECU_VALUES) != 0;
    const bool silent = page == PAGE_LISTEN && listenMode.state() == ListenState::Listening;
    char text[64];
    snprintf(text, sizeof(text), "%s%s", page_title(page), demo ? tr("  -  DEMO VALUES") : silent ? tr("  -  SENDS NOTHING") : "");
    set_label(header_title, text, demo ? value_color(ValueColor::Yellow) : palette_white);
    snprintf(text, sizeof(text), "%s  %s", menu ? LV_SYMBOL_LIST : LV_SYMBOL_LEFT, menu ? tr("Menu") : tr("Back"));
    set_label(button_text(header_left), text, palette_white);
    snprintf(text, sizeof(text), "%s  %s", dash ? LV_SYMBOL_LIST : LV_SYMBOL_HOME, dash ? tr("Menu") : tr("Home"));
    set_label(button_text(header_right), text, palette_white);
}

// Where the shown values come from; the main page also says the version while they are live.
lv_color_t format_footer_state(char *text, size_t size) {
    const bool told = current_page_index != PAGE_CONNECTION && update_offered(); // no page opens by itself
    // What the board does or does not do on the bus is more important.
    if (told && !mode_is(DataMode::Listening) && !mode_is(DataMode::Tour) && !obdClient.otherTesterActive(millis())) {
        snprintf(text, size, "%s", tr("New version: Connection"));
        return palette_amber;
    }
    const char *version = current_page_index == PAGE_DASH ? FIRMWARE_VERSION : "";
    const char *space = version[0] == 0 ? "" : "  ";
    switch (data_mode.mode()) {
        case DataMode::Listening: snprintf(text, size, "%s", tr("LISTENING")); return lv_color_hex(0xFF5252);
        case DataMode::Live: snprintf(text, size, "%s%sCAN: LIVE", version, space); return lv_palette_lighten(LV_PALETTE_GREEN, 1);
        case DataMode::Waiting: snprintf(text, size, "%s%sCAN: WAITING", version, space); return lv_palette_lighten(LV_PALETTE_GREY, 1);
        case DataMode::Tour: snprintf(text, size, tr("DEMO %u/%u: touch to stop"), demo_tour.number(), DemoTour::count()); break;
        case DataMode::LastValues:
            if (obdClient.otherTesterActive(millis())) { // the board keeps quiet by itself
                snprintf(text, size, "%s", tr("Other tester: board silent"));
            } else if (last_values.empty() || data_mode.ecuJustLost(millis())) {
                snprintf(text, size, "%s", tr("The ECU does not answer"));
            } else if (last_values.clockSec() == 0) {
                snprintf(text, size, "%s", tr("Last values: time unknown"));
            } else {
                const CalendarTime time = calendarTime(last_values.clockSec());
                snprintf(text, size, tr("Last values: %02u.%02u, %02u:%02u"), time.day, time.month, time.hour, time.minute);
            }
    }
    return palette_amber;
}

// The timer checks the software base periodically; the footer is the same on all pages.
void refresh_current_page_footer() {
    static uint32_t lastClockSeconds = UINT32_MAX;
    uint32_t nowSeconds = 0;
    if (get_current_rtc_seconds(nowSeconds) && nowSeconds != lastClockSeconds) {
        const CalendarTime nowTime = calendarTime(nowSeconds);
        char clockText[9];
        snprintf(clockText, sizeof(clockText), "%02u:%02u:%02u",
                 nowTime.hour, nowTime.minute, nowTime.second);
        if (strcmp(lv_label_get_text(footer_clock_label), clockText) != 0) {
            lv_label_set_text(footer_clock_label, clockText);
        }
        lastClockSeconds = nowSeconds;
    }

    read_network_view();
    forget_keyboard_text();
    char text[48];
    const lv_color_t color = format_footer_state(text, sizeof(text));
    set_label(footer_can_label, text, color);
}
