#pragma once
// The network and the rest of the board. Included once, from the sketch, in the order given there.

EngineWatch engine_watch;

const char *card_state_name(SdLogStatus status) {
    switch (status) {
        case SdLogStatus::Ready:
        case SdLogStatus::Writing: return "ready";
        case SdLogStatus::Full: return "full";
        case SdLogStatus::Error: return "error";
        default: return "none";
    }
}

// From the tasks of the network.
void network_facts(BoardStatus &status) {
    const CanStatistics &can = canManager.statistics();
    status.uptimeS = millis() / 1000;
    status.engineOff = engine_is_off;
    status.canReceived = canCapture.counters.received;
    status.canLost = canCapture.counters.driverLost;
    status.canErrors = can.busErrors;
    status.card = card_state_name(sdLogger.status());
    status.cardFreeMb = sdLogger.freeMegabytes();
    status.cardTotalMb = sdLogger.totalMegabytes();
    status.clock = clock_is_trusted(current_log_time()) ? "set" : "none";
    describeVehicle(current_vehicle(), false, status.car, sizeof(status.car));
}

void network_log(const char *type, const char *text) {
    usbLog.printf("%s: %s\n", type, text);
    log_event(type, text);
}

void begin_network() {
    LogTime built;
    const uint32_t day = parseBuildDate(__DATE__, built) ? static_cast<uint32_t>(logTimeSeconds(built)) : 0;
    network = beginNetwork(FIRMWARE_VERSION, capture_boot, day, start_new_version,
                           {network_facts, []() -> bool { return engine_is_off; }, network_log,
                            []() -> bool { return screen_is_dark; }});
    if (network == nullptr) usbLog.println("Network: not enough memory");
}

// The time from the internet goes into the clock of the board. Same bus as the touch panel, so
// with the LVGL lock, like update_rtc().
void write_network_clock() {
    static bool waiting = false;
    static uint32_t local = 0, sinceMs = 0;
    if (network->takeClock(local)) {
        waiting = true;
        sinceMs = millis();
    }
    if (!waiting || !lvgl_port_lock(5)) return;
    waiting = false;
    const uint32_t seconds = local + (millis() - sinceMs) / 1000;
    uint32_t shown = 0;
    const bool needed = !clock_is_trusted(current_log_time()) || !get_current_rtc_seconds(shown) || worthWriting(shown, seconds);
    const CalendarTime time = calendarTime(seconds);
    RtcDateTime clock;
    clock.year = time.year;
    clock.month = time.month;
    clock.day = time.day;
    clock.hour = time.hour;
    clock.minute = time.minute;
    clock.second = time.second;
    const bool written = needed && rtcManager.setDateTime(clock);
    lvgl_port_unlock();
    if (!needed) return;
    if (written) {
        sync_rtc_clock(clock);
        rtc_check_restart = true;
        capture_rtc_set = true;
    }
    network_log("CLOCK", written ? "time set from the internet" : "the time from the internet could not be written to the clock of the board");
}

// From loop().
void update_network() {
    const uint32_t now = millis(), lastFrame = canManager.statistics().lastFrameAtMs;
    float rpm = 0;
    const bool hasRpm = obdClient.value(ObdSignal::Rpm, now, rpm);
    engine_watch.update(now, hasRpm, rpm, canManager.isRunning(), now - lastFrame);
    engine_is_off = engine_watch.off();
    if (network != nullptr) write_network_clock();
}
