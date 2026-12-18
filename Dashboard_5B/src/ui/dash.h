#pragma once
// The main page: the gauge, the eight values and the warning lights. Included once, from the sketch, in the order given there.

// OBD Mode 01 has no gear; it is calculated from engine speed and road
// speed. "-" when the ratio matches no gear (clutch, coasting, standstill).
// Updated only from loop(); the LVGL task reads only gear().
GearEstimator gear_estimator;
// V13.9: the gear said by the automatic gearbox, shown only after it has agreed with the
// calculated one (src/module_values.h). Until then, and on a manual gearbox, the calculated one.
GearboxGear gearbox_gear;
constexpr uint32_t GEARBOX_GEAR_MAX_AGE_MS = 1500; // asked twice a second
volatile uint8_t gear_shown = GearEstimator::NONE;

void update_gear_estimate() {
    const uint32_t now = millis();
    GearSample rpm, speed; // without the ECU they stay invalid and the gear disappears
    rpm.valid = obdClient.sample(ObdSignal::Rpm, now, rpm.value, rpm.atMs);
    speed.valid = obdClient.sample(ObdSignal::Speed, now, speed.value, speed.atMs);
    gear_estimator.setAutomatic(obdClient.gearboxAnswers());
    gear_estimator.update(rpm, speed, now);

    ObdModuleData said;
    const bool fresh = obdClient.module(ObdModule::Gear, now, GEARBOX_GEAR_MAX_AGE_MS, said) && said.length == 1;
    const bool wasConfirmed = gearbox_gear.confirmed();
    if (fresh) gearbox_gear.update(said.data[0], obdClient.moduleAtMs(ObdModule::Gear), gear_estimator.gear());
    gear_shown = gearbox_gear.shown(gear_estimator.gear(), fresh);
    if (gearbox_gear.confirmed() && !wasConfirmed) {
        char text[LOG_EVENT_TEXT];
        snprintf(text, sizeof(text), "the gear from 7E1 22 3816 matches the calculated one: gear = byte - %u; from now on it is shown",
                 gearbox_gear.offset());
        log_event("GEARBOX", text);
    }
}

Gauge gauge;

// Live or from the tour, never old.
GaugeReading read_gauge(uint32_t now) {
    GaugeReading in;
    if (mode_is(DataMode::Live)) {
        in.hasRpm = obdClient.sample(ObdSignal::Rpm, now, in.rpm, in.rpmAtMs);
        in.hasSpeed = obdClient.value(ObdSignal::Speed, now, in.speed);
        in.gear = gear_shown;
    } else if (mode_is(DataMode::Tour)) {
        constexpr uint32_t STEP_MS = 120; // as often as the ECU answers
        const uint32_t step = (now - demo_tour.startMs()) / STEP_MS * STEP_MS;
        const DemoValues demo = demoValues(step, false);
        in.hasRpm = in.hasSpeed = true;
        in.rpm = demo.rpm;
        in.rpmAtMs = demo_tour.startMs() + step;
        in.speed = demo.speed;
        in.gear = demo.gear;
    }
    return in;
}

// As often as the screen is drawn, so that the needle moves evenly.
void gauge_lvgl_timer_cb(lv_timer_t *timer) {
    (void)timer;
    if (!lvgl_available) return;
    const uint32_t now = millis();
    if (current_page_index == PAGE_DASH) gauge.show(read_gauge(now), now);
    else gauge.rest();
}

// ---- The eight values -----------------------------------------------------------------------
ValueTile main_tiles[SlotData::SLOTS];
constexpr lv_coord_t MAIN_TILE_X[2] = {34, 800}; // left, right
constexpr lv_coord_t MAIN_TILE_Y = 84, MAIN_TILE_STEP = 113;

void refresh_main_page(bool force) {
    (void)force;
    ValueId chosen[SlotData::SLOTS], shown[SlotData::SLOTS];
    for (uint8_t i = 0; i < SlotData::SLOTS; ++i) chosen[i] = main_page_places.at(i);
    valuesToShow(chosen, SlotData::SLOTS, value_source, shown);
    for (uint8_t i = 0; i < SlotData::SLOTS; ++i) main_tiles[i].show(shown[i], value_source);
    ask_for(shown, SlotData::SLOTS);
}

// ---- The warning lights, in the header, and their message -----------------------------------
Telltales telltales;
constexpr uint8_t LIGHT_PAGES[TELLTALE_COUNT] = {PAGE_MOTOR, PAGE_DPF, PAGE_DPF, PAGE_MOTOR, PAGE_EGT, PAGE_MOTOR, PAGE_CARD};
constexpr lv_coord_t LIGHT_STEP = 112;
static_assert(TELLTALE_COUNT * LIGHT_STEP <= RIGHT_HIT.x1, "The lights would go under the Menu button");

HitArea light_area(uint8_t which) {
    const lv_coord_t x = static_cast<lv_coord_t>(which * LIGHT_STEP);
    return {x, 0, static_cast<lv_coord_t>(x + LIGHT_STEP - 1), 79};
}
constexpr HitArea MESSAGE_HIT = {0, 544, 1023, 599};

TellCard card_light() {
    switch (sdLogger.status()) {
        case SdLogStatus::NoCard: return TellCard::Missing;
        case SdLogStatus::Full: return TellCard::Full;
        case SdLogStatus::Error: return TellCard::Error;
        default: return TellCard::Ok;
    }
}

