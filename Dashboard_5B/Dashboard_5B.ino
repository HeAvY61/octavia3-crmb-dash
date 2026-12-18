/*
 * Dashboard_5B
 *
 * Project version: V13.10
 * Car dashboard for the Waveshare ESP32-S3-Touch-LCD-5B, a 1024 x 600 pixel RGB screen. The
 * interface is built with LVGL 8.4. It reads the engine ECU of a Skoda Octavia 3 (2.0 TDI
 * CRMB, EDC17C64) and shows engine speed, road speed, gear, temperatures, DPF and trips.
 *
 * Where things are:
 *   - src/config.h: what each page shows, the menu, the swipes, our own limits;
 *   - src/ui/pages.h: the table of the pages; each page has its own file in src/ui/;
 *   - src/ui_text_ro.h: the Romanian texts; the keys are the English texts of the code;
 *   - src/net/: Wi-Fi, the server for the PC application, installing a new version;
 *   - the .cpp files in src/: the logic, without LVGL, with a PC test in tests/ for each module;
 *   - docs/en (beside the folder of the sketch): what each version brings, the requests and the formulas.
 *
 * The files in src/ui/ are parts of this sketch: each is included once, in the order below,
 * and they share its variables.
 *
 * Safety: the board only reads. Mode 01 goes on 7DF; on 7E0 only 22, 10 03, 3E 80 and 10 01,
 * plus the flow control frames. V13.9 adds six fixed read requests and nothing else: 09 02 on
 * 7DF and 22 F1AD on 7E0, once, to know the car; 22 202F on 714 (instrument cluster) and
 * 22 3816, 22 102B, 22 102C on 7E1 (automatic gearbox), only on the car that needs them. No
 * session and no other service ever goes to 714 or 7E1. With another tester on the bus, or
 * on the Listening page, nothing is sent. The rules and the list of requests are in src/obd/.
 * With no reply of the ECU the screen shows its last real values, grey, with their date.
 * Invented values appear only in the DEMO tour, which the user starts from Settings.
 *
 * Tasks: setup()/loop() and the LVGL task run on CPU1; CAN reception, USB, the card and the
 * network on CPU0. LVGL calls must be made from the LVGL task or between lvgl_port_lock() and
 * lvgl_port_unlock().
 *
 * The stability of the RGB picture depends on the setup below; these rules removed the
 * vertical shift of the interface:
 *   - LVGL starts only after all the pages and the VSYNC callback are ready;
 *   - the RGB bus uses direct mode and a 30-line bounce buffer;
 *   - pages are not moved frame by frame: the swipe is measured directly from the touch
 *     panel and the page is switched at once when the finger is lifted;
 *   - the fixed lines of the gauge are drawn once into PSRAM; LVGL only draws the needle again.
 */

#include <Arduino.h>
#include <atomic>
#include <string.h>
#include <math.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_display_panel.hpp>
#include <esp_system.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#else
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif
#include "src/can_manager.h"
#include "src/can_capture.h"
#include "src/listen_mode.h"
#include "src/loop_step.h"
#include "src/dpf_raw.h"
#include "src/regen_counters.h"
#include "src/regen_history.h"
#include "src/trip_meter.h"
#include "src/duration.h"
#include "src/ui_text.h"
#include "src/screen_shot.h"
#include "src/obd_client.h"
#include "src/obd_extra.h"
#include "src/dpf_analysis.h"
#include "src/gear_estimate.h"
#include "src/module_values.h"
#include "src/vehicle.h"
#include "src/sd_logger.h"
#include "src/usb_files.h"
#include "src/lvgl_v8_port.h"
#include "src/picture_align.h"
#include "fonts/montserrat_bold_96_aa.h"
#include "src/calendar.h"
#include "src/rtc_manager.h"
#include "src/light_sensor.h"
#include "src/config.h"
#include "src/touch_rules.h"
#include "src/dash_values.h"
#include "src/telltales.h"
#include "src/data_mode.h"
#include "src/last_values.h"
#include "src/smooth_needle.h"
#include "src/frame_stats.h"
#include "src/steady_read.h"
#include "src/board_load.h"
#include "src/brightness.h"
#include "src/drag_settle.h"
#include "src/date_editor.h"
#include "src/text_keyboard.h"
#include "src/start_guard.h"
#include "src/engine_state.h"
#include "src/net/network.h"
#include "fonts/montserrat_big.h"
#include "fonts/ui_icons.h"


