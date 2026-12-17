#ifdef ARDUINO

#include "network.h"

#include <Arduino.h>
#include <esp_core_dump.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_wifi.h>
#include <mdns.h>
#include <memory>
#include <new>
#include <sys/time.h>

#include "../config.h"
#include "../sd_logger.h"
#include "net_memory.h"
#include "server.h"

/*
 * The board side of NetworkCore: the radio, the flash, the time and the network task. The Wi-Fi
 * driver is used directly, without the WiFi library of Arduino, so that it keeps nothing in the
 * flash and tries again only when src/net/wifi_link.cpp asks it to.
 */
namespace {

constexpr uint32_t TASK_STACK = 5120; // writes in the flash, so it must be internal
constexpr UBaseType_t TASK_PRIORITY = 2;
constexpr BaseType_t TASK_CORE = 0;
constexpr uint32_t STEP_MS = 100;

// ---- The radio ---------------------------------------------------------------

class Radio final : public WifiRadio {
public:
    bool start() override {
        if (!ready_) {
            const esp_err_t loop = esp_event_loop_create_default();
            ready_ = esp_netif_init() == ESP_OK && (loop == ESP_OK || loop == ESP_ERR_INVALID_STATE) &&
                     esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onWifi, this) == ESP_OK &&
                     esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, onAddress, this) == ESP_OK;
            if (!ready_) return false;
        }
        wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
        config.nvs_enable = 0; // the driver stores nothing
        // Fewer than usual: these take fast memory, and only one PC speaks with the board.
        config.static_rx_buf_num = 4;
        config.static_tx_buf_num = 4;
        config.rx_ba_win = 6;
        if (failed("init", esp_wifi_init(&config))) return false;
        interface_ = esp_netif_create_default_wifi_sta();
        if (interface_ != nullptr) esp_netif_set_hostname(interface_, NETWORK_NAME);
        if (interface_ != nullptr && !failed("storage", esp_wifi_set_storage(WIFI_STORAGE_RAM)) && !failed("mode", esp_wifi_set_mode(WIFI_MODE_STA)) &&
            !failed("country", esp_wifi_set_country_code(WIFI_COUNTRY, true)) && !failed("start", esp_wifi_start()))
            return true;
        stop();
        return false;
    }
    void stop() override {
        state_ = RadioState::Idle;
        esp_wifi_stop();
        if (interface_ != nullptr) esp_netif_destroy_default_wifi(interface_);
        interface_ = nullptr;
        esp_wifi_deinit();
    }
    bool search() override {
        searched_ = false;
        return esp_wifi_scan_start(nullptr, false) == ESP_OK;
    }
    int found(SeenNetwork *out, int max) override {
        if (!searched_) return SEARCHING;
        constexpr uint16_t RECORDS = 24; // the strongest
        uint16_t count = RECORDS;
        std::unique_ptr<wifi_ap_record_t[]> records(new (std::nothrow) wifi_ap_record_t[RECORDS]);
        if (records == nullptr || esp_wifi_scan_get_ap_records(&count, records.get()) != ESP_OK) {
            esp_wifi_clear_ap_list();
            return FAILED;
        }
        int used = 0;
        for (uint16_t i = 0; i < count && used < max; ++i, ++used) {
            strlcpy(out[used].name, reinterpret_cast<const char *>(records[i].ssid), sizeof(out[used].name));
            out[used].rssi = records[i].rssi;
            out[used].locked = records[i].authmode != WIFI_AUTH_OPEN;
        }
        return used;
    }
    void join(const char *name, const char *password) override {
        wifi_config_t config = {};
        memcpy(config.sta.ssid, name, strnlen(name, sizeof(config.sta.ssid)));
        memcpy(config.sta.password, password, strnlen(password, sizeof(config.sta.password)));
        config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN; // the strongest router with this name
        config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
        config.sta.threshold.authmode = password[0] == '\0' ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
        config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
        config.sta.pmf_cfg.capable = true;
        state_ = RadioState::Trying;
        const bool started = esp_wifi_set_config(WIFI_IF_STA, &config) == ESP_OK && esp_wifi_connect() == ESP_OK;
        memset(&config, 0, sizeof(config));
        if (!started) state_ = RadioState::Lost;
    }
    void leave() override {
        state_ = RadioState::Idle;
        esp_wifi_disconnect();
    }
    RadioState state() override { return state_; }
    void address(char (&text)[16], int8_t &rssi) {
        esp_netif_ip_info_t info = {};
        if (interface_ != nullptr && esp_netif_get_ip_info(interface_, &info) == ESP_OK) snprintf(text, sizeof(text), IPSTR, IP2STR(&info.ip));
        wifi_ap_record_t router;
        if (esp_wifi_sta_get_ap_info(&router) == ESP_OK) rssi = router.rssi;
    }

