#pragma once
// All the pages, in one table. A new page: a name in PageId (src/config.h) and a row here.
// Included once, from the sketch, in the order given there.

constexpr uint8_t SHOWS_VERDICT = 1;  // these pages share the filter of the DPF verdict
constexpr uint8_t NO_PICTURE = 4;     // it can show the name of a network, its password or the code for the PC
constexpr uint8_t ECU_VALUES = 2;     // invented in the DEMO tour, and the title says so; the other pages stay real

struct PageInfo {
    PageId id;
    const char *title;                       // English
    void (*make)(lv_obj_t *page);
    void (*refresh)(bool force);             // while visible; force: something has just changed
    uint16_t refreshMs;
    void (*tap)(const lv_point_t &point);    // under the header; nullptr: nothing to touch
    ObdFocus focus;                          // what the ECU is asked for while it is visible
    uint8_t flags;
    void (*open)(uint8_t from);              // before the first refresh
    // While the finger is down, then once when it is lifted. true: the touch that started
    // there belongs to the page, and is neither a tap nor a swipe.
    bool (*press)(const lv_point_t &start, const lv_point_t &point, bool pressed);
    const char *(*liveTitle)();              // instead of "title"
    void (*scroll)(int8_t step) = nullptr;   // a list: a swipe up (1) or down (-1) moves it
};

constexpr ObdFocus PLAIN = ObdFocus::None;
constexpr PageInfo PAGE_TABLE[] = {
    {PAGE_DASH, TEXT("Main page"), make_main_page, refresh_main_page, 100, tap_main_page, PLAIN, 0, nullptr, nullptr, nullptr},
    {PAGE_CAR, TEXT("Car"), make_car_page, refresh_car_page, 100, tap_car_page, ObdFocus::Car, SHOWS_VERDICT | ECU_VALUES, nullptr, nullptr, nullptr},
    {PAGE_MOTOR, TEXT("Engine"), make_motor_page, refresh_motor_page, 100, nullptr, PLAIN, ECU_VALUES, nullptr, nullptr, nullptr},
    {PAGE_DPF, "DPF", make_dpf_page, refresh_dpf_page, 500, tap_dpf_page, ObdFocus::Dpf, SHOWS_VERDICT | ECU_VALUES, nullptr, nullptr, nullptr},
    {PAGE_DPF_TABLE, "DPF", make_dpf_table_page, refresh_dpf_table, 500, nullptr, ObdFocus::Dpf, SHOWS_VERDICT | ECU_VALUES, nullptr, nullptr, nullptr},
    {PAGE_EGT, "EGT", make_egt_page, refresh_egt_page, 500, tap_egt_page, ObdFocus::Egt, ECU_VALUES, nullptr, nullptr, nullptr},
    {PAGE_EGT_TABLE, "EGT", make_egt_table_page, refresh_egt_table, 500, nullptr, ObdFocus::Egt, ECU_VALUES, nullptr, nullptr, nullptr},
    {PAGE_MENU, TEXT("Menu"), make_menu_page, refresh_menu_page, 1000, tap_menu_page, PLAIN, 0, nullptr, nullptr, nullptr},
    {PAGE_REGEN, TEXT("Regenerations"), make_regen_page, refresh_regen_page, 500, nullptr, PLAIN, 0, nullptr, nullptr, nullptr},
    {PAGE_CARD, "Card", make_card_page, refresh_card_page, 250, tap_card_page, PLAIN, 0, open_card_page, nullptr, nullptr},
    {PAGE_LISTEN, TEXT("Listening"), make_listen_page, refresh_listen_page, 250, tap_listen_page, PLAIN, 0, nullptr, nullptr, nullptr},
    {PAGE_SETTINGS, TEXT("Settings"), make_settings_page, refresh_settings_page, 500, tap_settings_page, PLAIN, 0, nullptr, press_settings_page, nullptr},
    {PAGE_TRIP, "Trip", make_trip_page, refresh_trip_page, 500, tap_trip_page, PLAIN, 0, open_trip_page, nullptr, nullptr},
    {PAGE_STATUS, "Status", make_status_page, refresh_status_page, 250, nullptr, PLAIN, 0, nullptr, nullptr, nullptr},
    {PAGE_TRIP_HISTORY, TEXT("Trip history"), make_trip_history_page, refresh_trip_history_page, 1000, nullptr, PLAIN, 0, nullptr, nullptr, nullptr},
    {PAGE_PLACES, TEXT("Main page"), make_places_page, refresh_places_page, 500, tap_places_page, PLAIN, 0, nullptr, nullptr, nullptr},
    {PAGE_VALUES, TEXT("Main page"), make_values_page, refresh_values_page, 1000, tap_values_page, PLAIN, 0, nullptr, nullptr, values_page_title},
    {PAGE_BOARD, TEXT("Board load"), make_board_page, refresh_board_page, 1000, nullptr, PLAIN, 0, open_board_page, nullptr, nullptr},
    {PAGE_CLOCK, TEXT("Date and time"), make_clock_page, refresh_clock_page, 250, tap_clock_page, PLAIN, 0, open_clock_page, press_clock_page, nullptr},
    {PAGE_KEYPAD, TEXT("Date and time"), make_keypad_page, refresh_keypad_page, 1000, tap_keypad_page, PLAIN, 0, open_keypad_page, nullptr, keypad_page_title},
    {PAGE_CONNECTION, TEXT("Connection"), make_connection_page, refresh_connection_page, 250, tap_connection_page, PLAIN, NO_PICTURE, open_connection_page, nullptr, nullptr},
    {PAGE_NETWORKS, TEXT("Choose the network"), make_networks_page, refresh_networks_page, 250, tap_networks_page, PLAIN, NO_PICTURE, open_networks_page, nullptr, nullptr, scroll_networks_page},
    {PAGE_KEYBOARD, TEXT("Password"), make_keyboard_page, refresh_keyboard_page, 250, tap_keyboard_page, PLAIN, NO_PICTURE, open_keyboard_page, press_keyboard_page, keyboard_page_title},
};

constexpr bool pagesInOrder() {
    for (size_t i = 0; i < sizeof(PAGE_TABLE) / sizeof(PAGE_TABLE[0]); ++i)
        if (PAGE_TABLE[i].id != i) return false;
    return true;
}
static_assert(sizeof(PAGE_TABLE) / sizeof(PAGE_TABLE[0]) == PAGE_COUNT, "Each PageId needs a row in PAGE_TABLE");
static_assert(pagesInOrder(), "The rows of PAGE_TABLE are in the order of PageId");

const PageInfo &page_info(uint8_t page) { return PAGE_TABLE[page < PAGE_COUNT ? page : 0]; }

bool pictures_allowed() { return (page_info(current_page_index).flags & NO_PICTURE) == 0; }

const char *page_title(uint8_t page) {
    const PageInfo &info = page_info(page);
    return info.liveTitle != nullptr ? info.liveTitle() : tr(info.title);
}

void make_pages() {
    for (uint8_t i = 0; i < PAGE_COUNT; ++i) PAGE_TABLE[i].make(pages[i]);
}
