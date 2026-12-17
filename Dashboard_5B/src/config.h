#pragma once

#include "dash_values.h"
#include "demo_tour.h"

/*
 * What the dashboard shows, in one place. To show another value somewhere, write another
 * name from ValueId (src/dash_values.h): the title, the unit, the decimals, the colour and
 * the request to the ECU follow by themselves. ValueId::None leaves the place empty.
 *
 * Only data here. Nothing in this file can send something new on the CAN bus: the list of
 * allowed requests is in src/obd/tables.h.
 */

// ---- The pages. Their behaviour is in the table of src/ui/pages.h, in the same order.
enum PageId : uint8_t {
    PAGE_DASH, PAGE_CAR, MAIN_PAGE_COUNT, // a swipe to the left or right changes between these
    PAGE_MOTOR = MAIN_PAGE_COUNT, PAGE_DPF, PAGE_DPF_TABLE, PAGE_EGT, PAGE_EGT_TABLE, PAGE_MENU,
    PAGE_REGEN, PAGE_CARD, PAGE_LISTEN, PAGE_SETTINGS, PAGE_TRIP, PAGE_STATUS,
    PAGE_TRIP_HISTORY, PAGE_PLACES, PAGE_VALUES, PAGE_BOARD, PAGE_CLOCK, PAGE_KEYPAD,
    PAGE_CONNECTION, PAGE_NETWORKS, PAGE_KEYBOARD,
    PAGE_COUNT
};
static_assert(PAGE_PLACES == 15 && PAGE_KEYPAD == 19 && PAGE_KEYBOARD == 22, "The log keeps these numbers: a new page goes at the end");
// From a main page. The other pages are left only with their buttons (src/touch_rules.h).
constexpr uint8_t SWIPE_DOWN_PAGE = PAGE_TRIP;
constexpr uint8_t SWIPE_UP_PAGE = PAGE_STATUS;
constexpr uint8_t SWIPE_RIGHT_PAGE = PAGE_CONNECTION; // from the first page: it is at its left
constexpr uint8_t MENU_PAGES[6] = {PAGE_REGEN, PAGE_CARD, PAGE_LISTEN, PAGE_SETTINGS, PAGE_TRIP, PAGE_STATUS};

// ---- DEMO, started from Settings: the pages it opens, for how many seconds, and where the filter
// is shown regenerating. Only pages on which nothing can be changed.
constexpr TourStep TOUR_STEPS[] = {
    {PAGE_DASH, 8, false},      {PAGE_CAR, 5, false},   {PAGE_MOTOR, 4, false},     {PAGE_DPF, 5, false}, {PAGE_DPF_TABLE, 5, false},
    {PAGE_DPF, 6, true},        {PAGE_EGT, 4, false},   {PAGE_EGT_TABLE, 4, false}, {PAGE_TRIP, 4, false},
    {PAGE_TRIP_HISTORY, 3, false}, {PAGE_REGEN, 4, false}, {PAGE_STATUS, 4, false},  {PAGE_MENU, 3, false},
};

// ---- Main page: left from top to bottom, then right. The user can change them in Settings.
constexpr ValueId MAIN_PAGE_VALUES[8] = {
    ValueId::Coolant, ValueId::Oil,         ValueId::Battery, ValueId::Boost,
    ValueId::FuelNow, ValueId::FuelAverage, ValueId::Soot,    ValueId::RegenDistance,
};

// ---- The gauge. Over the end of the scale the needle stops, and the digits go on.
constexpr int GAUGE_MAX_RPM = 5000; // a diesel engine
constexpr int GAUGE_YELLOW_RPM = 4000, GAUGE_RED_RPM = 4500;

// What the user can choose from, in this order; "Nothing" is added at the end.
constexpr ValueId CHOICE_VALUES[] = {
    ValueId::Coolant,      ValueId::Oil,         ValueId::Battery,      ValueId::Boost,
    ValueId::FuelNow,      ValueId::FuelAverage, ValueId::TripDistance, ValueId::TripTime,
    ValueId::TripSpeed,    ValueId::Soot,        ValueId::RegenDistance, ValueId::DpfPressure,
    ValueId::Egt1,         ValueId::Egt3,        ValueId::Egt4,         ValueId::Load,
    ValueId::Torque,       ValueId::IntakeAir,   ValueId::AmbientAir,
};

// While the DPF regenerates, wherever they are.
struct ValueSwap {
    ValueId usual, regenerating;
};
constexpr ValueSwap REGENERATION_SWAPS[] = {
    {ValueId::RegenDistance, ValueId::RegenTime},
    {ValueId::FuelAverage, ValueId::Egt4},
};

// ---- The other pages
constexpr ValueId CAR_PAGE_VALUES[3] = {ValueId::Coolant, ValueId::Battery, ValueId::Oil};
constexpr ValueId MOTOR_PAGE_VALUES[9] = {
    ValueId::Rpm,     ValueId::Load,    ValueId::Torque,
    ValueId::Boost,   ValueId::Battery, ValueId::Errors,
    ValueId::Coolant, ValueId::Oil,     ValueId::IntakeAir,
};

// ---- Limits of our own, not from the maker of the car. Those for the DPF and the exhaust
// temperatures are in src/dpf_analysis.cpp, from the tables of limits.
constexpr float COOLANT_COLD_C = 60.0f; // under it: blue
constexpr float COOLANT_YELLOW_C = 110.0f;
constexpr float COOLANT_RED_C = 115.0f;
constexpr float BATTERY_YELLOW_V = 12.4f; // under it, with the engine running
constexpr float BATTERY_RED_V = 11.8f;
constexpr float ENGINE_RUNNING_RPM = 500.0f; // above the starter motor

// ---- The light of the screen. The card uses pin 12, the one of the old dimming, so without
// another wire the pictures are only made darker. With a wire from a free pin (44) to the PWM
// pad of the board: pin 44 here, inverted. See docs/en/V13.0.md before soldering.
constexpr int8_t BACKLIGHT_PIN = -1; // -1 = no wire
constexpr bool BACKLIGHT_INVERTED = true;

// ---- The rhythm of the screen. The panel shows a new picture every 48 ms (20.6 each second);
// the flush waits for it. Asking more often only means that no moment of the panel is missed.
constexpr uint32_t SCREEN_REFRESH_MS = 20;

// ---- The requests to the ECU. loop() sends them; above the LVGL task (2), it can interrupt a
// long drawing, so that the rpm does not come less often when the screen is busy. It sends
// nothing more than before: the pauses between requests are in src/obd/constants.h.
constexpr uint8_t ECU_TASK_PRIORITY = 3;
// Each time loop() wakes it stops the drawing. At 1 ms it did so about 750 times a second and
// the busy screen fell from 15 to 9 pictures a second. The 50 ms between two requests must be
// a multiple of it; the CAN frames wait in the queue of can_rx.
constexpr uint32_t LOOP_STEP_MS = 10;

// ---- The network: only Wi-Fi of 2.4 GHz, and only while it is turned on in the page Connection.
constexpr char NETWORK_NAME[] = "octavia-dash"; // the PC finds the board at octavia-dash.local
constexpr char WIFI_COUNTRY[] = "RO";           // the channels allowed there
// The time from the internet is UTC. Romania: 2 hours more, 3 in summer, by the rule of the European Union.
constexpr char TIME_SERVER[] = "pool.ntp.org";
constexpr int8_t TIME_ZONE_HOURS = 2;
constexpr bool TIME_SUMMER_EU = true;
