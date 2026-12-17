#pragma once
// The page Connection: everything about Wi-Fi in one place. Included once, from the sketch, in the order given there.

// The four bars of the signal.
class SignalBars {
public:
    void make(lv_obj_t *parent, lv_coord_t x, lv_coord_t y) {
        for (uint8_t i = 0; i < 4; ++i) {
            const lv_coord_t h = static_cast<lv_coord_t>(9 + i * 8);
            bars_[i] = make_box(parent, &style_ui_band, static_cast<lv_coord_t>(x + i * 12), static_cast<lv_coord_t>(y + 33 - h), 9, h);
            lv_obj_set_style_radius(bars_[i], 2, 0);
        }
    }
    void show(int rssi) { // 0 = no signal
        const uint8_t level = rssi == 0 ? 0 : rssi >= -60 ? 4 : rssi >= -70 ? 3 : rssi >= -80 ? 2 : 1;
        for (uint8_t i = 0; i < 4; ++i) set_box_color(bars_[i], i < level ? palette_white : lv_color_hex(COLOR_LINE));
    }

private:
    lv_obj_t *bars_[4] = {};
};

// Caption, value and note in one box; at the right, perhaps, a button.
class InfoCard {
public:
    void make(lv_obj_t *parent, const HitArea &area, const char *caption, const HitArea *button = nullptr) {
        lv_obj_t *box = make_box(parent, &style_ui_band, area);
        make_label(box, caption, &style_ui_small, 20, 8);
        value_ = make_label(box, "", &style_ui_text, 20, 36);
        note_ = make_label(box, "", &style_ui_small, 20, 78);
        if (button != nullptr) button_ = make_button(parent, "", &style_ui_item, *button);
    }
    void show(const char *value, lv_color_t color, const char *note, lv_color_t noteColor = lv_color_hex(COLOR_CAPTION)) {
        set_label(value_, value, color);
        set_label(note_, note, noteColor);
    }
    void showButton(const char *text) { // nullptr = none
        set_visible(button_, text != nullptr);
        if (text != nullptr) set_label(button_text(button_), text, palette_white, true);
    }
    lv_obj_t *value() const { return value_; }
    lv_obj_t *note() const { return note_; }
    lv_obj_t *button() const { return button_; }

private:
    lv_obj_t *value_ = nullptr, *note_ = nullptr, *button_ = nullptr;
};

// ---- The touch areas
constexpr HitArea NET_SWITCH_HIT = {12, 76, 1011, 163};
constexpr HitArea NET_START_HIT = {262, 452, 761, 535};
constexpr HitArea NET_OTHER_HIT = {560, 82, 785, 157}, NET_STOP_HIT = {798, 82, 999, 157};
constexpr HitArea NET_TIME_CARD = {12, 170, 507, 285}, NET_PC_CARD = {516, 170, 1011, 285};
constexpr HitArea NET_TIME_HIT = {322, 190, 495, 265}, NET_PC_HIT = {826, 190, 999, 265};
constexpr HitArea NET_LIVE_ROW = {12, 292, 1011, 405}, NET_LIVE_HIT = {12, 318, 420, 405};
constexpr HitArea NET_LOGS_CARD = {12, 412, 507, 527}, NET_VERSION_CARD = {516, 412, 1011, 527};
// The question: for a new version, and before something is forgotten.
constexpr HitArea ASK_BOX = {144, 96, 879, 523};
constexpr HitArea ASK_NO_HIT = {184, 420, 501, 499}, ASK_YES_HIT = {522, 420, 839, 499};

// A question over a page; two of the pages use it.
class QuestionBox {
public:
    void make(lv_obj_t *page) {
        shade_ = make_box(page, &style_ui_band, 0, HEADER_H, 1024, 600 - HEADER_H);
        lv_obj_set_style_radius(shade_, 0, 0);
        lv_obj_set_style_bg_color(shade_, palette_black, 0);
        lv_obj_t *box = make_box(shade_, &style_ui_button, inside(ASK_BOX));
        set_box_color(box, lv_color_hex(COLOR_HEADER));
        title_ = make_label(box, "", &style_ui_text, 37, 28);
        text_ = make_label(box, "", &style_ui_caption, 37, 82);
        lv_obj_set_style_text_line_space(text_, 4, 0);
        no_ = make_button(shade_, "", &style_ui_item, inside(ASK_NO_HIT));
        yes_ = make_button(shade_, "", &style_ui_item, inside(ASK_YES_HIT));
        close();
    }
    void open(const char *title, const char *text, const char *no, const char *yes, bool danger, bool ready = true) {
        set_label(title_, title, palette_white);
        set_label(text_, text, lv_color_hex(COLOR_CAPTION));
        set_label(button_text(no_), no, palette_white);
        set_label(button_text(yes_), yes, palette_white);
        set_box_color(yes_, lv_color_hex(!ready ? COLOR_BUTTON : danger ? COLOR_DANGER : COLOR_CHOSEN));
        set_visible(shade_, true);
    }
    void close() { set_visible(shade_, false); }
    bool isOpen() const { return !lv_obj_has_flag(shade_, LV_OBJ_FLAG_HIDDEN); }

private:
    static HitArea inside(const HitArea &area) {
        return {area.x1, static_cast<lv_coord_t>(area.y1 - HEADER_H), area.x2, static_cast<lv_coord_t>(area.y2 - HEADER_H)};
    }
    lv_obj_t *shade_ = nullptr, *title_ = nullptr, *text_ = nullptr, *no_ = nullptr, *yes_ = nullptr;
};

