#pragma once
// The page Keyboard: the name of a hidden network, or a password. Included once, from the sketch, in the order given there.
// What is written here goes only to the network: not in the log, not on USB, not to the PC.

constexpr HitArea KEYS_AREA = {8, 192, 1015, 471};
constexpr HitArea KEYS_SYMBOLS_HIT = {12, 474, 171, 539}, KEYS_SPACE_HIT = {180, 474, 675, 539}, KEYS_OK_HIT = {684, 474, 1011, 539};
constexpr HitArea KEYS_SHOW_HIT = {828, 76, 1011, 149};
constexpr lv_coord_t FIELD_W = 760;
constexpr uint32_t LAST_LETTER_MS = 1500;
constexpr size_t SHORTEST_PASSWORD = 8;

TextKeyboard keyboard;
char keyboard_network[WIFI_NAME_SIZE] = ""; // whose password; empty while the name itself is written
bool keyboard_shown = true;                 // in clear
uint32_t keyboard_typed_ms = 0;
lv_obj_t *keyboard_text = nullptr, *keyboard_note = nullptr, *keyboard_keys = nullptr;
lv_obj_t *keyboard_show = nullptr, *keyboard_symbols = nullptr, *keyboard_space = nullptr, *keyboard_ok = nullptr;
// Under the finger: a key of TextKeyboard, or one of these.
enum KeyboardButton : int16_t { KEY_NONE = -1, KEY_SYMBOLS = 100, KEY_SPACE, KEY_OK, KEY_SHOW };
int16_t keyboard_held = KEY_NONE;
// LVGL keeps pointers to these.
char keyboard_names[TextKeyboard::KEYS][8];
const char *keyboard_map[TextKeyboard::KEYS + 4];

bool keyboard_for_name() { return keyboard_network[0] == '\0'; }
const char *keyboard_page_title() { return keyboard_for_name() ? tr("Name of the network") : tr("Password"); }

void begin_keyboard(const char *name) {
    snprintf(keyboard_network, sizeof(keyboard_network), "%s", name);
    keyboard.begin(name[0] == '\0' ? WIFI_NAME_SIZE - 1 : TextKeyboard::MAX);
    keyboard_shown = name[0] == '\0';
}

void open_network_name() {
    begin_keyboard("");
    open_page(PAGE_KEYBOARD);
}

// After a wrong password the same text is still there and can be corrected.
void open_network_password(const char *name) {
    if (strcmp(name, keyboard_network) != 0) begin_keyboard(name);
    open_page(PAGE_KEYBOARD);
}

// Once it has worked, or Wi-Fi is off, the written text does not stay. From the footer timer.
void forget_keyboard_text() {
    if (current_page_index == PAGE_KEYBOARD || keyboard_for_name() || (net_shown.on && !net_joined())) return;
    begin_keyboard("");
    lv_label_set_text(keyboard_text, "");
}

void name_keys() {
    for (uint8_t i = 0; i < TextKeyboard::KEYS; ++i) {
        const char c = keyboard.at(i);
        char *name = keyboard_names[i];
        if (i == TextKeyboard::ERASE) snprintf(name, sizeof(keyboard_names[i]), "%s", LV_SYMBOL_BACKSPACE);
        else if (i == TextKeyboard::SHIFT) snprintf(name, sizeof(keyboard_names[i]), "%s", keyboard.layer() == TextKeyboard::Layer::Upper ? "abc" : "ABC");
        else snprintf(name, sizeof(keyboard_names[i]), "%c", c == '\0' ? ' ' : c);
        if (c == '\0' && i != TextKeyboard::SHIFT && i != TextKeyboard::ERASE) lv_btnmatrix_set_btn_ctrl(keyboard_keys, i, LV_BTNMATRIX_CTRL_HIDDEN);
        else lv_btnmatrix_clear_btn_ctrl(keyboard_keys, i, LV_BTNMATRIX_CTRL_HIDDEN);
    }
    lv_obj_invalidate(keyboard_keys);
}

// nullptr: it can be sent. An open network has no password.
const char *keyboard_problem() {
    if (keyboard_for_name()) return keyboard.length() == 0 ? tr("Write the name exactly, with capital letters where it has them.") : nullptr;
    return keyboard.length() == 0 || keyboard.length() >= SHORTEST_PASSWORD ? nullptr : tr("A Wi-Fi password has at least 8 characters.");
}