using namespace esp_panel::drivers;
using namespace esp_panel::board;

constexpr char FIRMWARE_VERSION[] = "V13.10";
// V13.9: 1 = the VIN is written once in the log of events and in the capture, with the car.
// 0 = it is never written anywhere; make, model and year are still read from it.
#ifndef DASH_LOG_VIN
#define DASH_LOG_VIN 1
#endif
// The PC and the board recognise a program file by this text: src/net/firmware_update.h.
constexpr char FIRMWARE_IDENTITY[] = "OCTAVIA3-DASH;board=ws-s3-lcd-5b;version=" "V13.10" ";";
constexpr bool endsWithVersion() {
    constexpr size_t SIZE = sizeof(FIRMWARE_VERSION) - 1, END = sizeof(FIRMWARE_IDENTITY) - 2;
    for (size_t i = 0; i < SIZE; ++i)
        if (FIRMWARE_IDENTITY[END - SIZE + i] != FIRMWARE_VERSION[i]) return false;
    return FIRMWARE_IDENTITY[END - SIZE - 1] == '=' && SIZE < FIRMWARE_VERSION_SIZE;
}
static_assert(endsWithVersion(), "The same version in both");
static_assert(ECU_TASK_PRIORITY > LVGL_PORT_TASK_PRIORITY && ECU_TASK_PRIORITY < 10, "Above the LVGL task, under the CAN one");
static_assert(LOOP_STEP_MS > 0 && 50 % LOOP_STEP_MS == 0, "The 50 ms between two requests must stay 50");
// Touch rectangle. The type comes before the first function because
// Arduino puts the automatically generated prototypes there.
struct HitArea { lv_coord_t x1, y1, x2, y2; };
// Trip and regenerations, as shown on their pages.
struct JourneyView {
    TripData trips[TripHistory::TRIPS]; // now, A, B
    TripHistoryData history;
    bool hasFuelNow = false, fuelPerHour = false, fuelNowLimit = false, hasAmbient = false;
    float fuelNow = 0, ambientC = 0;
    RegenData regens;
    uint32_t sinceM = RegenRecord::UNKNOWN, sinceS = RegenRecord::UNKNOWN;
};

// The interface, split by page. The order matters: each file uses what is above it.
#include "src/ui/globals.h"
#include "src/ui/events.h"
#include "src/ui/vehicle.h"
#include "src/ui/widgets.h"
#include "src/ui/mode.h"
#include "src/ui/values.h"
#include "src/ui/exhaust.h"
#include "src/ui/exhaust_simple.h"
#include "src/ui/gauge.h"
#include "src/ui/dash.h"
#include "src/ui/car.h"
#include "src/ui/motor.h"
#include "src/ui/trip.h"
#include "src/ui/status.h"
#include "src/ui/board.h"
#include "src/ui/listen.h"
#include "src/ui/card.h"
#include "src/ui/menu.h"
#include "src/ui/clock.h"
#include "src/ui/light.h"
#include "src/ui/settings.h"
#include "src/ui/journey.h"
#include "src/ui/places.h"
#include "src/ui/datetime.h"
#include "src/ui/connection.h"
#include "src/ui/networks.h"
#include "src/ui/keyboard.h"
#include "src/ui/pages.h"
#include "src/ui/header.h"
#include "src/ui/navigation.h"
#include "src/ui/capture.h"
#include "src/ui/shot.h"
#include "src/ui/sdlog.h"
#include "src/ui/guard.h"
#include "src/ui/network.h"
#include "src/ui/build_ui.h"

/*
 * Initialisation runs once after power-on or RESET. The order matters:
 * board and LCD first, then the LVGL port, then the interface.
 */
#ifdef SET_LOOP_TASK_STACK_SIZE // of the ESP32 core. Measured: at most 2.7 KB used
SET_LOOP_TASK_STACK_SIZE(8 * 1024);
#endif

