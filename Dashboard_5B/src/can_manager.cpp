#include "can_manager.h"
#include "can_capture.h"

#include <cstring>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include <driver/twai.h>
#include <esp_heap_caps.h>
#pragma GCC diagnostic pop

namespace {

constexpr gpio_num_t CAN_TX_PIN = GPIO_NUM_15;
constexpr gpio_num_t CAN_RX_PIN = GPIO_NUM_16;
constexpr uint32_t CAN_QUEUE_WARNING_INTERVAL_MS = 1000;
constexpr uint32_t CAN_RECOVERY_CHECK_INTERVAL_MS = 1000;
// On a short-circuited bus, bus-off repeats endlessly.
constexpr uint32_t CAN_BUS_FAULT_LOG_INTERVAL_MS = 10000;
constexpr uint32_t CAN_INSTALL_RETRY_MS = 1000;
constexpr uint32_t CAN_STAT_INTERVAL_MS = 1000;
constexpr uint8_t CAN_MAX_FRAMES_PER_TURN = 64;
constexpr uint32_t CAN_TASK_STACK = 4096;
constexpr UBaseType_t CAN_TASK_PRIORITY = 10; // over LVGL, the USB task and the card task
constexpr BaseType_t CAN_TASK_CORE = 0;       // CPU1 belongs to LVGL and the RGB screen
constexpr uint16_t CAN_RX_QUEUE_LENGTH = 256;

constexpr uint32_t CAN_ALERTS =
    TWAI_ALERT_TX_FAILED |
    TWAI_ALERT_RX_QUEUE_FULL |
    TWAI_ALERT_BUS_ERROR |
    TWAI_ALERT_ERR_PASS |
    TWAI_ALERT_ABOVE_ERR_WARN |
    TWAI_ALERT_BUS_OFF |
    TWAI_ALERT_RECOVERY_IN_PROGRESS |
    TWAI_ALERT_BUS_RECOVERED;

// True at most once per CAN_BUS_FAULT_LOG_INTERVAL_MS for each message.
bool faultLogDue(uint32_t &lastLogAtMs) {
    const uint32_t now = millis();
    if (lastLogAtMs != 0 && now - lastLogAtMs < CAN_BUS_FAULT_LOG_INTERVAL_MS) {
        return false;
    }
    lastLogAtMs = now;
    return true;
}

const char *modeName(CanMode mode) { return mode == CanMode::Listen ? "LISTEN" : "NORMAL"; }

void receiveTask(void *manager) {
    for (;;) static_cast<CanManager *>(manager)->service(10);
}

} // namespace

CanManager canManager;