// On every page, so that the waiting times of the lights do not depend on what is open.
void update_telltales(uint32_t now) {
    const ValueSource &source = value_source;
    const auto read = [&](ObdSignal signal, float &value) {
        value = source.at(signal).value;
        return source.at(signal).state == ObdState::Value;
    };
    TelltaleInput in;
    in.nowMs = now;
    in.live = mode_is(DataMode::Live);
    in.hasRpm = read(ObdSignal::Rpm, in.rpm);
    in.hasSpeed = read(ObdSignal::Speed, in.speed);
    in.hasErrors = read(ObdSignal::DtcCount, in.errors);
    in.hasCoolant = read(ObdSignal::CoolantTemp, in.coolantC);
    in.hasBattery = read(ObdSignal::EcuVoltage, in.batteryV);
    in.dpf = background_level;
    in.dpfReason = background_reason;
    in.regenerating = source.regenerating;
    in.egt[0] = exhaust_analysis.row(DpfRow::Egt1);
    in.egt[1] = exhaust_analysis.row(DpfRow::Egt3);
    in.egt[2] = exhaust_analysis.row(DpfRow::Egt4);
    in.card = card_light();
    telltales.update(in);
}

lv_color_t light_color(TellColor color) {
    switch (color) {
        case TellColor::Blue: return value_color(ValueColor::Blue);
        case TellColor::Yellow: return value_color(ValueColor::Yellow);
        case TellColor::Orange: return value_color(ValueColor::Orange);
        case TellColor::Red: return value_color(ValueColor::Red);
        default: return lv_color_hex(COLOR_LINE);
    }
}

// The long reasons of the DPF are written in smaller letters, on one line.
void show_message_text(const char *text, lv_color_t color) {
    static const char *measured = nullptr; // a constant text, another one in each language
    static lv_coord_t measuredFor = 0;
    // V13.9: with the picture button turned on, the message leaves it the right end of the footer.
    const lv_coord_t room = shot_button_enabled ? SHOT_MESSAGE_HIT.x1 - 24 : 1000;
    if (text != measured || room != measuredFor) {
        measured = text;
        measuredFor = room;
        for (const lv_font_t *font : {&lv_font_montserrat_30, &lv_font_montserrat_24, &lv_font_montserrat_20}) {
            lv_obj_set_style_text_font(message_text, font, 0);
            if (lv_txt_get_width(text, strlen(text), font, 0, LV_TEXT_FLAG_NONE) <= room) break;
        }
    }
    set_label(message_text, text, color, true);
}

void refresh_telltales() {
    if (current_page_index != PAGE_DASH) {
        set_visible(header_flame, telltales.color(Telltale::Regen) != TellColor::Off);
        return;
    }
    for (uint8_t i = 0; i < TELLTALE_COUNT; ++i) {
        const lv_color_t color = light_color(telltales.color(static_cast<Telltale>(i)));
        if (lv_obj_get_style_img_recolor(header_lights[i], LV_PART_MAIN).full != color.full)
            lv_obj_set_style_img_recolor(header_lights[i], color, 0);
    }
    const TellMessage &message = telltales.message();
    const bool shown = message.source != Telltale::Count;
    if (shown) {
        const bool dark = message.color == TellColor::Yellow || message.color == TellColor::Orange;
        set_box_color(message_bar, message.color == TellColor::Red ? lv_color_hex(COLOR_DANGER) :
                                   message.color == TellColor::Blue ? lv_color_hex(0x1565C0) : light_color(message.color));
        show_message_text(tr(message.text), dark ? palette_black : palette_white);
    }
    set_visible(message_bar, shown);
    refresh_shot_button();
}

// A light opens its page; the message is only closed, and the light stays.
void tap_main_page(const lv_point_t &point) {
    if (telltales.message().source != Telltale::Count && hit(MESSAGE_HIT, point)) {
        buzzer_feedback_on_page_navigation();
        telltales.dismiss();
        refresh_telltales();
        return;
    }
    uint8_t target = PAGE_COUNT;
    for (uint8_t i = 0; i < TELLTALE_COUNT; ++i)
        if (hit(light_area(i), point)) target = LIGHT_PAGES[i];
    if (target == PAGE_COUNT && point.x >= 768) target = PAGE_DASH + 1; // the right quarter
    if (target == PAGE_COUNT) return;
    buzzer_feedback_on_page_navigation();
    open_page(target);
}

// The values, the lights and the visible page. Runs in the LVGL task.
void live_values_lvgl_timer_cb(lv_timer_t *timer) {
    (void)timer;
    ++screen_beats;
    if (!lvgl_available) return;
    const uint32_t now = millis();
    const bool changed = update_data_mode(now);
    if (changed) {
        refresh_header();
        refresh_current_page_footer();
    }
    read_values(now);
    update_background_verdict(now);
    update_telltales(now);
    refresh_page_values(changed);
    refresh_telltales();
}

void make_main_page(lv_obj_t *page) {
    gauge.make(page);
    for (uint8_t i = 0; i < SlotData::SLOTS; ++i)
        main_tiles[i].make(page, MAIN_TILE_X[i / 4], MAIN_TILE_Y + (i % 4) * MAIN_TILE_STEP, &style_ui_value, 38);
}