void setup(void){
    // First, so that START is record number 0. The USB task opens Serial; from here
    // on all text goes through usbLog.
    capture_boot = esp_random();
    if (!canCapture.beginBoard()) {
        Serial.begin(115200);
        Serial.println("Capture: no PSRAM; no USB output");
    }
    canCapture.marker("START,fmt=1;fw=%s;boot=%08lX;reset=%s", FIRMWARE_VERSION,
                      static_cast<unsigned long>(capture_boot), reset_reason_name(esp_reset_reason()));

    // A start that does not end well must not stay so: see src/start_guard.h.
    begin_guard();
    xTaskCreatePinnedToCore(guard_task, "guard", 4096, nullptr, 2, nullptr, 0);

    usbLog.println(FIRMWARE_IDENTITY);
    usbLog.println("Initializing board");
    static Board board;
    if (!board.init()) {
        usbLog.println("Board initialization failed");
        return start_failed(StartFailure::Board);
    }
    auto lcd = board.getLCD();
    if (lcd == nullptr) {
        usbLog.println("Board has no LCD");
        return start_failed(StartFailure::Board);
    }

#if LVGL_PORT_AVOID_TEARING_MODE
    // Anti-tearing uses several frame buffers for a stable image.
    lcd->configFrameBufferNumber(LVGL_PORT_DISP_BUFFER_NUM);
#if ESP_PANEL_DRIVERS_BUS_ENABLE_RGB && CONFIG_IDF_TARGET_ESP32S3
    auto lcd_bus = lcd->getBus();
    /**
     * The RGB screen needs a lot of PSRAM bandwidth. The bounce buffer temporarily
     * moves lines of pixels through SRAM to keep the RGB transfer going.
     */
    if (lcd_bus->getBasicAttributes().type == ESP_PANEL_BUS_TYPE_RGB) {
        static_cast<BusRGB *>(lcd_bus)->configRGB_BounceBufferSize(lcd->getFrameWidth() * PictureAlign::LINES_PER_BLOCK);
    }
#endif
#endif
    if (!board.begin()) {
        usbLog.println("Board startup failed");
        return start_failed(StartFailure::Board);
    }
    active_board = &board;
#if DASH_BUZZER_OUTPUT_INSTALLED
    // The safe state is applied before the first touch command.
    if (!board.getIO_Expander()->getBase()->digitalWrite(BUZZER_CH422G_OUTPUT, 0))
        usbLog.println("Buzzer: DO0 initialization failed");
#endif
#if DASH_SD_LOG
    // The only SPI device on the board: CS goes low once and stays low. The edge
    // before that ends a command left in the card by a reset in the middle of a write.
    auto sdSelect = board.getIO_Expander()->getBase();
    if (!sdSelect->digitalWrite(SD_CS_CH422G_OUTPUT, 1) || !sdSelect->digitalWrite(SD_CS_CH422G_OUTPUT, 0))
        usbLog.println("SD: chip select failed; logging disabled");
    else if (!sdLogger.begin(capture_boot))
        usbLog.println("SD: logger start failed; logging disabled");
#endif
    settings_preferences_ready = settings_preferences.begin("dash5b", false);
    if (settings_preferences_ready) {
        buzzer_enabled = settings_preferences.getBool("buzzer", true);
        extended_session_enabled = settings_preferences.getBool("session", true);
        setLanguage(settings_preferences.getUChar("lang", 0) == static_cast<uint8_t>(Language::En) ? Language::En : Language::Ro);
        restore_brightness();
        restore_places();
        if (settings_preferences.isKey("dpfraw0")) dpf_raw_offset.restore(settings_preferences.getShort("dpfraw0", 0));
        restore_journey();
    }
    begin_backlight();
#if DASH_LIGHT_SENSOR_BACKEND != 0
    usbLog.printf("Light sensor: %s %s\n", lightSensor.backendName(), lightSensor.begin() ? "detected" : "absent; the clock decides");
#endif

    const esp_reset_reason_t resetReason = esp_reset_reason();
    current_reset_reason = resetReason;
    begin_clock(resetReason == ESP_RST_POWERON);

    char startText[64];
    snprintf(startText, sizeof(startText), "Firmware %s, reset %s", FIRMWARE_VERSION, reset_reason_name(resetReason));
    log_event("START", startText);
    log_guard_restarts();

    // Installing TWAI can briefly block the core while it allocates the
    // interrupt. It is finished before the LVGL task starts, so the first
    // frame can be drawn without competing with the CAN initialisation.
    usbLog.println("Initializing CAN/TWAI");
    if (!canManager.begin()) {
        usbLog.println("CAN: initialization failed; dashboard remains available");
    }
    canManager.setFrameHandler([](const CanFrameData &frame) {
        if (!frame.remoteRequest) {
            obdClient.onFrame(frame.address, frame.extended, frame.values, frame.length, frame.receivedAtMs);
        }
    });
    // The VCDS lines reach the log even when the ECU does not reply to us.
    obdClient.setLog([](const char *line) {
        usbLog.println(line);
        log_event(strncmp(line, "VCDS", 4) == 0 ? "VCDS" :
                  strncmp(line, "Session", 7) == 0 ? "SESSION" :
                  strncmp(line, "MODULE", 6) == 0 ? "MODULE" : "UDS", line);
    });
    obdClient.begin([](uint32_t id, const uint8_t *data, uint8_t length) {
        return canManager.transmit(id, data, length);
    }, millis());
    listenMode.begin(obdClient,
                     [](bool listen) { canManager.requestMode(listen ? CanMode::Listen : CanMode::Normal); },
                     []() { return canManager.modeReady(); });
    // DPF and EGT are read rarely in the background, with or without a
    // card: without these reads a regeneration cannot be noticed from Dash.
    obdClient.setBackground(true);
    // 01 8B for the verdict and the new values of the log, one request each second.
    obdClient.setExtras(true);
    // V13.3: one more each second, only for the log on the card and for the PC.
    obdClient.setStudy(true);
    // V13.9: who the car is, and the oil, gear and clutch temperatures where the engine ECU has none.
    obdClient.setModuleReads(true);
    // It can be turned off in Settings.
    obdClient.setExtendedSession(extended_session_enabled);

    beginNetworkMemory();
    usbLog.println("Initializing LVGL");
    usbLog.printf("Memory before LVGL: internal=%lu, PSRAM=%lu\n",
                  static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                  static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    if (!lvgl_port_init(lcd, board.getTouch())) {
        usbLog.println("LVGL initialization failed");
        return start_failed(StartFailure::Lvgl);
    }
    usbLog.println("Creating UI");
    // The LVGL API is not thread-safe. Access is locked while the UI is built.
    if (!lvgl_port_lock(-1)) {
        usbLog.println("Could not lock LVGL");
        return start_failed(StartFailure::Lvgl);
    }
    data_mode.begin(millis());
    Build_UI();
    lv_mem_monitor_t uiMemory;
    lv_mem_monitor(&uiMemory);
    usbLog.printf("LVGL: free after UI=%lu bytes, largest block=%lu\n",
                  static_cast<unsigned long>(uiMemory.free_size),
                  static_cast<unsigned long>(uiMemory.free_biggest_size));
    lvgl_port_unlock();
    lvgl_available = true;
    usbLog.println("UI ready; starting LVGL render task");
    if (!lvgl_port_start()) {
        usbLog.println("LVGL render task start failed");
        return start_failed(StartFailure::Lvgl);
    }

    begin_network();
    usb_files.begin(sdLogger.reader(), []() -> bool { return engine_is_off; }, [] { sdLogger.wake(); });
    usbGuest = &usb_files;

    // From here on loop() can interrupt the drawing, for the requests to the ECU. It works in
    // short steps and sleeps after each one. What both tasks use is in docs/en/V13.1.md.
    vTaskPrioritySet(nullptr, ECU_TASK_PRIORITY);

    // Blocked for 5 s, loop() or the LVGL task (src/lvgl_v8_port.cpp) restarts the board: the
    // watchdog of the ESP32 looks only at CPU0 by itself, and both are on CPU1.
    enableLoopWDT();
    setup_finished = true;
}

/*
 * The interface is run by the task created in lvgl_v8_port.cpp. The CAN
 * manager empties the queue filled by the "can_rx" task; ObdClient gets
 * every frame and sends the next read request when its turn comes.
 */
void loop(void){
    ++ecu_beats;
    canManager.process();
    // In listening mode ObdClient still hears the bus, but is never asked to send.
    if (listenMode.poll(millis(), extended_session_enabled)) obdClient.poll(millis());
    update_capture();
    update_dpf_raw_offset();
    update_ecu_regen();
    update_journey();
    update_vehicle();
    update_gear_estimate();
    update_rtc();
    update_network();
#if DASH_SD_LOG
    update_sd_log();
#endif
    vTaskDelay(pdMS_TO_TICKS(untilNextStep(millis(), LOOP_STEP_MS)));
}
