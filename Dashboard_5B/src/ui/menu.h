#pragma once
// The Meniu page. Included once, from the sketch, in the order given there.

struct MenuIcon {
    uint8_t page;
    const lv_img_dsc_t *icon;
};
constexpr uint8_t MENU_TILES = sizeof(MENU_PAGES) / sizeof(MENU_PAGES[0]);
lv_obj_t *menu_notes[MENU_TILES] = {};

HitArea menu_area(uint8_t i) { return grid_area(i, 3, 16, 84, 320, 216, 14); }

// One short line under each name: what is there now, or how to get there without the menu.
void format_menu_note(uint8_t page, char *text, size_t size) {
    if (page == SWIPE_DOWN_PAGE || page == SWIPE_UP_PAGE) {
        snprintf(text, size, "%s", page == SWIPE_DOWN_PAGE ? tr("swipe down") : tr("swipe up"));
        return;
    }
    switch (page) {
        case PAGE_REGEN: {
            const RegenData &regens = journey_shown.regens;
            char time[DURATION_SIZE];
            if (regens.count == 0) snprintf(text, size, "%s", tr("none seen yet"));
            else if (regens.records[0].result == RegenResult::Running) snprintf(text, size, "%s", tr("running"));
            else if (journey_shown.sinceS == RegenRecord::UNKNOWN) snprintf(text, size, "%s", tr("the list"));
            else {
                formatDuration(time, sizeof(time), journey_shown.sinceS);
                snprintf(text, size, tr("%s ago"), time);
            }
            break;
        }
        case PAGE_CARD: {
            const SdLogStatus card = sdLogger.status();
            char free[16];
            if (card == SdLogStatus::NoCard || card == SdLogStatus::Full) snprintf(text, size, "%s", card_problem(card));
            else if (card == SdLogStatus::Disabled || card == SdLogStatus::Error || sdLogger.totalMegabytes() == 0) snprintf(text, size, "--");
            else {
                format_card_size(free, sizeof(free), sdLogger.freeMegabytes() * 1024UL);
                snprintf(text, size, tr("%s free"), free);
            }
            break;
        }
        case PAGE_LISTEN: // the listening stops when its page is left; the capture on the card goes on
            snprintf(text, size, "%s", capture_switch ? tr("capture on") : tr("off"));
            break;
        case PAGE_SETTINGS: snprintf(text, size, "%s", tr("screen, time, light")); break;
        default: text[0] = 0;
    }
}

void refresh_menu_page(bool force) {
    (void)force;
    for (uint8_t i = 0; i < MENU_TILES; ++i) {
        char text[48];
        format_menu_note(MENU_PAGES[i], text, sizeof(text));
        set_label(menu_notes[i], text, lv_color_hex(COLOR_CAPTION));
    }
}

void make_menu_page(lv_obj_t *page) {
    static const MenuIcon icons[] = {
        {PAGE_REGEN, &icon_regen_72}, {PAGE_CARD, &icon_card_72}, {PAGE_LISTEN, &icon_listen_72},
        {PAGE_SETTINGS, &icon_settings_72}, {PAGE_TRIP, &icon_trip_72}, {PAGE_STATUS, &icon_board_72},
    };
    for (uint8_t i = 0; i < MENU_TILES; ++i) {
        lv_obj_t *tile = make_box(page, &style_ui_tile, menu_area(i));
        for (const MenuIcon &entry : icons)
            if (entry.page == MENU_PAGES[i]) lv_obj_align(make_icon(tile, *entry.icon, 0, 0), LV_ALIGN_TOP_MID, 0, 22);
        lv_obj_align(make_label(tile, page_title(MENU_PAGES[i]), &style_ui_text, 0, 0), LV_ALIGN_TOP_MID, 0, 112);
        menu_notes[i] = make_label(tile, "", &style_ui_caption, 0, 0);
        lv_obj_align(menu_notes[i], LV_ALIGN_TOP_MID, 0, 160);
    }
}

void tap_menu_page(const lv_point_t &point) {
    for (uint8_t i = 0; i < MENU_TILES; ++i) {
        if (!hit(menu_area(i), point)) continue;
        buzzer_feedback_on_page_navigation();
        open_page(MENU_PAGES[i]);
        return;
    }
}