private:
    static bool failed(const char *step, esp_err_t error) {
        if (error != ESP_OK)
            usbLog.printf("Wi-Fi %s: %s; internal memory %lu, largest block %lu\n", step, esp_err_to_name(error),
                          static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                          static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
        return error != ESP_OK;
    }
    // From the event task of the system.
    static void onWifi(void *context, esp_event_base_t, int32_t id, void *data) {
        Radio &self = *static_cast<Radio *>(context);
        if (id == WIFI_EVENT_SCAN_DONE) self.searched_ = true;
        if (id != WIFI_EVENT_STA_DISCONNECTED) return;
        const uint8_t reason = static_cast<wifi_event_sta_disconnected_t *>(data)->reason;
        if (reason == WIFI_REASON_ASSOC_LEAVE) return; // our own leave(), perhaps after the next join()
        RadioState was = RadioState::Joined;
        if (self.state_.compare_exchange_strong(was, RadioState::Lost) || was != RadioState::Trying) return;
        switch (reason) {
            case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
            case WIFI_REASON_HANDSHAKE_TIMEOUT:
            case WIFI_REASON_AUTH_FAIL:
            case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: // an open one that now asks for a password, or the reverse
                self.state_.compare_exchange_strong(was, RadioState::WrongPassword);
                break;
            case WIFI_REASON_NO_AP_FOUND:
            case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
                self.state_.compare_exchange_strong(was, RadioState::NotFound);
                break;
            default: esp_wifi_connect(); // a weak signal; WifiLink says when it is enough
        }
    }
    static void onAddress(void *context, esp_event_base_t, int32_t id, void *) {
        Radio &self = *static_cast<Radio *>(context);
        RadioState was = RadioState::Trying;
        if (id == IP_EVENT_STA_GOT_IP) self.state_.compare_exchange_strong(was, RadioState::Joined);
        was = RadioState::Joined;
        if (id == IP_EVENT_STA_LOST_IP) self.state_.compare_exchange_strong(was, RadioState::Lost);
    }

    bool ready_ = false;
    esp_netif_t *interface_ = nullptr;
    std::atomic<RadioState> state_{RadioState::Idle};
    std::atomic<bool> searched_{false};
};

// ---- The flash ---------------------------------------------------------------

// The last two sectors of the data partition; the dashboard does not use the rest of it.
// The flash and the picture share the same bus, and the screen needs new lines each 2.4 ms. A write
// of 1 KB takes 3 ms, so it goes in small pieces, with time for the screen between them.
class Sectors final : public FlashSectors {
public:
    bool picture = false; // there is one to look after
    bool begin() {
        area_ = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, nullptr);
        return area_ != nullptr && area_->size >= 2 * SECTOR;
    }
    bool read(uint8_t sector, size_t at, void *out, size_t size) override {
        return inPieces(size, READ_PIECE, 1, [&](size_t from, size_t piece) {
            return esp_partition_read(area_, start(sector) + at + from, static_cast<uint8_t *>(out) + from, piece) == ESP_OK;
        });
    }
    bool write(uint8_t sector, size_t at, const void *data, size_t size) override {
        return inPieces(size, WRITE_PIECE, 3, [&](size_t from, size_t piece) {
            return esp_partition_write(area_, start(sector) + at + from, static_cast<const uint8_t *>(data) + from, piece) == ESP_OK;
        });
    }
    bool erase(uint8_t sector) override { return esp_partition_erase_range(area_, start(sector), SECTOR) == ESP_OK; }

