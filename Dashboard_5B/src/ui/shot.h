#pragma once
// Picture of the screen on the card. Included once, from the sketch, in the order given there.

// ---- Picture of the screen. Runs in the LVGL task, so nothing is drawn meanwhile.
// Copies in small parts: the panel reads its picture from the same PSRAM, and loop()
// has the CPU between them. About 0.1 s; the card task does the rest.
const char *take_shot() {
    if (!pictures_allowed()) return tr("not on this page");
    if (const char *problem = card_problem(sdLogger.status())) return problem;
    if (sdLogger.shotStatus() == SdShotStatus::Busy) return nullptr;
    constexpr size_t WIDTH = 1024, HEIGHT = 600, PART = 8;
    if (shot_pixels == nullptr) {
        shot_pixels = static_cast<uint16_t *>(heap_caps_malloc(WIDTH * HEIGHT * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (shot_pixels == nullptr) return tr("no memory");
    }
    set_visible(shot_button, false);
    lv_refr_now(nullptr); // returns after the panel shows the picture without the button
    const uint16_t *visible = lvgl_port_visible_buffer();
    for (size_t row = 0; visible != nullptr && row < HEIGHT; row += PART) {
        memcpy(shot_pixels + row * WIDTH, visible + row * WIDTH, PART * WIDTH * sizeof(uint16_t));
        vTaskDelay(1);
    }
    refresh_shot_button();
    LogTime time = current_log_time();
    if (!clock_is_trusted(time)) time.rtcValid = false;
    if (visible == nullptr || !sdLogger.saveShot(shot_pixels, WIDTH, HEIGHT, romanianText(page_info(current_page_index).title), time))
        return tr("error");
    return nullptr;
}

void shot_lvgl_timer_cb(lv_timer_t *timer) {
    (void)timer;
    static bool writing = false;
    static uint32_t resultMs = 0;
    static const char *result = nullptr;
    const uint32_t now = millis();
    const bool fromUsb = usbShotRequest.exchange(false);
    if (fromUsb) shot_requested = true;
    if (shot_requested && !writing) {
        result = take_shot();
        resultMs = now;
        writing = result == nullptr;
        if (!writing) usbLog.printf("SHOT: %s\n", result);
    } else if (fromUsb) {
        usbLog.println("SHOT: busy");
    }
    shot_requested = false;
    if (writing && sdLogger.shotStatus() != SdShotStatus::Busy) {
        writing = false;
        resultMs = now;
        const SdShotStatus status = sdLogger.shotStatus();
        result = status == SdShotStatus::Saved ? tr("saved") : status == SdShotStatus::Full ? tr("card full") :
                 status == SdShotStatus::Limit ? tr("limit of 50") :
                 status == SdShotStatus::NoCard ? tr("no card") : tr("card error");
        usbLog.printf("SHOT: %s %s\n", result, status == SdShotStatus::Saved ? sdLogger.shotFile() : "");
    }
    if (result != nullptr && !writing && static_cast<uint32_t>(now - resultMs) >= 3000U) result = nullptr;
    if (shot_button_enabled && !writing && static_cast<uint32_t>(now - shot_button_used_ms) >= SHOT_BUTTON_MS) {
        set_shot_button(false);
    }
    if (!shot_button_enabled) return;
    char text[32];
    if (writing || result != nullptr) snprintf(text, sizeof(text), "%s", writing ? tr("writing") : result);
    else snprintf(text, sizeof(text), LV_SYMBOL_IMAGE "  %s", tr("Picture"));
    set_label(shot_button_text, text, palette_white);
}
