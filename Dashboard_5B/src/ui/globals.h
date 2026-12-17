#pragma once
// Objects and states used by several pages. Included once, from the sketch, in the order given there.

NetworkCore *network = nullptr; // from the end of setup(); nullptr = no memory for it
ListenMode listenMode; // "Ascultare": requested from LVGL, carried out in loop().
ObdClient obdClient;  // OBD requests from loop(); the LVGL task only reads the values.

bool buzzer_enabled = true;
bool extended_session_enabled = true;
BrightnessLevels brightness;
SlotChoice main_page_places; // what the main page shows, chosen in Settings
Preferences settings_preferences;
bool settings_preferences_ready = false;
#ifndef DASH_BUZZER_OUTPUT_INSTALLED
#define DASH_BUZZER_OUTPUT_INSTALLED 0
#endif
constexpr uint8_t BUZZER_CH422G_OUTPUT = 8; // OC0 -> DO0; the transistor stage is on the board.
constexpr uint8_t SD_CS_CH422G_OUTPUT = 4;  // EXIO4 -> CS of the microSD card, active low.
Board *active_board = nullptr;
bool buzzer_pulse_active = false;
uint32_t buzzer_pulse_started_ms = 0;
lv_obj_t *pages[PAGE_COUNT] = {};
// There is a single header and a single footer, above the visible page.
lv_obj_t *header_bar = nullptr;
lv_obj_t *header_title = nullptr;
lv_obj_t *header_left = nullptr;   // "Back", or "Menu": see menu_on_the_left(); hidden on the main page
lv_obj_t *header_right = nullptr;  // "Home", or "Menu" on the main page
lv_obj_t *header_flame = nullptr;  // on the other pages: the regeneration light of the main page
lv_obj_t *header_lights[TELLTALE_COUNT] = {}; // on the main page, in place of the title
lv_obj_t *message_bar = nullptr;   // the message of the main page, over the footer
lv_obj_t *message_text = nullptr;
lv_obj_t *footer_can_label = nullptr;
lv_obj_t *footer_clock_label = nullptr;
// Raw DPF pressure, in the rows "Presiune diferentiala" (differential pressure) and "Offset presiune" (pressure offset).
DpfRawOffset dpf_raw_offset;
lv_obj_t *dpf_raw_corrected = nullptr;
lv_obj_t *dpf_raw_captions[2] = {};
// Picture of the screen: the small button in the footer and the copy of the pixels.
lv_obj_t *shot_button = nullptr;
lv_obj_t *shot_button_text = nullptr;
bool shot_button_enabled = false; // Settings; not stored, and off again after a while
uint32_t shot_button_used_ms = 0;
constexpr uint32_t SHOT_BUTTON_MS = 600000; // off 10 minutes after the last use
bool shot_requested = false;      // only in the LVGL task
uint16_t *shot_pixels = nullptr;  // allocated at the first picture, then kept
// The Listening page ("Ascultare").
lv_obj_t *listen_title = nullptr;
lv_obj_t *listen_values = nullptr;
lv_obj_t *listen_button = nullptr;
lv_obj_t *listen_button_text = nullptr;
lv_obj_t *capture_button = nullptr;
lv_obj_t *capture_button_text = nullptr;
uint32_t capture_boot = 0;             // random number of this start, in START and INFO
volatile bool capture_switch = false;  // "Captura" in normal mode; not stored
volatile bool capture_rtc_set = false; // the user set the clock: write an RTC marker
// Written in loop(), shown on the page.
volatile uint32_t capture_rate = 0;       // received frames per second
volatile uint32_t listen_started_ms = 0;
volatile uint32_t listen_base_frames = 0, listen_base_lost = 0, listen_base_usb = 0, listen_base_card = 0;
// The DPF (first 7 rows) and EGT (last 3) tables, in DpfRow order.
lv_obj_t *exhaust_values[DPF_ROW_COUNT] = {};
lv_obj_t *exhaust_notes[DPF_ROW_COUNT] = {};
lv_obj_t *dpf_ash_volume_label = nullptr;
lv_obj_t *dpf_verdict_band = nullptr;
lv_obj_t *dpf_verdict_title = nullptr;
lv_obj_t *dpf_verdict_lines[2] = {};
lv_obj_t *dpf_verdict_note = nullptr;
DpfVerdictFilter dpf_verdict_filter; // only in the LVGL task or under the mutex
// Trips and regenerations. Counted in loop(); the pages show a copy.
constexpr uint8_t REGEN_COLUMN_COUNT = 6;
lv_obj_t *regen_columns[REGEN_COLUMN_COUNT] = {};
lv_obj_t *regen_summary = nullptr, *regen_soot = nullptr;
// Now (starts again by itself), A and B (only from their button). Only in loop().
TripMeter trip_meters[TripHistory::TRIPS] = {TripMeter(true), TripMeter(false), TripMeter(false)};
TripHistory trip_history;     // only in loop()
LastValues last_values;       // written in loop() while the ECU answers, read in the LVGL task while it does not
FuelNow fuel_now;             // only in loop()
FuelPair fuel_pair;           // only in loop()
RegenHistory regen_history;   // only in loop()
RegenCounters regen_counters; // only in loop()
std::atomic<uint8_t> trip_resets_requested{0}; // one bit for each trip
constexpr uint8_t CLEAR_TRIPS = 1, CLEAR_REGENERATIONS = 2;
std::atomic<uint8_t> history_clears_requested{0}; // from the Card page; done in loop()
JourneyView journey_view;     // written in loop(), read in the LVGL task, under the lock
portMUX_TYPE journey_mux = portMUX_INITIALIZER_UNLOCKED;
uint8_t current_page_index = PAGE_DASH;
uint8_t page_origin[PAGE_COUNT] = {}; // where "Back" leads from each page