enum class NetQuestion : uint8_t { None, Version, ForgetPc };
NetQuestion net_question = NetQuestion::None;
QuestionBox connection_question;
lv_obj_t *net_off_page = nullptr, *net_on_page = nullptr, *net_start_text = nullptr, *net_off_note = nullptr;
SwitchView net_switch;
SignalBars net_bars;
lv_obj_t *net_name = nullptr, *net_state = nullptr, *net_other = nullptr, *net_stop = nullptr;
InfoCard net_time_card, net_pc_card, net_logs_card, net_version_card;
ChoiceView net_live_choice;
lv_obj_t *net_live_note = nullptr;
lv_obj_t *install_page = nullptr, *install_title = nullptr, *install_percent = nullptr, *install_back = nullptr;
PartBar install_bar;
bool net_logs_counted = false, net_files_were_on = false;
uint32_t net_logs_ms = 0;

// The password was refused: it can be written again for the same network.
bool net_password_refused() {
    return net_shown.on && !net_joined() && net_shown.link != WifiState::Joining &&
           net_shown.trouble == WifiTrouble::WrongPassword && net_shown.name[0] != '\0';
}

// ---- What each part says -------------------------------------------------------

const char *link_text(lv_color_t &color) {
    const NetView &net = net_shown;
    color = lv_color_hex(COLOR_CAPTION);
    if (net.stopping) return tr("stopping...");
    if (net_joined()) {
        color = lv_color_hex(COLOR_GOOD);
        return tr("connected");
    }
    if (net.link == WifiState::Joining) return tr("connecting...");
    if (net.trouble != WifiTrouble::None && net.trouble != WifiTrouble::NothingKnown) color = value_color(ValueColor::Yellow);
    switch (net.trouble) {
        case WifiTrouble::WrongPassword: return tr("the password is not the right one");
        case WifiTrouble::NotFound: return tr("not seen here; only 2.4 GHz works");
        case WifiTrouble::NoAnswer: return tr("does not answer; trying again");
        case WifiTrouble::Radio: return tr("the radio has not started");
        default: return net.rememberedCount == 0 ? tr("choose the network") : tr("looking for the network...");
    }
}

void show_time_card() {
    char value[16] = "--:--:--", note[48] = "";
    uint32_t seconds = 0;
    if (get_current_rtc_seconds(seconds))
        snprintf(value, sizeof(value), "%02u:%02u:%02u", static_cast<unsigned>(seconds / 3600 % 24), static_cast<unsigned>(seconds / 60 % 60),
                 static_cast<unsigned>(seconds % 60));
    lv_color_t color = lv_color_hex(COLOR_CAPTION);
    const uint32_t local = net_shown.timeLocal;
    const CalendarTime got = calendarTime(local);
    if (net_joined() && net_shown.time == NetTime::Asking) {
        snprintf(note, sizeof(note), "%s", tr("asking..."));
    } else if (net_joined() && net_shown.time == NetTime::NoAnswer) {
        snprintf(note, sizeof(note), "%s", tr("the internet does not answer"));
        color = value_color(ValueColor::Yellow);
    } else if (local == 0) {
        snprintf(note, sizeof(note), "%s", tr("from the board"));
    } else if (local / 86400 == seconds / 86400) {
        snprintf(note, sizeof(note), tr("from the internet, at %02u:%02u"), got.hour, got.minute);
    } else {
        snprintf(note, sizeof(note), tr("from the internet, on %02u.%02u"), got.day, got.month);
    }
    net_time_card.show(value, palette_white, note, color);
    net_time_card.showButton(net_joined() ? tr("Get it") : nullptr);
}

