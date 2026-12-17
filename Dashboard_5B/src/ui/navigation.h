#pragma once
// Changing pages, taps and swipes. Included once, from the sketch, in the order given there.

// Updates only the visible page, at its own pace. Runs in the LVGL task or under the mutex.
void refresh_page_values(bool force) {
    static uint32_t lastMs = 0;
    const PageInfo &info = page_info(current_page_index);
    const uint32_t now = millis();
    if (!force && static_cast<uint32_t>(now - lastMs) < info.refreshMs) return;
    lastMs = now;
    info.refresh(force);
}

// Switches the page atomically, without a full-screen animation that would load PSRAM/DMA.
void show_page(uint8_t index) {
    if (index >= PAGE_COUNT) return;
    if (index == current_page_index && !lv_obj_has_flag(pages[index], LV_OBJ_FLAG_HIDDEN)) return;
    const uint8_t from = current_page_index;
    const PageInfo &info = page_info(index);
    if ((info.flags & SHOWS_VERDICT) != 0 && (page_info(from).flags & SHOWS_VERDICT) == 0) dpf_verdict_filter.reset();
    current_page_index = index;
    // Before the values: their expiry time depends on what the page asks for.
    obdClient.setFocus(info.focus);
    obdClient.setWishes(0); // the pages with values ask again when they are refreshed
    read_values(millis());
    if (info.open != nullptr) info.open(from);
    refresh_page_values(true); // prepares the values while the page is hidden
    for (uint8_t i = 0; i < PAGE_COUNT; ++i) set_visible(pages[i], i == index);
    refresh_header();
    refresh_telltales();
    refresh_current_page_footer();
}

// Opens a page from the visible one and remembers the way back. A page that is already on
// this way keeps its own, so that "Back" always ends on a main page.
void open_page(uint8_t index) {
    bool onTheWay = index < MAIN_PAGE_COUNT;
    for (uint8_t page = current_page_index; !onTheWay; page = page_origin[page]) {
        onTheWay = page == index;
        if (page < MAIN_PAGE_COUNT) break;
    }
    if (!onTheWay) page_origin[index] = current_page_index;
    show_page(index);
}

// The listening mode never stays on behind another page.
void leave_page(uint8_t target) {
    if (current_page_index == PAGE_LISTEN) listenMode.request(false);
    show_page(target);
}

void go_back() { leave_page(page_origin[current_page_index]); }

// From the menu "Back" leads to a main page, so that a page opened from it leads back to it.
void open_menu() {
    page_origin[PAGE_MENU] = current_page_index < MAIN_PAGE_COUNT ? current_page_index : static_cast<uint8_t>(PAGE_DASH);
    leave_page(PAGE_MENU);
}

// A short touch. On the main page the right edge leads to Car; Car is left only by swiping
// or through the buttons, so that a touch while driving does not change it.
void handle_tap(const lv_point_t &point) {
    const uint8_t page = current_page_index;
    if (!lv_obj_has_flag(shot_button, LV_OBJ_FLAG_HIDDEN) && hit(SHOT_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        shot_requested = true;
        shot_button_used_ms = millis();
        return;
    }
    if (hit(RIGHT_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        if (page == PAGE_DASH) open_menu();
        else leave_page(PAGE_DASH);
        return;
    }
    if (page != PAGE_DASH && hit(LEFT_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        if (menu_on_the_left(page)) open_menu();
        else go_back();
        return;
    }
    if (telltales.color(Telltale::Regen) != TellColor::Off && page != PAGE_DASH && hit(FLAME_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        open_page(PAGE_DPF);
        return;
    }
    const PageInfo &info = page_info(page);
    if (info.tap != nullptr) {
        info.tap(point);
        return;
    }
    buzzer_feedback_on_page_navigation();
    go_back();
}

// Reads the LVGL pointer device directly. Detection does not depend on the
// touched object, on event propagation or on the complex gauge elements.
void touch_navigation_timer_cb(lv_timer_t *timer) {
    (void)timer;
    static lv_indev_t *pointerDevice = nullptr;
    static bool wasPressed = false;
    static bool ownedByPage = false; // the touch started on a slider or on a button that is held
    static uint8_t startPage = PAGE_DASH;
    static lv_point_t startPoint = { 0, 0 };
    static lv_point_t lastPoint = { 0, 0 };

    if (pointerDevice == nullptr) {
        lv_indev_t *candidate = lv_indev_get_next(nullptr);
        while (candidate != nullptr) {
            if (lv_indev_get_type(candidate) == LV_INDEV_TYPE_POINTER) {
                pointerDevice = candidate;
                break;
            }
            candidate = lv_indev_get_next(candidate);
        }
        if (pointerDevice == nullptr) {
            return;
        }
    }

    lv_point_t point;
    lv_indev_get_point(pointerDevice, &point);
    const bool isPressed = pointerDevice->proc.state == LV_INDEV_STATE_PRESSED;

    const auto press = page_info(current_page_index).press;
    if (isPressed) {
        if (!wasPressed) {
            startPoint = point;
            startPage = current_page_index;
            ownedByPage = press != nullptr && press(startPoint, point, true);
        } else if (ownedByPage && press != nullptr && current_page_index == startPage) {
            press(startPoint, point, true);
        }
        lastPoint = point;
        wasPressed = true;
        return;
    }

    if (!wasPressed) {
        return;
    }
    wasPressed = false;

    if (screen_is_held()) return;
    if (mode_is(DataMode::Tour)) { // any touch only stops it
        buzzer_feedback_on_page_navigation();
        demo_tour.stop();
        update_data_mode(millis());
        return;
    }
    // The page changed by itself while the finger was on the screen
    // (the tour has ended): the gesture was meant for the old page.
    if (current_page_index != startPage) return;
    if (ownedByPage) {
        if (press != nullptr) press(startPoint, lastPoint, false);
        return;
    }

    const int32_t deltaX = static_cast<int32_t>(lastPoint.x) - startPoint.x;
    const int32_t deltaY = static_cast<int32_t>(lastPoint.y) - startPoint.y;
    const int32_t absX = deltaX >= 0 ? deltaX : -deltaX;
    const int32_t absY = deltaY >= 0 ? deltaY : -deltaY;
    constexpr int32_t SWIPE_MIN_DISTANCE = 80;

    // When the finger is lifted the gesture is recognised once. The buzzer
    // starts as soon as the command is accepted, before its effect on screen.
    if (absX < SWIPE_MIN_DISTANCE && absY < SWIPE_MIN_DISTANCE) {
        handle_tap(startPoint);
        return;
    }
    const uint8_t page = current_page_index;
    if (page == PAGE_LISTEN && listenMode.active()) return; // only the buttons leave this mode
    if (page >= MAIN_PAGE_COUNT) {
        buzzer_feedback_on_page_navigation();
        go_back(); // any swipe
        return;
    }
    uint8_t target = page;
    if (absX <= absY) target = deltaY > 0 ? SWIPE_DOWN_PAGE : SWIPE_UP_PAGE;
    else if (deltaX < 0 && page + 1 < MAIN_PAGE_COUNT) target = page + 1;
    else if (deltaX > 0) target = page > 0 ? page - 1 : SWIPE_RIGHT_PAGE;
    if (target == page) return;
    buzzer_feedback_on_page_navigation();
    open_page(target);
}