private:
    static constexpr size_t READ_PIECE = 256, WRITE_PIECE = 64;

    template <typename Work> bool inPieces(size_t size, size_t most, uint32_t restMs, Work work) {
        for (size_t from = 0; from < size; from += most) {
            if (!work(from, size - from < most ? size - from : most)) return false;
            if (picture) vTaskDelay(pdMS_TO_TICKS(restMs));
        }
        return true;
    }
    size_t start(uint8_t sector) const { return area_->size - (2U - sector) * SECTOR; }
    const esp_partition_t *area_ = nullptr;
};

class ProgramSlot final : public FirmwareSlot {
public:
    uint32_t room() override {
        const esp_partition_t *place = esp_ota_get_next_update_partition(nullptr);
        return place == nullptr ? 0 : place->size;
    }
    char *hold(uint32_t bytes) override {
        held_ = static_cast<char *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
        return held_;
    }
    void letGo() override {
        heap_caps_free(held_);
        held_ = nullptr;
    }
    // The task that received the program has its stack in the PSRAM, which cannot be reached
    // while the flash is written: the writing has its own task, only for this time.
    bool install(uint32_t bytes) override {
        bytes_ = bytes;
        written_ = false;
        ended_ = xSemaphoreCreateBinary();
        if (ended_ == nullptr) return false;
        const bool started = xTaskCreatePinnedToCore([](void *slot) { static_cast<ProgramSlot *>(slot)->write(); vTaskDelete(nullptr); },
                                                     "install", INSTALL_STACK, this, TASK_PRIORITY, nullptr, TASK_CORE) == pdPASS;
        if (started) xSemaphoreTake(ended_, portMAX_DELAY);
        vSemaphoreDelete(ended_);
        return started && written_;
    }
    bool (*screenDark)() = nullptr;

private:
    static constexpr uint32_t INSTALL_STACK = 4096, DARK_WAIT_MS = 10000, STEP = 4096;
    static constexpr uint32_t REST_MS = 10; // after each step, for the screen task and loop(), which stand still during it

    void write() {
        for (uint32_t begun = millis(); !screenDark() && millis() - begun < DARK_WAIT_MS;) vTaskDelay(pdMS_TO_TICKS(50));
        const esp_partition_t *place = esp_ota_get_next_update_partition(nullptr);
        esp_ota_handle_t handle = 0;
        // From the internal memory the driver writes whole pages; from the PSRAM it takes a few bytes at a time.
        const std::unique_ptr<char, decltype(&heap_caps_free)> part(static_cast<char *>(heap_caps_malloc(STEP, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)), heap_caps_free);
        // Each sector is erased just before it is written: erasing all of it at once takes seconds.
        if (place != nullptr && part != nullptr && esp_ota_begin(place, OTA_WITH_SEQUENTIAL_WRITES, &handle) == ESP_OK) {
            bool good = true;
            for (uint32_t at = 0; good && at < bytes_; at += STEP) {
                const uint32_t size = min(STEP, bytes_ - at);
                memcpy(part.get(), held_ + at, size);
                good = esp_ota_write(handle, part.get(), size) == ESP_OK;
                vTaskDelay(pdMS_TO_TICKS(REST_MS));
            }
            if (!good) esp_ota_abort(handle);
            written_ = good && esp_ota_end(handle) == ESP_OK && esp_ota_set_boot_partition(place) == ESP_OK;
        }
        xSemaphoreGive(ended_);
    }

    char *held_ = nullptr;
    uint32_t bytes_ = 0;
    bool written_ = false;
    SemaphoreHandle_t ended_ = nullptr;
};

// ---- The rest ----------------------------------------------------------------

std::atomic<bool> timeCame{false};
std::atomic<uint32_t> timeUtc{0}, timeAtMs{0};

