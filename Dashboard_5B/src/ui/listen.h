#pragma once
// The Ascultare (Listening) page. Included once, from the sketch, in the order given there.

constexpr HitArea LISTEN_HIT = {16, 400, 655, 533};
constexpr HitArea CAPTURE_HIT = {672, 400, 1007, 533};

void make_listen_page(lv_obj_t *page) {
    listen_title = make_label(page, "", &style_ui_word, 0, 0);
    lv_obj_align(listen_title, LV_ALIGN_TOP_MID, 0, 80);
    lv_obj_t *names = make_label(page,
        tr("Received frames\nFrames each second\nLost CAN / USB / card\nUSB\nCapture on card\nTime"),
        &style_ui_text, 30, 148);
    lv_obj_set_style_text_line_space(names, 6, 0);
    listen_values = make_label(page, "--", &style_ui_text, 450, 148);
    lv_obj_set_style_text_line_space(listen_values, 6, 0);
    listen_button = make_button(page, "", &style_ui_word, LISTEN_HIT);
    listen_button_text = button_text(listen_button);
    capture_button = make_button(page, "", &style_ui_text, CAPTURE_HIT);
    capture_button_text = button_text(capture_button);
    lv_obj_set_style_text_align(capture_button_text, LV_TEXT_ALIGN_CENTER, 0);
    if (!DASH_SD_LOG) lv_obj_add_flag(capture_button, LV_OBJ_FLAG_HIDDEN);
}

void format_capture_card(char *out, size_t size) {
    const SdLogStatus card = sdLogger.status();
    const SdCaptureStatus capture = sdLogger.captureStatus();
    if (capture == SdCaptureStatus::Writing) {
        const char *file = sdLogger.captureFile();
        const unsigned long kb = sdLogger.captureKilobytes();
        snprintf(out, size, "%s, %lu.%lu MB", strncmp(file, "/LOG/", 5) == 0 ? file + 5 : file, kb / 1024, kb % 1024 * 10 / 1024);
        return;
    }
    snprintf(out, size, "%s",
             card == SdLogStatus::Disabled ? tr("not available") :
             card == SdLogStatus::NoCard ? tr("no card") :
             card == SdLogStatus::Error ? tr("card error, trying again") :
             card == SdLogStatus::Full || capture == SdCaptureStatus::Full ? tr("card full (under 200 MB free)") :
             canCapture.cardOn() ? tr("starting") : tr("off"));
}

// Runs in the LVGL task. Changes only what differs.
void refresh_listen_page(bool force) {
    (void)force;
    if (current_page_index != PAGE_LISTEN) return;
    const ListenState state = listenMode.state();
    const bool listening = state == ListenState::Listening;
    const uint32_t now = millis();

    set_label(listen_title, listening ? tr("LISTENING") :
                      listenMode.active() ? tr("CHANGING THE MODE...") : tr("Normal mode: the board asks the ECU"),
                      listening ? lv_color_hex(0xFF5252) : palette_white);

    const CaptureCounters &counters = canCapture.counters;
    const unsigned long frames = counters.received - (listening ? listen_base_frames : 0);
    const unsigned long lost = counters.driverLost - (listening ? listen_base_lost : 0);
    const unsigned long usbLost = counters.usbDropped - (listening ? listen_base_usb : 0);
    const unsigned long cardLost = counters.cardDropped - (listening ? listen_base_card : 0);
    const bool reading = usbWriter.connected() && usbWriter.flowing();
    char usbText[12] = "-"; // without a PC everything is dropped there; not a loss
    if (reading) snprintf(usbText, sizeof(usbText), "%lu", usbLost);
    char card[56];
    format_capture_card(card, sizeof(card));
    char elapsed[DURATION_SIZE] = "--";
    if (listening) {
        formatDuration(elapsed, sizeof(elapsed), (now - listen_started_ms) / 1000UL);
    }
    char text[224];
    snprintf(text, sizeof(text), "%lu\n%lu\n%lu / %s / %lu\n%s\n%s\n%s", frames,
             static_cast<unsigned long>(capture_rate), lost, usbText, cardLost,
             reading ? tr("connected, the PC reads") :
                 usbWriter.connected() ? tr("connected, nobody reads") : tr("not connected"),
             card, elapsed);
    if (strcmp(lv_label_get_text(listen_values), text) != 0) lv_label_set_text(listen_values, text);

    set_label(listen_button_text, listenMode.requested() ? LV_SYMBOL_STOP "  STOP" : tr("START LISTENING"),
                      palette_white);
    set_box_color(listen_button, lv_color_hex(listenMode.requested() ? COLOR_DANGER : COLOR_CHOSEN));
    const bool capturing = capture_switch || listenMode.requested();
    set_label(capture_button_text, capturing ? tr("Capture on card\nON") : tr("Capture on card\nOFF"), palette_white);
    set_box_color(capture_button, lv_color_hex(capturing ? COLOR_CHOSEN : COLOR_BUTTON));
    refresh_header();
}

void tap_listen_page(const lv_point_t &point) {
    if (hit(LISTEN_HIT, point)) listenMode.request(!listenMode.requested());
    else if (DASH_SD_LOG && hit(CAPTURE_HIT, point) && !listenMode.active()) capture_switch = !capture_switch;
    else return;
    buzzer_feedback_on_page_navigation();
    refresh_listen_page(true);
}