void show_pc_card() {
    if (net_shown.pairing) {
        char value[16], note[48];
        snprintf(value, sizeof(value), "%.3s %s", net_shown.code, net_shown.code + 3);
        const unsigned left = static_cast<unsigned>((net_shown.codeLeftMs + 999) / 1000);
        snprintf(note, sizeof(note), tr("write it on the PC: %u:%02u"), left / 60, left % 60);
        net_pc_card.show(value, palette_amber, note);
        net_pc_card.showButton(tr("Cancel"));
    } else if (net_shown.paired) {
        net_pc_card.show(tr("linked"), lv_color_hex(COLOR_GOOD), net_shown.pcHeard ? tr("recognised, without a code") : tr("not heard yet"));
        net_pc_card.showButton(tr("Forget"));
    } else {
        net_pc_card.show(tr("not linked"), palette_white, tr("once, with a code"));
        net_pc_card.showButton(net_joined() ? tr("Link") : nullptr);
    }
}

void show_logs_card() {
    constexpr uint32_t ALMOST_FULL_MB = 500;
    const SdLogStatus card = sdLogger.status();
    if (card != SdLogStatus::Ready && card != SdLogStatus::Writing && card != SdLogStatus::Full) {
        net_logs_card.show(tr("No card"), palette_white, "");
        return;
    }
    char value[48] = "--", size[16];
    const char *note = tr("they reach the PC, engine stopped");
    lv_color_t color = lv_color_hex(COLOR_CAPTION);
    if (sdLogger.filesStatus() == SdFilesStatus::Ready) {
        const SdFileTotals logs = sdLogger.fileTotals(SdFiles::Logs), shots = sdLogger.fileTotals(SdFiles::Shots);
        const uint32_t files = logs.newFiles + shots.newFiles;
        format_card_size(size, sizeof(size), logs.newKilobytes + shots.newKilobytes);
        if (files == 0) {
            snprintf(value, sizeof(value), "%s", tr("all on the PC"));
            note = tr("new ones go by themselves");
        } else {
            snprintf(value, sizeof(value), files == 1 ? tr("%lu new, %s") : tr("%lu new ones, %s"), static_cast<unsigned long>(files), size);
            if (card == SdLogStatus::Full || sdLogger.freeMegabytes() < ALMOST_FULL_MB) {
                note = tr("the card is almost full: copy them");
                color = value_color(ValueColor::Yellow);
            }
        }
    }
    if (net_shown.filesOn) {
        note = tr("being copied now");
        color = lv_color_hex(COLOR_GOOD);
    }
    net_logs_card.show(value, palette_white, note, color);
}

void show_version_card() {
    const UpdateState state = net_shown.update.state;
    const bool failed = state == UpdateState::Failed;
    net_version_card.show(FIRMWARE_VERSION, palette_white,
                          state == UpdateState::Trial ? tr("new: being checked") : failed ? tr("installing failed; this one stays") : tr("new ones come from the PC"),
                          failed ? value_color(ValueColor::Yellow) : lv_color_hex(COLOR_CAPTION));
}

// The files not copied yet are counted when the page opens, after a copy, and now and then.
void count_new_logs() {
    constexpr uint32_t AGAIN_MS = 60000;
    if (net_files_were_on && !net_shown.filesOn) net_logs_counted = false;
    net_files_were_on = net_shown.filesOn;
    if (net_shown.filesOn || (net_logs_counted && millis() - net_logs_ms < AGAIN_MS)) return;
    net_logs_counted = sdLogger.countFiles();
    net_logs_ms = millis();
}

// ---- The questions --------------------------------------------------------------

void ask_about_version() {
    const bool ready = engine_is_off;
    char title[48], text[360];
    snprintf(title, sizeof(title), tr("New version: %s"), net_shown.update.version);
    snprintf(text, sizeof(text), tr("Sent by your PC. Now you have %s.\n%s  it is for this board\n%s  %s\n\nIt takes about a minute. The settings and the\nhistory stay. If it does not start, %s\ncomes back by itself."),
             FIRMWARE_VERSION, LV_SYMBOL_OK, ready ? LV_SYMBOL_OK : LV_SYMBOL_CLOSE,
             ready ? tr("the engine is stopped") : tr("the engine has to be stopped"), FIRMWARE_VERSION);
    net_question = NetQuestion::Version;
    connection_question.open(title, text, tr("Not now"), tr("Install"), false, ready);
}

void ask_to_forget_pc() {
    net_question = NetQuestion::ForgetPc;
    connection_question.open(tr("Forget the PC?"), tr("It will not be able to ask for anything any more.\nTo link it again you need a new code."), tr("NO"), tr("Forget"), true);
}

