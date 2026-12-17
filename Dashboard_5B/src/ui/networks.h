#pragma once
// The page Networks: what is around, and what is remembered. Included once, from the sketch, in the order given there.

constexpr uint8_t NETWORK_ROWS = 4;
constexpr HitArea network_row(uint8_t i) { return {12, static_cast<lv_coord_t>(76 + i * 87), 1011, static_cast<lv_coord_t>(155 + i * 87)}; }
constexpr HitArea network_forget(uint8_t i) { return {700, static_cast<lv_coord_t>(76 + i * 87), 899, static_cast<lv_coord_t>(155 + i * 87)}; }
constexpr HitArea NETWORKS_SEARCH_HIT = {12, 430, 339, 535}, NETWORKS_HAND_HIT = {348, 430, 811, 535}, NETWORKS_MORE_HIT = {820, 430, 1011, 535};

struct NetworkRow {
    lv_obj_t *box = nullptr, *name = nullptr, *note = nullptr, *forget = nullptr;
    SignalBars bars;
};
NetworkRow network_rows[NETWORK_ROWS];
lv_obj_t *networks_search = nullptr, *networks_more = nullptr, *networks_note = nullptr;
QuestionBox networks_question;
char networks_asked[WIFI_NAME_SIZE] = ""; // the network in the question
// What is on the page now. A search that ends replaces it; otherwise only a network that is not here
// goes away, after it was forgotten.
SeenNetwork networks_seen[NetView::LISTED]; // rssi 0: remembered, but not seen here
bool networks_known[NetView::LISTED] = {};
uint8_t networks_count = 0, networks_first = 0;
uint32_t networks_searches = 0; // the searches ended when the page was filled

void open_network_name(); // src/ui/keyboard.h

void open_networks_page(uint8_t from) {
    networks_question.close();
    if (from == PAGE_KEYBOARD || network == nullptr) return;
    networks_first = networks_count = 0;
    networks_searches = net_shown.searches;
    network->search();
}

void take_networks() {
    if (net_shown.searches != networks_searches) {
        networks_searches = net_shown.searches;
        networks_count = net_shown.seenCount;
        for (uint8_t i = 0; i < networks_count; ++i) networks_seen[i] = net_shown.seen[i];
    }
    for (uint8_t i = 0; i < networks_count; ++i) {
        networks_known[i] = false;
        for (uint8_t j = 0; j < net_shown.seenCount; ++j)
            if (strcmp(net_shown.seen[j].name, networks_seen[i].name) == 0) networks_known[i] = net_shown.known[j];
    }
    uint8_t left = 0;
    for (uint8_t i = 0; i < networks_count; ++i) {
        if (networks_seen[i].rssi == 0 && !networks_known[i]) continue;
        networks_seen[left] = networks_seen[i];
        networks_known[left++] = networks_known[i];
    }
    networks_count = left;
    if (networks_first >= networks_count) networks_first = 0;
}

void refresh_networks_page(bool force) {
    (void)force;
    read_network_view();
    take_networks();
    for (uint8_t i = 0; i < NETWORK_ROWS; ++i) {
        const uint8_t at = static_cast<uint8_t>(networks_first + i);
        NetworkRow &row = network_rows[i];
        set_visible(row.box, at < networks_count);
        set_visible(row.forget, at < networks_count && networks_known[at]);
        if (at >= networks_count) continue;
        const bool now = net_joined() && strcmp(net_shown.name, networks_seen[at].name) == 0;
        set_label(row.name, networks_seen[at].name, palette_white);
        set_label(row.note, now ? tr("connected") : networks_seen[at].rssi == 0 ? tr("remembered, not seen here") :
                            networks_known[at] ? tr("its password is remembered") :
                            networks_seen[at].locked ? tr("with a password") : tr("without a password"),
                  lv_color_hex(now ? COLOR_GOOD : COLOR_CAPTION), true);
        row.bars.show(networks_seen[at].rssi);
    }
    const bool searching = net_shown.searching || net_shown.searches == 0;
    set_label(networks_note, networks_count > 0 ? "" : searching ? tr("Searching...") : tr("No network is seen here.\nOnly 2.4 GHz networks work."),
              lv_color_hex(COLOR_CAPTION), true);
    set_label(button_text(networks_search), searching ? tr("Searching...") : tr("Search again"), palette_white, true);
    set_visible(networks_more, networks_count > NETWORK_ROWS);
    char text[24];
    snprintf(text, sizeof(text), "%u/%u  " LV_SYMBOL_DOWN, networks_first / NETWORK_ROWS + 1, (networks_count + NETWORK_ROWS - 1) / NETWORK_ROWS);
    set_label(button_text(networks_more), text, palette_white);
}

