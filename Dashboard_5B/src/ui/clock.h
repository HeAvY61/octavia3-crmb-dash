#pragma once
// The clock of the board. Included once, from the sketch, in the order given there.

uint32_t rtc_to_seconds(const RtcDateTime &time) {
    return secondsSince2000({time.year, time.month, time.day, time.hour, time.minute, time.second});
}

// Synchronises the software clock only when the hardware value has changed.
// If the RTC briefly returns the same second, millis() keeps it advancing.
void sync_rtc_clock(const RtcDateTime &dateTime) {
    static uint32_t lastHardwareSeconds = 0;
    static bool hasHardwareValue = false;
    const uint32_t hardwareSeconds = rtc_to_seconds(dateTime);
    if (hasHardwareValue && hardwareSeconds == lastHardwareSeconds) {
        return;
    }

    portENTER_CRITICAL(&rtc_clock_mux);
    rtc_clock_base_seconds = hardwareSeconds;
    rtc_clock_base_millis = millis();
    rtc_clock_base_valid = true;
    portEXIT_CRITICAL(&rtc_clock_mux);

    lastHardwareSeconds = hardwareSeconds;
    hasHardwareValue = true;
}

// Copy the RTC base atomically, but put off the calendar conversion until it is needed.
bool get_current_rtc_seconds(uint32_t &currentSeconds) {
    uint32_t baseSeconds;
    uint32_t baseMillis;
    bool baseValid;
    portENTER_CRITICAL(&rtc_clock_mux);
    baseSeconds = rtc_clock_base_seconds;
    baseMillis = rtc_clock_base_millis;
    baseValid = rtc_clock_base_valid;
    portEXIT_CRITICAL(&rtc_clock_mux);

    if (!baseValid) {
        return false;
    }

    currentSeconds = baseSeconds + ((millis() - baseMillis) / 1000UL);
    return true;
}

#if DASH_SERIAL_DEBUG
// One line for each new second, whatever page is open.
void print_rtc_clock() {
    static uint32_t lastPrintedSeconds = UINT32_MAX;
    uint32_t seconds;
    if (!get_current_rtc_seconds(seconds) || seconds == lastPrintedSeconds) return;
    lastPrintedSeconds = seconds;
    const CalendarTime time = calendarTime(seconds);
    usbLog.printf("RTC: %04u-%02u-%02u %02u:%02u:%02u weekday=%u\n", time.year, time.month, time.day,
                  time.hour, time.minute, time.second, weekdayOf(time));
}
#endif

void footer_lvgl_timer_cb(lv_timer_t *timer) {
    (void)timer;
    refresh_current_page_footer();
}

bool rtc_advance_checked() { return !rtc_check_restart && !rtc_check_second_read; }
bool rtc_advances() { return !rtc_stopped && rtc_advance_checked(); }

// The board clock was found at the same time on two startups. The time on screen
// advances from millis() anyway, so say explicitly when the RTC time stands still.
void report_rtc_stopped() {
    if (rtc_stopped) return;
    rtc_stopped = true;
    usbLog.println("RTC stopped: the time read from the PCF85063 does not advance; set the time and check the battery");
    log_event("RTC", "RTC stopped: the time read from the clock of the board does not advance");
}

void check_rtc_advance(const RtcDateTime &dateTime, uint32_t now) {
    static uint32_t referenceSeconds = 0;
    static uint32_t referenceMs = 0;
    const uint32_t seconds = rtc_to_seconds(dateTime);
    if (rtc_check_restart) {
        rtc_check_restart = false;
        rtc_check_second_read = true;
    } else if (seconds == referenceSeconds) {
        if (static_cast<uint32_t>(now - referenceMs) < 3000U) return;
        rtc_check_second_read = false;
        report_rtc_stopped();
        return;
    } else {
        rtc_check_second_read = false;
        rtc_stopped = false;
    }
    referenceSeconds = seconds;
    referenceMs = now;
}

// Reads the RTC once a minute, more often until it was seen advancing; between the reads the
// time on screen advances from millis().
void update_rtc() {
    static uint32_t readMs = 0, attemptMs = 0, errorMs = 0;
    const uint32_t now = millis();
    const uint32_t interval = rtc_advance_checked() ? RTC_HARDWARE_RESYNC_MS : RTC_ADVANCE_CHECK_MS;
    // GT911 and PCF85063 share the same I2C0. The LVGL mutex keeps rtcManager.read() from
    // starting while the LVGL task reads the touch panel. If it is busy the read is postponed.
    if (now - readMs >= interval && now - attemptMs >= RTC_HARDWARE_RETRY_MS) {
        attemptMs = now;
        if (!lvgl_available || lvgl_port_lock(5)) {
            RtcDateTime time;
            const bool known = rtcManager.read(time);
            if (lvgl_available) lvgl_port_unlock();
            if (known) {
                readMs = now;
                check_rtc_advance(time, now);
                // A stopped clock would set the time on screen back every minute.
                if (!rtc_stopped) sync_rtc_clock(time);
            } else if (time.oscillatorStopped && !rtc_stopped) {
                report_rtc_stopped(); // the PCF85063 itself reports that the oscillator is stopped
            } else if (now - errorMs >= 5000) {
                usbLog.println("RTC: read failed or stored time is invalid; software clock continues");
                errorMs = now;
            }
        }
    }
#if DASH_SERIAL_DEBUG
    print_rtc_clock();
#endif
}

// The same rule as for deleting old logs: read from the RTC, seen advancing, and
// not older than this build.
bool clock_is_trusted(const LogTime &clock) {
    static LogTime built;
    static const bool builtKnown = parseBuildDate(__DATE__, built);
    return clock.rtcValid && rtc_advances() &&
           builtKnown && logTimeIsReal(clock) && logTimeSeconds(clock) >= logTimeSeconds(built);
}

// The PCF85063 is initialised only after a start caused by power-on. On RESET the clock is
// read without writing its registers. Runs in setup(), before the LVGL task uses the same bus.
void begin_clock(bool powerOn) {
    usbLog.printf("RTC: initialization %s\n", powerOn ? "allowed" : "skipped");
    const bool valid = rtcManager.begin(powerOn);
    usbLog.println(!rtcManager.isAvailable() ? "RTC: PCF85063 not detected at I2C address 0x51" :
                   !valid ? (powerOn ? "RTC: initialization failed" : "RTC: invalid time after warm reset; power-cycle the board to initialize it") :
                   rtcManager.wasInitialized() ? "RTC: initialized once from firmware build date and time" :
                   rtcManager.wasClockResumed() ? "RTC: STOP bit cleared; stored date and time were preserved" :
                   "RTC: valid clock preserved, no time registers were written");
    RtcDateTime time;
    bool known = rtcManager.getLastDateTime(time);
    for (uint8_t attempt = 0; !known && attempt < 3; ++attempt) {
        known = rtcManager.read(time);
        if (!known) vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (known) sync_rtc_clock(time);
    else usbLog.println("RTC: startup synchronization failed; background retry enabled");
}