bool CanManager::begin() {
    if (transmitLock_ != nullptr) return modeReady();
    queue_ = static_cast<CanFrameData *>(heap_caps_malloc(QUEUE_LENGTH * sizeof(CanFrameData),
                                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    transmitLock_ = xSemaphoreCreateMutex();
    if (queue_ == nullptr || transmitLock_ == nullptr) return false;
    if (xTaskCreatePinnedToCore(receiveTask, "can_rx", CAN_TASK_STACK, this, CAN_TASK_PRIORITY, nullptr,
                                CAN_TASK_CORE) != pdPASS) return false;
    for (uint16_t waited = 0; attempts_ == 0 && waited < 1000; ++waited) vTaskDelay(pdMS_TO_TICKS(1));
    return modeReady();
}

bool CanManager::install(CanMode mode) {
    const bool listen = mode == CanMode::Listen;
    twai_general_config_t generalConfig = TWAI_GENERAL_CONFIG_DEFAULT(
        CAN_TX_PIN, CAN_RX_PIN, listen ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
    twai_timing_config_t timingConfig = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t filterConfig = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    generalConfig.rx_queue_len = CAN_RX_QUEUE_LENGTH;
    // ObdClient has a single active request; a longer queue would
    // send a burst of old requests after the bus was blocked.
    generalConfig.tx_queue_len = listen ? 0 : 1;
    generalConfig.alerts_enabled = CAN_ALERTS;

    esp_err_t result = twai_driver_install(&generalConfig, &timingConfig, &filterConfig);
    if (result != ESP_OK) {
        usbLog.printf("CAN: TWAI driver install failed: %s\n", esp_err_to_name(result));
        return false;
    }
    seenLost_ = seenBusErrors_ = 0;
    // Before the start: the first frame must come after the MODE record.
    canCapture.marker("MODE,mode=%s;bitrate=500000", modeName(mode));
    result = twai_start();
    if (result != ESP_OK) {
        usbLog.printf("CAN: TWAI start failed: %s\n", esp_err_to_name(result));
        twai_driver_uninstall();
        return false;
    }
    active_ = mode;
    installed_ = true;
    running_ = true;
    usbLog.printf("CAN: started at 500 kbit/s, TX=GPIO%d, RX=GPIO%d, mode=%s\n",
                  static_cast<int>(CAN_TX_PIN), static_cast<int>(CAN_RX_PIN), modeName(mode));
    return true;
}

bool CanManager::uninstall() {
    twai_status_info_t status{};
    if (twai_get_status_info(&status) == ESP_OK && status.state == TWAI_STATE_RUNNING) {
        // A frame already on its way ends first. Single-shot, so this is short.
        for (uint8_t i = 0; i < 20 && status.msgs_to_tx > 0; ++i) {
            vTaskDelay(pdMS_TO_TICKS(1));
            if (twai_get_status_info(&status) != ESP_OK) break;
        }
        twai_stop();
    }
    while (takeFrame(0) == ESP_OK) {} // what the driver still holds belongs to the old mode
    readCounters();
    // Refused while a bus-off recovery is in progress; tried again later.
    if (twai_driver_uninstall() != ESP_OK) return false;
    installed_ = false;
    running_ = false;
    return true;
}

// transmit() already refuses when the requested mode is not Normal, and the
// lock keeps it out of the driver while the driver is being replaced.
void CanManager::changeMode() {
    const uint32_t now = millis();
    if (attempts_ != 0 && !installed_ && static_cast<uint32_t>(now - attemptMs_) < CAN_INSTALL_RETRY_MS) return;
    attemptMs_ = now;
    const CanMode mode = wanted_;
    if (xSemaphoreTake(transmitLock_, pdMS_TO_TICKS(50)) != pdTRUE) return;
    if (!installed_ || uninstall()) install(mode);
    xSemaphoreGive(transmitLock_);
    ++attempts_;
}

void CanManager::service(uint32_t waitMs) {
    if (!installed_ || active_ != wanted_) {
        changeMode();
        if (!installed_) vTaskDelay(pdMS_TO_TICKS(waitMs));
    }
    if (!installed_) return;

    esp_err_t result = takeFrame(waitMs);
    if (result != ESP_OK && result != ESP_ERR_TIMEOUT) vTaskDelay(pdMS_TO_TICKS(waitMs)); // never spin
    for (uint8_t count = 1; result == ESP_OK && count < CAN_MAX_FRAMES_PER_TURN; ++count) result = takeFrame(0);

    handleAlerts();
    if (!running_) recover(false);

    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - statMs_) >= CAN_STAT_INTERVAL_MS) {
        statMs_ = now;
        readCounters();
        canCapture.stat();
    }
}

int CanManager::takeFrame(uint32_t waitMs) {
    twai_message_t message{};
    const esp_err_t result = twai_receive(&message, pdMS_TO_TICKS(waitMs));
    if (result != ESP_OK) return result;
    canCapture.received(message.identifier, message.extd, message.rtr, message.data, message.data_length_code);

    const uint32_t head = queueHead_.load(std::memory_order_relaxed);
    if (head - queueTail_.load(std::memory_order_acquire) >= QUEUE_LENGTH) {
        ++statistics_.receiveQueueOverflows; // loop() is late; the capture has the frame
        return ESP_OK;
    }
    CanFrameData &frame = queue_[head % QUEUE_LENGTH];
    frame.address = message.identifier;
    frame.length = message.data_length_code < CAN_FRAME_MAX_VALUES ? message.data_length_code : CAN_FRAME_MAX_VALUES;
    frame.extended = message.extd;
    frame.remoteRequest = message.rtr;
    memset(frame.values, 0, sizeof(frame.values));
    if (!message.rtr) memcpy(frame.values, message.data, frame.length);
    queueHead_.store(head + 1, std::memory_order_release);
    return ESP_OK;
}

// The driver counters restart with every installation and twai_start().
void CanManager::readCounters() {
    twai_status_info_t status{};
    if (twai_get_status_info(&status) != ESP_OK) return;
    const uint32_t lost = status.rx_missed_count + status.rx_overrun_count;
    canCapture.counters.driverLost += lost >= seenLost_ ? lost - seenLost_ : lost;
    seenLost_ = lost;
    canCapture.counters.busErrors += status.bus_error_count >= seenBusErrors_ ?
                                     status.bus_error_count - seenBusErrors_ : status.bus_error_count;
    seenBusErrors_ = status.bus_error_count;
}

void CanManager::process() {
    // At most one queue length, so loop() cannot stay here on a busy bus.
    for (uint32_t count = 0; count < QUEUE_LENGTH; ++count) {
        const uint32_t tail = queueTail_.load(std::memory_order_relaxed);
        if (tail == queueHead_.load(std::memory_order_acquire)) return;
        CanFrameData frame = queue_[tail % QUEUE_LENGTH];
        queueTail_.store(tail + 1, std::memory_order_release);
        // The time of this call, not of the reception: ObdClient expects times
        // that never go back. The exact time is in the capture.
        frame.receivedAtMs = millis();
        ++statistics_.receivedFrames;
        statistics_.lastFrameAtMs = frame.receivedAtMs;
        if (frameHandler_ != nullptr) frameHandler_(frame);
    }
}

bool CanManager::isRunning() const {
    return running_;
}

void CanManager::setFrameHandler(CanFrameHandler handler) {
    frameHandler_ = handler;
}

const CanStatistics &CanManager::statistics() const {
    return statistics_;
}

bool CanManager::transmit(uint32_t address, const uint8_t *values, uint8_t length, bool extended) {
    if (transmitLock_ == nullptr || wanted_ != CanMode::Normal || !running_ || values == nullptr || length > CAN_FRAME_MAX_VALUES) {
        return false;
    }

    twai_message_t message{};
    message.identifier = address;
    message.extd = extended;
    message.ss = 1;
    message.data_length_code = length;
    memcpy(message.data, values, length);

    if (xSemaphoreTake(transmitLock_, 0) != pdTRUE) return false; // the driver is being replaced
    if (active_ != CanMode::Normal || !running_) {
        xSemaphoreGive(transmitLock_);
        return false;
    }
    // Without interruption by LVGL: the record of the request must be stored
    // before the answer arrives on the other core.
    const UBaseType_t priority = uxTaskPriorityGet(nullptr);
    vTaskPrioritySet(nullptr, CAN_TASK_PRIORITY);
    const esp_err_t result = twai_transmit(&message, 0);
    if (result == ESP_OK) {
        sentId_ = address;
        canCapture.sent(address, extended, values, length);
    }
    vTaskPrioritySet(nullptr, priority);
    xSemaphoreGive(transmitLock_);
    if (result == ESP_OK) {
        ++statistics_.transmittedFrames;
        return true;
    }

    const uint32_t now = millis();
    if (lastTransmitWarningAtMs_ == 0 || now - lastTransmitWarningAtMs_ >= 5000) {
        lastTransmitWarningAtMs_ = now;
        usbLog.printf("CAN: transmit failed: %s\n", esp_err_to_name(result));
    }
    return false;
}

void CanManager::handleAlerts() {
    uint32_t alerts = 0;
    if (twai_read_alerts(&alerts, 0) != ESP_OK) {
        return;
    }

    if (alerts & TWAI_ALERT_RX_QUEUE_FULL) {
        ++statistics_.receiveQueueOverflows;
        const uint32_t now = millis();
        if (lastQueueWarningAtMs_ == 0 ||
            now - lastQueueWarningAtMs_ >= CAN_QUEUE_WARNING_INTERVAL_MS) {
            lastQueueWarningAtMs_ = now;
            usbLog.printf(
                "CAN: receive queue full; frames were lost (overflow events=%lu)\n",
                static_cast<unsigned long>(statistics_.receiveQueueOverflows)
            );
        }
    }

    if (alerts & TWAI_ALERT_TX_FAILED) {
        canCapture.marker("TXFAIL,id=%03lX;n=%lu", static_cast<unsigned long>(sentId_.load()),
                          static_cast<unsigned long>(++failedFrames_));
    }

    if (alerts & TWAI_ALERT_BUS_ERROR) {
        ++statistics_.busErrors;
        statistics_.lastBusErrorAtMs = millis();
    }

    if ((alerts & TWAI_ALERT_ERR_PASS) && faultLogDue(lastErrorPassiveLogAtMs_)) {
        usbLog.println("CAN: controller entered error-passive state");
    }

    if ((alerts & TWAI_ALERT_ABOVE_ERR_WARN) && faultLogDue(lastErrorWarningLogAtMs_)) {
        usbLog.println("CAN: error counters exceeded warning limit");
    }

    if (alerts & TWAI_ALERT_BUS_OFF) {
        ++statistics_.busOffEvents;
        running_ = false;
        logRecoveryResult_ = faultLogDue(lastBusOffLogAtMs_);
        if (logRecoveryResult_) {
            usbLog.printf("CAN: bus-off (event %lu); recovering\n",
                          static_cast<unsigned long>(statistics_.busOffEvents));
        }
    }

    if (alerts & (TWAI_ALERT_BUS_OFF | TWAI_ALERT_BUS_RECOVERED)) {
        recover(true);
    }
}

void CanManager::recover(bool force) {
    // Alerts trigger the next step immediately; the periodic check retries
    // a failed step, otherwise CAN would stay stopped until a reset.
    const uint32_t now = millis();
    if (!force && now - lastRecoveryCheckAtMs_ < CAN_RECOVERY_CHECK_INTERVAL_MS) {
        return;
    }
    lastRecoveryCheckAtMs_ = now;

    twai_status_info_t status{};
    esp_err_t result = twai_get_status_info(&status);
    if (result == ESP_OK) {
        switch (status.state) {
            case TWAI_STATE_BUS_OFF:
                result = twai_initiate_recovery(); // also empties the TX queue
                break;
            case TWAI_STATE_STOPPED:
                result = twai_start(); // empties both queues: no old requests
                running_ = result == ESP_OK;
                break;
            case TWAI_STATE_RUNNING:
                running_ = true;
                break;
            case TWAI_STATE_RECOVERING:
                break; // waits for 128 free sequences on the bus
        }
    }

    if (result != ESP_OK && faultLogDue(lastRecoveryErrorLogAtMs_)) {
        usbLog.printf("CAN: recovery step failed: %s; retrying\n", esp_err_to_name(result));
    }
    if (running_ && logRecoveryResult_) {
        logRecoveryResult_ = false;
        usbLog.println("CAN: bus recovery complete; restart successful");
    }
}