void close_connection_question() {
    net_question = NetQuestion::None;
    connection_question.close();
}

// ---- The page -------------------------------------------------------------------

void open_connection_page(uint8_t from) {
    (void)from;
    close_connection_question();
    net_logs_counted = false;
}

constexpr uint32_t DARK_NOTICE_MS = 4000;

void show_installing() {
    const UpdateView &update = net_shown.update;
    char text[80];
    snprintf(text, sizeof(text), tr("Installing %s"), update.version);
    set_label(install_title, text, palette_white);
    const uint32_t percent = update.bytes == 0 ? 0 : static_cast<uint32_t>(static_cast<uint64_t>(update.received) * 100 / update.bytes);
    snprintf(text, sizeof(text), "%lu %%", static_cast<unsigned long>(percent));
    set_label(install_percent, text, palette_white);
    install_bar.show(percent / 100.0f, lv_color_hex(COLOR_GOOD));
    // Long enough to read it, then dark until the restart; the light comes back if it fails.
    static uint32_t sinceMs = 0;
    if (!update_writing()) sinceMs = millis();
    else if (millis() - sinceMs >= DARK_NOTICE_MS) darken_screen(true);
    if (update_writing()) return set_label(install_back, tr("The screen goes dark for about half a minute, until the restart."), palette_white);
    snprintf(text, sizeof(text), tr("If %s does not start, %s comes back by itself."), update.version, FIRMWARE_VERSION);
    set_label(install_back, text, lv_color_hex(COLOR_CAPTION));
}

void refresh_connection_page(bool force) {
    (void)force;
    read_network_view();
    const bool installing = update_running(), on = net_shown.on || net_shown.stopping;
    set_visible(install_page, installing);
    set_visible(net_off_page, !installing && !on);
    set_visible(net_on_page, !installing && on);
    if (update_offered()) ask_about_version(); // again: the engine may start meanwhile
    if (net_question == NetQuestion::Version && !update_offered()) close_connection_question(); // given up on the PC, or too late
    if (lv_obj_has_flag(header_right, LV_OBJ_FLAG_HIDDEN) != screen_is_held()) refresh_header(); // the buttons leave and come back
    if (installing) return show_installing();
    darken_screen(false);
    if (!on) {
        net_switch.show(false);
        set_label(net_off_note, network == nullptr ? tr("there is not enough memory") : tr("off; the board works as before"), lv_color_hex(COLOR_CAPTION), true);
        set_label(net_start_text, net_shown.rememberedCount == 0 ? tr("Turn on and choose the network") : tr("Turn Wi-Fi on"), palette_white, true);
        return;
    }
    count_new_logs();
    lv_color_t color;
    const char *state = link_text(color);
    net_bars.show(net_joined() ? net_shown.rssi : 0);
    set_label(net_name, net_shown.name[0] == '\0' ? "Wi-Fi" : net_shown.name, palette_white);
    set_label(net_state, state, color, true);
    set_label(button_text(net_other), net_password_refused() ? tr("Password") : net_joined() ? tr("Other network") : tr("Networks"), palette_white, true);
    show_time_card();
    show_pc_card();
    net_live_choice.show(net_shown.liveAllowed ? 1 : 0);
    set_label(net_live_note, net_shown.liveOn ? tr("The PC receives them now.\nThe screen of the board works normally.") :
                             tr("The screen of the board works normally.\nThe PC receives all that the cable gives."),
              lv_color_hex(net_shown.liveOn ? COLOR_GOOD : COLOR_CAPTION), true);
    show_logs_card();
    show_version_card();
}

void open_network_password(const char *name); // src/ui/keyboard.h

void tap_connection_question(const lv_point_t &point) {
    const bool yes = hit(ASK_YES_HIT, point);
    if (!yes && !hit(ASK_NO_HIT, point)) return;
    buzzer_feedback_on_page_navigation();
    const NetQuestion asked = net_question;
    if (asked == NetQuestion::Version && yes && !engine_is_off) return;
    if (asked == NetQuestion::Version) network->answerUpdate(yes);
    if (asked == NetQuestion::ForgetPc && yes) network->forgetPc();
    close_connection_question();
    refresh_connection_page(true);
}

