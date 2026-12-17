#pragma once
// CAN capture: markers and counters. Included once, from the sketch, in the order given there.

void write_capture_clock(bool info) {
    LogTime clock = current_log_time();
    const bool trusted = clock_is_trusted(clock);
    if (!clock.rtcValid) { clock.year = 2000; clock.month = clock.day = 1; }
    char time[40];
    snprintf(time, sizeof(time), "rtc=%04u-%02u-%02uT%02u:%02u:%02u;rtc_ok=%u", clock.year, clock.month, clock.day,
             clock.hour, clock.minute, clock.second, trusted ? 1U : 0U);
    if (info) {
        canCapture.marker("INFO,fmt=1;fw=%s;boot=%08lX;mode=%s;%s", FIRMWARE_VERSION,
                          static_cast<unsigned long>(capture_boot),
                          listenMode.state() == ListenState::Listening ? "LISTEN" : "NORMAL", time);
    } else {
        canCapture.marker("RTC,%s", time);
    }
}

// Markers, the card copy and the numbers of the Listening page. From loop().
void update_capture() {
    static uint32_t infoMs = 0, rateMs = 0, rateFrames = 0;
    static ListenState shownState = ListenState::Normal;
    const uint32_t now = millis();

    const ListenState state = listenMode.state();
    if (state != shownState) {
        if (state == ListenState::Listening) {
            listen_base_frames = canCapture.counters.received;
            listen_base_lost = canCapture.counters.driverLost;
            listen_base_usb = canCapture.counters.usbDropped;
            listen_base_card = canCapture.counters.cardDropped;
            listen_started_ms = now;
            log_event("ASCULTARE", "pornita: placa nu transmite nimic");
        } else if (state == ListenState::Normal) {
            log_event("ASCULTARE", "oprita: mod normal");
        }
        shownState = state;
    }

    bool infoDue = static_cast<uint32_t>(now - infoMs) >= 5000U;
    // Without a card task nobody empties the card ring.
    const bool card = (capture_switch || listenMode.active()) && sdLogger.status() != SdLogStatus::Disabled;
    if (card != canCapture.cardOn()) {
        canCapture.setCard(card);
        infoDue = infoDue || card; // the file starts with INFO
    }
    static bool liveShown = false;
    if (canCapture.liveOn() != liveShown) {
        liveShown = !liveShown;
        infoDue = infoDue || liveShown; // the same for the network
    }
    if (infoDue) {
        infoMs = now;
        write_capture_clock(true);
        if (vehicle_capture_text[0] != '\0') canCapture.marker("CAR,%s", vehicle_capture_text);
    }
    if (capture_rtc_set) {
        capture_rtc_set = false;
        write_capture_clock(false);
    }

    const uint32_t elapsed = now - rateMs;
    if (elapsed >= 1000U) {
        const uint32_t frames = canCapture.counters.received;
        capture_rate = static_cast<uint32_t>(static_cast<uint64_t>(frames - rateFrames) * 1000U / elapsed);
        rateFrames = frames;
        rateMs = now;
    }

#ifdef ARDUINO
    // For the bench: the smallest free memory and free stack seen so far, in bytes.
    static uint32_t memoryMs = 0;
    if (static_cast<uint32_t>(now - memoryMs) >= 30000U) {
        memoryMs = now;
        const auto stack = [](const char *name) -> unsigned long {
            TaskHandle_t task = xTaskGetHandle(name);
            return task == nullptr ? 0 : uxTaskGetStackHighWaterMark(task);
        };
        usbLog.printf("MEM: internal=%lu min=%lu largest=%lu psram=%lu stack can_rx=%lu usb_out=%lu sd_log=%lu lvgl=%lu loop=%lu net=%lu httpd=%lu net_files=%lu net_live=%lu",
                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                      static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                      static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                      static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                      stack("can_rx"), stack("usb_out"), stack("sd_log"), stack("lvgl"),
                      static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)), stack("net"), stack("httpd"), stack("net_files"),
                      stack("net_live"));
    }
#endif
}