class BoardPlatform final : public NetPlatform {
public:
    void begin(const NetworkHooks &hooks) {
        hooks_ = hooks;
        slot_.screenDark = hooks.screenDark;
        sectors_.picture = true;
        crash_ = esp_core_dump_image_check() == ESP_OK;
    }
    void beginMemory() { memory_.begin(sectors_.begin() ? &sectors_ : nullptr); }
    void setApi(Api &api) { server_ = new (std::nothrow) NetServer(api); }

    WifiRadio &radio() override { return radio_; }
    NetMemory &memory() override { return memory_; }
    FirmwareSlot &slot() override { return slot_; }
    uint32_t now() override { return millis(); }
    void sleep(uint32_t ms) override { vTaskDelay(pdMS_TO_TICKS(ms)); }
    void random(uint8_t *out, size_t size) override { esp_fill_random(out, size); }
    bool startServer() override {
        if (mdns_init() == ESP_OK) mdns_hostname_set(NETWORK_NAME); // octavia-dash.local
        return server_ != nullptr && server_->start();
    }
    void stopServer() override {
        if (server_ != nullptr) server_->stop();
        mdns_free();
        endTime();
    }
    void fast(bool on) override { esp_wifi_set_ps(on ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM); }
    void address(char (&text)[16], int8_t &rssi) override { radio_.address(text, rssi); }
    void askTime() override {
        endTime();
        timeCame = false;
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(TIME_SERVER);
        config.wait_for_sync = false;
        config.sync_cb = [](struct timeval *time) {
            if (static_cast<uint32_t>(time->tv_sec) < UNIX_TO_2000) return;
            timeUtc = static_cast<uint32_t>(time->tv_sec) - UNIX_TO_2000;
            timeAtMs = millis() - static_cast<uint32_t>(time->tv_usec / 1000);
            timeCame = true;
        };
        asking_ = esp_netif_sntp_init(&config) == ESP_OK;
    }
    bool takeTime(uint32_t &utc, uint32_t &atMs) override {
        if (!timeCame.exchange(false)) return false;
        utc = timeUtc;
        atMs = timeAtMs;
        endTime();
        return true;
    }
    void facts(BoardStatus &status) override {
        status.crash = crash_;
        const SectorMemory::State store = memory_.lastState();
        status.storeLeft = store.left;
        status.storeFree = store.free;
        status.storeErases = store.erases;
        status.heapFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        status.heapMin = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
        status.psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        hooks_.facts(status);
    }
    bool engineOff() override { return hooks_.engineOff(); }
    void wakeCard() override { sdLogger.wake(); }
    void restart() override { esp_restart(); }
    void log(const char *type, const char *text) override { hooks_.log(type, text); }

private:
    void endTime() {
        if (asking_) esp_netif_sntp_deinit();
        asking_ = false;
    }

    NetworkHooks hooks_ = {};
    Radio radio_;
    Sectors sectors_;
    SectorMemory memory_;
    ProgramSlot slot_;
    NetServer *server_ = nullptr;
    bool asking_ = false, crash_ = false;
};

BoardPlatform platform;
struct Start {
    uint32_t boot, built;
    bool trial;
} starting;

void networkTask(void *context) {
    auto &core = *static_cast<NetworkCore *>(context);
    for (TickType_t woke = xTaskGetTickCount();; xTaskDelayUntil(&woke, pdMS_TO_TICKS(STEP_MS))) core.poll();
}

} // namespace

void beginNetworkMemory() { platform.beginMemory(); }

NetworkCore *beginNetwork(const char *version, uint32_t boot, uint32_t built, bool trial, const NetworkHooks &hooks) {
    static NetworkCore core(platform, sdLogger.reader(), canCapture, version);
    platform.begin(hooks);
    platform.setApi(core.api());
    core.begin(boot, built, TIME_ZONE_HOURS, TIME_SUMMER_EU, trial);
    return xTaskCreatePinnedToCore(networkTask, "net", TASK_STACK, &core, TASK_PRIORITY, nullptr, TASK_CORE) == pdPASS ? &core : nullptr;
}

#endif // ARDUINO
