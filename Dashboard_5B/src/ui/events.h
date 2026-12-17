#pragma once
// The clock of the log and the events. Included once, from the sketch, in the order given there.

// Same software clock as on screen. Without the RTC only the time since startup remains.
LogTime current_log_time() {
    LogTime time;
    time.uptimeMs = millis();
    uint32_t seconds;
    if (get_current_rtc_seconds(seconds)) {
        const CalendarTime now = calendarTime(seconds);
        time.rtcValid = true;
        time.year = now.year;
        time.month = now.month;
        time.day = now.day;
        time.hour = now.hour;
        time.minute = now.minute;
        time.second = now.second;
    }
    return time;
}

void log_event(const char *type, const char *text) {
#if DASH_SD_LOG
    sdLogger.event(current_log_time(), type, text);
#else
    (void)type;
    (void)text;
#endif
}

// The same, and at the start of every events file opened later.
void log_first_event(const char *type, const char *text) {
#if DASH_SD_LOG
    sdLogger.firstEvent(current_log_time(), type, text);
#else
    (void)type;
    (void)text;
#endif
}

// Turns the ESP-IDF reset reason into readable text for the Serial Monitor.
const char *reset_reason_name(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON: return "POWER_ON";
        case ESP_RST_EXT: return "EXTERNAL_RESET";
        case ESP_RST_SW: return "SOFTWARE_RESET";
        case ESP_RST_PANIC: return "PANIC";
        case ESP_RST_INT_WDT: return "INTERRUPT_WATCHDOG";
        case ESP_RST_TASK_WDT: return "TASK_WATCHDOG";
        case ESP_RST_WDT: return "OTHER_WATCHDOG";
        case ESP_RST_DEEPSLEEP: return "DEEP_SLEEP_WAKEUP";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_SDIO: return "SDIO_RESET";
        case ESP_RST_USB: return "USB_RESET";
        case ESP_RST_JTAG: return "JTAG_RESET";
        case ESP_RST_EFUSE: return "EFUSE_ERROR";
        case ESP_RST_PWR_GLITCH: return "POWER_GLITCH";
        case ESP_RST_CPU_LOCKUP: return "CPU_LOCKUP";
        case ESP_RST_UNKNOWN:
        default: return "UNKNOWN";
    }
}
