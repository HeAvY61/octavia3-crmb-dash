#pragma once

#include <Arduino.h>
#include <atomic>

/*
 * CAN/TWAI configuration for the Waveshare ESP32-S3-Touch-LCD-5B.
 *
 * The board uses GPIO15 for CANTX and GPIO16 for CANRX.
 * The speed is set to 500 kbit/s in can_manager.cpp.
 *
 * NORMAL mode: the controller acknowledges frames
 * (ACK) and transmits the OBD read requests built by ObdClient.
 *
 * V12.4: the mode changes at run time with requestMode(). The TWAI driver
 * belongs to one task, "can_rx" on CPU0: it installs it, empties its queue,
 * handles alerts and recovery, and reinstalls it for another mode. Every frame
 * goes to the capture stream at once; the copy for ObdClient waits in a queue
 * until process() is called from loop(), because ObdClient is not thread-safe.
 */
enum class CanMode : uint8_t { Normal, Listen };

// 1: the time also appears on serial, every second. The CAN
// frames are in the capture stream anyway (src/can_capture.h).
#ifndef DASH_SERIAL_DEBUG
#define DASH_SERIAL_DEBUG 0
#endif

constexpr uint8_t CAN_FRAME_MAX_VALUES = 8;

/*
 * Generic representation of a received frame.
 *
 * address  = the 11- or 29-bit CAN identifier;
 * length   = the number of valid bytes;
 * values[] = the raw bytes, not decoded yet.
 */
struct CanFrameData {
    uint32_t address;
    uint8_t length;
    uint8_t values[CAN_FRAME_MAX_VALUES];
    bool extended;
    bool remoteRequest;
    uint32_t receivedAtMs;
};

struct CanStatistics {
    uint32_t receivedFrames;
    uint32_t transmittedFrames;
    uint32_t receiveQueueOverflows; // driver queue or the queue towards loop()
    uint32_t busErrors;
    uint32_t lastBusErrorAtMs;
    uint32_t busOffEvents;
    uint32_t lastFrameAtMs;
};

using CanFrameHandler = void (*)(const CanFrameData &frame);

class CanManager {
public:
    // Starts the receive task and waits for the first installation of the driver.
    bool begin();
    // Hands the received frames to the frame handler. Only from loop().
    void process();
    // One turn of the receive task; waits at most waitMs for a frame.
    void service(uint32_t waitMs);

    // From loop(). In Listen the controller is in LISTEN_ONLY: no frame and no
    // ACK leaves the board. transmit() refuses from the moment of the request.
    void requestMode(CanMode mode) { wanted_ = mode; }
    // The driver runs in the requested mode.
    bool modeReady() const { return running_ && installed_ && active_ == wanted_; }

    bool isRunning() const;
    void setFrameHandler(CanFrameHandler handler);
    const CanStatistics &statistics() const;

    /*
     * Transmission is refused in Listen mode. The frame is sent
     * only once (single-shot): with no car connected it does not
     * keep being retransmitted. Retrying is up to ObdClient.
     */
    bool transmit(uint32_t address, const uint8_t *values, uint8_t length, bool extended = false);

private:
    static constexpr uint32_t QUEUE_LENGTH = 256; // frames waiting for loop(); power of two

    bool install(CanMode mode);
    bool uninstall();
    void changeMode();
    int takeFrame(uint32_t waitMs); // esp_err_t of twai_receive()
    void handleAlerts();
    // Brings the controller back into service after bus-off, based on the driver state.
    void recover(bool force);
    void readCounters();

    std::atomic<CanMode> wanted_{CanMode::Normal};
    std::atomic<CanMode> active_{CanMode::Normal};
    std::atomic<bool> installed_{false};
    std::atomic<bool> running_{false};
    std::atomic<uint32_t> attempts_{0};
    SemaphoreHandle_t transmitLock_ = nullptr; // transmit() against a driver reinstall
    uint32_t attemptMs_ = 0;
    uint32_t statMs_ = 0;
    uint32_t seenLost_ = 0;      // driver counters already added to the capture counters
    uint32_t seenBusErrors_ = 0; // they restart from 0 with the driver
    std::atomic<uint32_t> sentId_{0};
    uint32_t failedFrames_ = 0;

    // Receive task -> loop(), one producer and one consumer.
    CanFrameData *queue_ = nullptr;
    std::atomic<uint32_t> queueHead_{0};
    std::atomic<uint32_t> queueTail_{0};

    uint32_t lastQueueWarningAtMs_ = 0;
    uint32_t lastTransmitWarningAtMs_ = 0;
    uint32_t lastErrorPassiveLogAtMs_ = 0;
    uint32_t lastErrorWarningLogAtMs_ = 0;
    uint32_t lastBusOffLogAtMs_ = 0;
    uint32_t lastRecoveryErrorLogAtMs_ = 0;
    uint32_t lastRecoveryCheckAtMs_ = 0;
    bool logRecoveryResult_ = false;
    CanFrameHandler frameHandler_ = nullptr;
    CanStatistics statistics_{};
};

extern CanManager canManager;