// On a page opened from the main one "Back" would do the same as "Home": "Menu" takes its place.
bool menu_on_the_left(uint8_t page) { return page != PAGE_MENU && page_origin[page] == PAGE_DASH; }
FrameStats frame_stats; // written in the LVGL task; the log reads perSecond(), a single number
// Software clock synchronised from the PCF85063. The RTC remains the
// reference, while LVGL works out the seconds between hardware reads with
// millis(). Access to this shared structure takes only a few instructions.
portMUX_TYPE rtc_clock_mux = portMUX_INITIALIZER_UNLOCKED;
uint32_t rtc_clock_base_seconds = 0;
uint32_t rtc_clock_base_millis = 0;
bool rtc_clock_base_valid = false;
// Hardware clock check: two reads at least 3 s apart.
volatile bool rtc_check_restart = true; // at startup and after the time is set
bool rtc_check_second_read = false;     // first read done, the comparison follows
volatile bool rtc_stopped = false;
constexpr uint32_t RTC_ADVANCE_CHECK_MS = 4000;

// The display advances from the monotonic base every second. A hardware read
// is only needed to correct the drift periodically, not on every pulse.
constexpr uint32_t RTC_HARDWARE_RESYNC_MS = 60000;
constexpr uint32_t RTC_HARDWARE_RETRY_MS = 1000;

// Main palette. LV_COLOR_MAKE takes RGB components between 0
// and 255. Lighter orange for rising values and UI accents.
lv_color_t palette_amber = LV_COLOR_MAKE(255, 179, 71); // #FFB347
lv_color_t palette_black = LV_COLOR_MAKE(0, 0, 0);
lv_color_t palette_red = LV_COLOR_MAKE(255, 0, 0);
lv_color_t palette_white = LV_COLOR_MAKE(255, 255, 255);

// The light of the screen, with a wire: src/config.h.
constexpr uint8_t BACKLIGHT_PWM_CHANNEL = 7;
constexpr uint32_t BACKLIGHT_PWM_FREQUENCY = 25000;
constexpr uint8_t BACKLIGHT_PWM_RESOLUTION = 8;
static_assert(!(DASH_SD_LOG && BACKLIGHT_PIN == 12), "Pin 12 is the clock of the card");

// Nothing uses LVGL if the graphics initialisation failed.
bool lvgl_available = false;
esp_reset_reason_t current_reset_reason = ESP_RST_UNKNOWN;

// For src/ui/guard.h: they grow while the LVGL task and loop() go on.
std::atomic<uint32_t> screen_beats{0}, ecu_beats{0};
volatile bool setup_finished = false, picture_drawn = false;

// ---- What the pages of the network show: a copy, made in the LVGL task.
NetView net_shown;
std::atomic<bool> engine_is_off{false}; // written in loop(), also for the network tasks
UsbFiles usb_files; // the logs over the cable

void read_network_view() {
    if (network != nullptr) network->view(net_shown);
}

// A version offered by the PC, or being written. The footer says it on every page.
bool update_offered() { return net_shown.update.state == UpdateState::Offered; }
bool update_writing() { return net_shown.update.state == UpdateState::Writing; }
bool update_running() { return net_shown.update.state == UpdateState::Accepted || net_shown.update.state == UpdateState::Receiving || update_writing(); }
// While a version is written the screen stays as it is: no page changes, nothing to touch.
bool screen_is_held() { return current_page_index == PAGE_CONNECTION && update_running(); }
bool net_joined() { return net_shown.on && net_shown.link == WifiState::Joined; }

// Used by pages that come before them.
struct PageInfo;
const PageInfo &page_info(uint8_t page);
const char *page_title(uint8_t page); // in the language of the screen
void refresh_current_page_footer();
void refresh_card_page(bool force = false);
void refresh_listen_page(bool force = false);
void refresh_header();
void refresh_shot_button();
void show_page(uint8_t index);
void open_page(uint8_t index);
void go_back();
void buzzer_feedback_on_page_navigation();
void refresh_page_values(bool force);
bool get_current_rtc_seconds(uint32_t &currentSeconds);
bool clock_is_trusted(const LogTime &clock);

// ---- The log on the SD card ----------------------------------------------
// Calls to sdLogger only put the line in its queue; they do not wait for the card.
