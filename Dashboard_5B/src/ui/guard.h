#pragma once
// The board side of src/start_guard.h. Included once, from the sketch, in the order given there.

RTC_NOINIT_ATTR StartMemory start_memory; // survives a restart, not a power cut
StartGuard start_guard(start_memory);
bool start_new_version = false; // just installed: it must prove itself

// The core of Arduino would declare any version good at once, before setup().
extern "C" bool verifyRollbackLater() { return true; }

void begin_guard() {
    start_guard.begin();
    esp_ota_img_states_t state;
    start_new_version = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                        state == ESP_OTA_IMG_PENDING_VERIFY;
}

// Returns only if it may not restart any more; the board then stays as it is.
void start_failed(StartFailure failure) {
    usbLog.printf("GUARD: %s\n", startFailureName(failure));
    vTaskDelay(pdMS_TO_TICKS(1000)); // for the USB text
    if (start_new_version) esp_ota_mark_app_invalid_rollback_and_reboot(); // returns only without another version
    if (start_guard.mayRestart(failure)) esp_restart();
}

// true: the start has been judged.
bool guard_step(uint32_t now) {
    StartHealth health;
    health.started = setup_finished;
    health.drawn = picture_drawn;
    health.canRunning = canManager.isRunning();
    health.newVersion = start_new_version;
    health.screenBeats = screen_beats;
    health.ecuBeats = ecu_beats;
    const StartVerdict verdict = start_guard.update(now, health);
    if (verdict == StartVerdict::Waiting) return false;
    if (verdict == StartVerdict::Failed) {
        start_failed(start_guard.failure());
    } else if (start_new_version) {
        esp_ota_mark_app_valid_cancel_rollback();
        start_new_version = false;
        if (network != nullptr) network->kept();
        usbLog.println("GUARD: the new version is kept");
        log_event("VERSIUNE", "versiunea noua merge si este pastrata");
    }
    return true;
}

// On CPU0, so that it sees also a CPU1 that has stopped.
void guard_task(void *) {
    while (!guard_step(millis())) vTaskDelay(pdMS_TO_TICKS(1000));
    usbLog.printf("GUARD: free stack=%lu\n", static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
    vTaskDelete(nullptr);
}

void log_guard_restarts() {
    if (start_guard.restarts() == 0) return;
    char text[96];
    snprintf(text, sizeof(text), "repornire %u din %u: %s", start_guard.restarts(), StartGuard::MAX_RESTARTS,
             startFailureName(start_guard.lastFailure()));
    log_event("PAZA", text);
}