void tap_connection_page(const lv_point_t &point) {
    if (network == nullptr || update_running()) return;
    if (net_question != NetQuestion::None) return tap_connection_question(point);
    if (!net_shown.on) {
        if (net_shown.stopping || (!hit(NET_SWITCH_HIT, point) && !hit(NET_START_HIT, point))) return;
        buzzer_feedback_on_page_navigation();
        network->turn(true);
        const bool choose = net_shown.rememberedCount == 0;
        refresh_connection_page(true);
        if (choose) open_page(PAGE_NETWORKS);
        return;
    }
    if (hit(NET_OTHER_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        if (net_password_refused()) open_network_password(net_shown.name);
        else open_page(PAGE_NETWORKS);
        return;
    }
    if (hit(NET_STOP_HIT, point)) network->turn(false);
    else if (hit(NET_TIME_HIT, point) && net_joined()) network->askTime();
    else if (hit(NET_PC_HIT, point) && net_shown.pairing) network->closePairing();
    else if (hit(NET_PC_HIT, point) && net_shown.paired) ask_to_forget_pc();
    else if (hit(NET_PC_HIT, point) && net_joined()) network->openPairing();
    else if (hit(NET_LIVE_HIT, point)) network->allowLive(point.x >= NET_LIVE_ROW.x1 + 20 + ChoiceView::WIDTH / 2);
    else return;
    buzzer_feedback_on_page_navigation();
    refresh_connection_page(true);
}

lv_obj_t *make_layer(lv_obj_t *page) {
    lv_obj_t *layer = make_box(page, &style_ui_band, 0, 0, 1024, 600);
    lv_obj_set_style_bg_opa(layer, LV_OPA_TRANSP, 0);
    return layer;
}

void make_connection_page(lv_obj_t *page) {
    net_off_page = make_layer(page);
    lv_obj_t *row = make_box(net_off_page, &style_ui_band, 12, 80, 1000, 76);
    make_label(row, "Wi-Fi", &style_ui_text, 22, 20);
    net_off_note = make_label(row, "", &style_ui_caption, 140, 24);
    net_switch.make(row, 884, 12);
    lv_obj_t *what = make_box(net_off_page, &style_ui_band, 12, 168, 1000, 262);
    make_label(what, tr("When it is on:"), &style_ui_caption, 22, 18);
    const char *const uses[4] = {tr("the clock is set from the internet"), tr("the logs reach the PC without a cable"), tr("you see the values live on the PC"),
                                 tr("you install a new version")};
    for (uint8_t i = 0; i < 4; ++i) {
        const lv_coord_t y = static_cast<lv_coord_t>(64 + i * 46);
        make_label(what, LV_SYMBOL_BULLET, &style_ui_item, 24, y);
        make_label(what, uses[i], &style_ui_item, 52, y);
    }
    lv_obj_t *start = make_button(net_off_page, "", &style_ui_item, NET_START_HIT);
    set_box_color(start, lv_color_hex(COLOR_CHOSEN));
    net_start_text = button_text(start);

    net_on_page = make_layer(page);
    lv_obj_t *link = make_box(net_on_page, &style_ui_band, 12, 76, 1000, 87);
    net_bars.make(link, 22, 25);
    net_name = make_label(link, "", &style_ui_text, 88, 8);
    lv_label_set_long_mode(net_name, LV_LABEL_LONG_DOT);
    lv_obj_set_size(net_name, 444, 36);
    net_state = make_label(link, "", &style_ui_small, 88, 50);
    net_other = make_button(net_on_page, "", &style_ui_item, NET_OTHER_HIT);
    net_stop = make_button(net_on_page, tr("Turn off"), &style_ui_item, NET_STOP_HIT);
    net_time_card.make(net_on_page, NET_TIME_CARD, tr("Clock"), &NET_TIME_HIT);
    net_pc_card.make(net_on_page, NET_PC_CARD, "PC", &NET_PC_HIT);
    lv_obj_t *live = make_box(net_on_page, &style_ui_band, NET_LIVE_ROW);
    make_label(live, tr("Live values on the PC"), &style_ui_small, 20, 8);
    net_live_choice.make(live, 20, 44, tr("Off"), tr("On"));
    net_live_note = make_label(live, "", &style_ui_small, 404, 44);
    net_logs_card.make(net_on_page, NET_LOGS_CARD, tr("Logs"));
    net_version_card.make(net_on_page, NET_VERSION_CARD, tr("Version"));

    install_page = make_layer(page);
    install_title = make_centered_label(install_page, "", &style_ui_word, -130);
    make_centered_label(install_page, tr("Do not turn the board off. It restarts by itself."), &style_ui_item, -60);
    install_bar.make(install_page, 162, 296, 700, 14);
    install_percent = make_centered_label(install_page, "", &style_ui_text, 60);
    install_back = make_centered_label(install_page, "", &style_ui_caption, 140);

    connection_question.make(page);
}
