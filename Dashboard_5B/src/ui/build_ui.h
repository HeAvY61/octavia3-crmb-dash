#pragma once
// Building the interface. Included once, from the sketch, in the order given there.

// Builds the pages and objects of the graphical interface once.
void Build_UI(void){
    lv_obj_t *root = lv_scr_act();
    lv_obj_set_style_bg_color(root, palette_black, 0);

    // Fixed container: the gesture switches pages atomically, without full-screen scrolling.
    lv_obj_t *page_container = lv_obj_create(root);
    lv_obj_set_size(page_container, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page_container, palette_black, 0);
    lv_obj_set_style_bg_opa(page_container, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(page_container, 0, 0);
    lv_obj_set_style_pad_all(page_container, 0, 0);
    lv_obj_set_scrollbar_mode(page_container, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(page_container, LV_OBJ_FLAG_SCROLLABLE);

    make_exhaust_styles();
    make_ui_styles();
    for (uint8_t i = 0; i < PAGE_COUNT; ++i) {
        pages[i] = lv_obj_create(page_container);
        lv_obj_set_size(pages[i], LV_PCT(100), LV_PCT(100));
        lv_obj_set_pos(pages[i], 0, 0);
        lv_obj_set_style_bg_color(pages[i], palette_black, 0);
        lv_obj_set_style_bg_opa(pages[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(pages[i], 0, 0);
        lv_obj_set_style_pad_all(pages[i], 0, 0);
        lv_obj_set_style_radius(pages[i], 0, 0);
        lv_obj_clear_flag(pages[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(pages[i], LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_add_flag(pages[i], LV_OBJ_FLAG_HIDDEN);
    }
    make_pages();
    make_header_and_footer(root);

    // Over every page, and hidden until it is turned on in Settings.
    shot_button = make_button(lv_layer_top(), "", &style_ui_caption, SHOT_HIT.x1 + 4, SHOT_HIT.y1 + 4,
                              SHOT_HIT.x2 - SHOT_HIT.x1 - 7, SHOT_HIT.y2 - SHOT_HIT.y1 - 7);
    shot_button_text = button_text(shot_button);
    lv_obj_add_flag(shot_button, LV_OBJ_FLAG_HIDDEN);
    make_dim_layer();
    apply_brightness(wanted_brightness());

    // Only measures, and tells that something is drawn; it runs after each picture is drawn.
    lv_disp_get_default()->driver->monitor_cb = [](lv_disp_drv_t *, uint32_t drawMs, uint32_t) {
        frame_stats.frame(drawMs, millis());
        picture_drawn = true;
    };

    // All in the LVGL task: they do not depend on loop(), on CAN or on external mutexes.
    lv_timer_create(footer_lvgl_timer_cb, 250, nullptr);
    lv_timer_create(shot_lvgl_timer_cb, 50, nullptr);
    lv_timer_create(touch_navigation_timer_cb, 20, nullptr);
    lv_timer_create(live_values_lvgl_timer_cb, 100, nullptr);
    lv_timer_create(gauge_lvgl_timer_cb, SCREEN_REFRESH_MS, nullptr);
    lv_timer_create(light_lvgl_timer_cb, 1000, nullptr);
    // LVGL starts with LV_DISP_DEF_REFR_PERIOD.
    lv_timer_set_period(_lv_disp_get_refr_timer(lv_disp_get_default()), SCREEN_REFRESH_MS);
#if DASH_BUZZER_OUTPUT_INSTALLED
    lv_timer_create(buzzer_pulse_timer_cb, 10, nullptr);
#endif

    // At startup the main page with the gauge stays displayed.
    show_page(PAGE_DASH);
}