void tap_networks_question(const lv_point_t &point) {
    const bool yes = hit(ASK_YES_HIT, point);
    if (!yes && !hit(ASK_NO_HIT, point)) return;
    buzzer_feedback_on_page_navigation();
    if (yes) network->forget(networks_asked);
    networks_question.close();
}

void tap_network_row(uint8_t i, const lv_point_t &point) {
    const uint8_t at = static_cast<uint8_t>(networks_first + i);
    if (at >= networks_count) return;
    buzzer_feedback_on_page_navigation();
    const SeenNetwork &chosen = networks_seen[at];
    if (networks_known[at] && hit(network_forget(i), point)) {
        snprintf(networks_asked, sizeof(networks_asked), "%s", chosen.name);
        networks_question.open(tr("Forget the network?"), tr("Its password is erased from the board.\nNext time you have to write it again."), tr("NO"), tr("Forget"), true);
        return;
    }
    if (!networks_known[at] && chosen.locked) return open_network_password(chosen.name);
    if (networks_known[at]) network->joinKnown(chosen.name);
    else network->join(chosen.name, "");
    open_page(PAGE_CONNECTION);
}

void tap_networks_page(const lv_point_t &point) {
    if (network == nullptr) return;
    if (networks_question.isOpen()) return tap_networks_question(point);
    if (hit(NETWORKS_HAND_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        return open_network_name();
    }
    if (hit(NETWORKS_SEARCH_HIT, point) && !net_shown.searching) {
        network->search();
    } else if (hit(NETWORKS_MORE_HIT, point) && networks_count > NETWORK_ROWS) {
        networks_first = static_cast<uint8_t>(networks_first + NETWORK_ROWS < networks_count ? networks_first + NETWORK_ROWS : 0);
    } else {
        for (uint8_t i = 0; i < NETWORK_ROWS; ++i)
            if (hit(network_row(i), point)) return tap_network_row(i, point);
        return;
    }
    buzzer_feedback_on_page_navigation();
    refresh_networks_page(true);
}

void scroll_networks_page(int8_t step) {
    if (networks_question.isOpen()) return;
    const uint8_t first = listFirst(networks_first, NETWORK_ROWS, networks_count, step);
    if (first == networks_first) return;
    networks_first = first;
    buzzer_feedback_on_page_navigation();
    refresh_networks_page(true);
}

void make_networks_page(lv_obj_t *page) {
    networks_note = make_centered_label(page, "", &style_ui_item, -70);
    for (uint8_t i = 0; i < NETWORK_ROWS; ++i) {
        NetworkRow &row = network_rows[i];
        row.box = make_box(page, &style_ui_band, network_row(i));
        row.name = make_label(row.box, "", &style_ui_text, 22, 4);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
        lv_obj_set_size(row.name, 640, 36);
        row.note = make_label(row.box, "", &style_ui_small, 22, 47);
        row.bars.make(row.box, 928, 22);
        const HitArea forget = network_forget(i);
        row.forget = make_button(page, tr("Forget"), &style_ui_item, forget.x1, forget.y1 + 6, forget.x2 - forget.x1 + 1, 68);
    }
    networks_search = make_button(page, "", &style_ui_item, NETWORKS_SEARCH_HIT);
    make_button(page, tr("Another one, written by hand"), &style_ui_item, NETWORKS_HAND_HIT);
    networks_more = make_button(page, "", &style_ui_item, NETWORKS_MORE_HIT);
    networks_question.make(page);
}