void refresh_keyboard_page(bool force) {
    (void)force;
    read_network_view();
    char text[3 * TextKeyboard::MAX + 4];
    if (keyboard_shown) snprintf(text, sizeof(text), "%s", keyboard.text());
    else keyboard.hidden(text, sizeof(text), millis() - keyboard_typed_ms < LAST_LETTER_MS);
    const size_t used = strlen(text);
    snprintf(text + used, sizeof(text) - used, "|"); // the cursor
    set_label(keyboard_text, text, palette_white);
    lv_point_t wide;
    lv_txt_get_size(&wide, text, &lv_font_montserrat_30, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_x(keyboard_text, wide.x > FIELD_W ? FIELD_W - wide.x : 0); // a long text shows its end
    const char *problem = keyboard_problem();
    set_label(keyboard_note, problem != nullptr ? problem : keyboard_for_name() ? tr("The password follows.") :
                             tr("It stays only in the memory of the board, not in the logs and not on the PC."),
              lv_color_hex(COLOR_CAPTION), true);
    set_visible(keyboard_show, !keyboard_for_name());
    set_label(button_text(keyboard_show), keyboard_shown ? tr("Hide") : tr("Show"), palette_white, true);
    set_label(button_text(keyboard_symbols), keyboard.layer() == TextKeyboard::Layer::Symbols ? "abc" : "#+=", palette_white, true);
    set_label(button_text(keyboard_ok), keyboard_for_name() ? tr("Next") : tr("Connect"), palette_white, true);
    set_box_color(keyboard_ok, lv_color_hex(problem != nullptr ? COLOR_BUTTON : keyboard_held == KEY_OK ? COLOR_ON : COLOR_CHOSEN));
    set_box_color(keyboard_space, lv_color_hex(keyboard_held == KEY_SPACE ? COLOR_LINE : COLOR_BUTTON));
    set_box_color(keyboard_symbols, lv_color_hex(keyboard_held == KEY_SYMBOLS ? COLOR_LINE : COLOR_BUTTON));
}

void hold_key(int16_t key) {
    if (key == keyboard_held) return;
    if (keyboard_held >= 0 && keyboard_held < TextKeyboard::KEYS)
        lv_btnmatrix_clear_btn_ctrl(keyboard_keys, static_cast<uint16_t>(keyboard_held), LV_BTNMATRIX_CTRL_CHECKED);
    if (key >= 0 && key < TextKeyboard::KEYS) lv_btnmatrix_set_btn_ctrl(keyboard_keys, static_cast<uint16_t>(key), LV_BTNMATRIX_CTRL_CHECKED);
    keyboard_held = key;
}

void open_keyboard_page(uint8_t from) {
    (void)from;
    hold_key(KEY_NONE);
    name_keys();
}

void send_keyboard() {
    if (keyboard_problem() != nullptr || network == nullptr) return;
    if (keyboard_for_name()) {
        char name[WIFI_NAME_SIZE];
        snprintf(name, sizeof(name), "%s", keyboard.text());
        begin_keyboard(name);
        name_keys();
        refresh_header();
        return;
    }
    network->join(keyboard_network, keyboard.text());
    keyboard_shown = false;
    open_page(PAGE_CONNECTION);
}

// The gaps belong to the keys beside them, so that a touch between two keys is not lost.
int16_t keyboard_key(const lv_point_t &point) {
    if (hit(KEYS_SYMBOLS_HIT, point)) return KEY_SYMBOLS;
    if (hit(KEYS_SPACE_HIT, point)) return KEY_SPACE;
    if (hit(KEYS_OK_HIT, point)) return KEY_OK;
    if (hit(KEYS_SHOW_HIT, point) && !keyboard_for_name()) return KEY_SHOW;
    if (!hit(KEYS_AREA, point)) return KEY_NONE;
    constexpr lv_coord_t GAP = 4;
    const auto *matrix = reinterpret_cast<const lv_btnmatrix_t *>(keyboard_keys);
    const lv_coord_t x = point.x - KEYS_AREA.x1, y = point.y - KEYS_AREA.y1;
    for (uint16_t i = 0; i < matrix->btn_cnt; ++i) {
        const lv_area_t &key = matrix->button_areas[i];
        if (x >= key.x1 - GAP && x <= key.x2 + GAP && y >= key.y1 - GAP && y <= key.y2 + GAP) return static_cast<int16_t>(i);
    }
    return KEY_NONE;
}

void use_key(int16_t key) {
    buzzer_feedback_on_page_navigation();
    keyboard_typed_ms = millis();
    if (key == KEY_OK) send_keyboard();
    else if (key == KEY_SHOW) keyboard_shown = !keyboard_shown;
    else if (key == KEY_SPACE) keyboard.space();
    else if (key == KEY_SYMBOLS) keyboard.toggleSymbols();
    else keyboard.press(static_cast<uint8_t>(key));
    if (key == KEY_SYMBOLS || key == TextKeyboard::SHIFT) name_keys();
}

// The key lights up under the finger and writes when the finger is lifted. "Erase" repeats while held.
bool press_keyboard_page(const lv_point_t &start, const lv_point_t &point, bool pressed) {
    static HoldRepeat erasing;
    constexpr lv_coord_t SLIPPED = 80;
    const int16_t key = keyboard_key(start);
    if (key == KEY_NONE) return false;
    const bool erase = key == TextKeyboard::ERASE;
    const bool again = erase && erasing.update(pressed, millis());
    if (pressed && keyboard_held == key && !again) return true;
    hold_key(pressed ? key : static_cast<int16_t>(KEY_NONE));
    if (again || (!pressed && !erase && LV_ABS(point.x - start.x) <= SLIPPED && LV_ABS(point.y - start.y) <= SLIPPED)) use_key(key);
    if (current_page_index == PAGE_KEYBOARD) refresh_keyboard_page(true);
    return true;
}

void tap_keyboard_page(const lv_point_t &) {} // beside the keys: nothing

void make_keyboard_page(lv_obj_t *page) {
    lv_obj_t *field = make_box(page, &style_ui_tile, 12, 78, 800, 70);
    lv_obj_set_style_border_color(field, palette_amber, 0);
    lv_obj_t *window = make_box(field, &style_ui_tile, 17, 10, FIELD_W, 44); // cuts a long text
    lv_obj_set_style_border_width(window, 0, 0);
    lv_obj_set_style_radius(window, 0, 0);
    keyboard_text = make_label(window, "", &style_ui_text, 0, 5);
    keyboard_show = make_button(page, "", &style_ui_item, KEYS_SHOW_HIT);
    keyboard_note = make_label(page, "", &style_ui_small, 26, 158);

    uint8_t used = 0;
    for (uint8_t i = 0; i < TextKeyboard::KEYS; ++i) {
        if (i == 10 || i == 20 || i == TextKeyboard::SHIFT) keyboard_map[used++] = "\n";
        snprintf(keyboard_names[i], sizeof(keyboard_names[i]), "x");
        keyboard_map[used++] = keyboard_names[i];
    }
    keyboard_map[used] = "";
    keyboard_keys = lv_btnmatrix_create(page);
    lv_obj_remove_style_all(keyboard_keys);
    lv_obj_set_pos(keyboard_keys, KEYS_AREA.x1, KEYS_AREA.y1);
    lv_obj_set_size(keyboard_keys, KEYS_AREA.x2 - KEYS_AREA.x1 + 1, KEYS_AREA.y2 - KEYS_AREA.y1 + 1);
    lv_obj_clear_flag(keyboard_keys, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(keyboard_keys, 4, 0);
    lv_obj_set_style_pad_row(keyboard_keys, 8, 0);
    lv_obj_set_style_pad_column(keyboard_keys, 8, 0);
    lv_obj_set_style_text_font(keyboard_keys, &lv_font_montserrat_30, LV_PART_ITEMS);
    lv_obj_set_style_text_color(keyboard_keys, palette_white, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(keyboard_keys, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keyboard_keys, lv_color_hex(COLOR_BUTTON), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keyboard_keys, lv_color_hex(COLOR_ON), static_cast<lv_style_selector_t>(LV_PART_ITEMS) | static_cast<lv_style_selector_t>(LV_STATE_CHECKED));
    lv_obj_set_style_radius(keyboard_keys, 10, LV_PART_ITEMS);
    lv_obj_set_style_border_width(keyboard_keys, 2, LV_PART_ITEMS);
    lv_obj_set_style_border_color(keyboard_keys, lv_color_hex(COLOR_LINE), LV_PART_ITEMS);
    lv_btnmatrix_set_map(keyboard_keys, keyboard_map);
    for (uint8_t i = TextKeyboard::SHIFT; i < TextKeyboard::KEYS; ++i)
        lv_btnmatrix_set_btn_width(keyboard_keys, i, i == TextKeyboard::SHIFT || i == TextKeyboard::ERASE ? 3 : 2);

    keyboard_symbols = make_button(page, "", &style_ui_item, KEYS_SYMBOLS_HIT);
    keyboard_space = make_button(page, tr("space"), &style_ui_item, KEYS_SPACE_HIT);
    keyboard_ok = make_button(page, "", &style_ui_item, KEYS_OK_HIT);
}
