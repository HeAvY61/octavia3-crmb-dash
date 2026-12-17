#pragma once
// The Masina (Car) page. Included once, from the sketch, in the order given there.

// The short word on the Car page for each level.
const char *dpf_short_word(DpfLevel level) {
    switch (level) {
        case DpfLevel::Ok: return tr("FINE");
        case DpfLevel::Attention: return tr("ATTENTION");
        case DpfLevel::RegenNeeded: return tr("REGEN DUE");
        case DpfLevel::RegenActive: return tr("REGENERATING");
        case DpfLevel::Critical: return tr("CRITICAL");
        default: return tr("NO DATA");
    }
}

// On the Car page a value within limits is white, not green.
lv_color_t car_limit_color(DpfLimit limit) {
    return limit == DpfLimit::Normal ? palette_white : exhaust_limit_color(limit);
}

lv_obj_t *car_dpf_box = nullptr, *car_dpf_name = nullptr, *car_dpf_word = nullptr, *car_dpf_note = nullptr;
lv_obj_t *car_dpf_reason = nullptr, *car_soot = nullptr, *car_distance = nullptr;
lv_obj_t *car_egt_captions[3] = {}, *car_egt_values[3] = {};
constexpr uint8_t CAR_VALUES = sizeof(CAR_PAGE_VALUES) / sizeof(CAR_PAGE_VALUES[0]);
ValueTile car_tiles[CAR_VALUES];
// The three bands, from top to bottom, and the pages of their "i" buttons.
constexpr lv_coord_t BAND_Y[3] = {72, 218, 430};
constexpr lv_coord_t BAND_H[3] = {140, 206, 120};
constexpr uint8_t BAND_PAGES[3] = {PAGE_MOTOR, PAGE_DPF, PAGE_EGT};
constexpr lv_coord_t INFO_HIT_X = 890;

void refresh_car_page(bool force) {
    (void)force;
    const uint32_t now = millis();
    for (uint8_t i = 0; i < CAR_VALUES; ++i) car_tiles[i].show(CAR_PAGE_VALUES[i], value_source);
    ask_for(CAR_PAGE_VALUES, CAR_VALUES);

    const DpfInput &input = exhaust_input;
    const DpfAnalysis &analysis = exhaust_analysis;
    const DpfAnalysis &shown = filtered_dpf_verdict(analysis, now);
    bool darkText = false;
    const lv_color_t boxColor = dpf_level_color(shown.level, darkText);
    const lv_color_t textColor = darkText ? palette_black : palette_white;
    set_box_color(car_dpf_box, boxColor);
    set_label(car_dpf_name, "DPF", textColor, true);
    set_label(car_dpf_word, mode_is(DataMode::LastValues) ? tr("NO VERDICT") : dpf_short_word(shown.level), textColor, true);
    const bool partial = analysis.available < analysis.total || analysis.unconfirmed;
    set_label(car_dpf_note, partial ? tr("guidance") : "", textColor, true);
    set_label(car_dpf_reason, shown.level == DpfLevel::Ok ? "" : tr(shown.lines[0]), palette_white, true);

    const uint8_t soot = static_cast<uint8_t>(DpfRow::SootMeasured); // as on the main page
    const uint8_t distance = static_cast<uint8_t>(DpfRow::Distance);
    const float sootGrams = dpfDisplayValue(DpfRow::SootMeasured, input.rows[soot].value);
    set_value_label(car_soot, analysis.rows[soot] != DpfLimit::Missing, fabsf(sootGrams) < 99.95f ? "%.1f" : "%.0f",
                    sootGrams, car_limit_color(analysis.rows[soot]));
    set_value_label(car_distance, analysis.rows[distance] != DpfLimit::Missing, "%.0f",
                    dpfDisplayValue(DpfRow::Distance, input.rows[distance].value), car_limit_color(DpfLimit::Neutral));

    const char *const egtNames[3] = {"1 turbo", tr("3 DPF inlet"), tr("4 DPF outlet")};
    const char *const egtFaults[3] = {tr("1 turbo: sensor?"), tr("3 inlet: sensor?"), tr("4 outlet: sensor?")};
    for (uint8_t i = 0; i < 3; ++i) {
        const DpfRow row = static_cast<DpfRow>(static_cast<uint8_t>(DpfRow::Egt1) + i);
        const DpfLimit limit = analysis.row(row);
        set_value_label(car_egt_values[i], limit != DpfLimit::Missing, "%.0f",
                        dpfDisplayValue(row, input.at(row).value), car_limit_color(limit));
        const bool fault = limit == DpfLimit::Suspect;
        set_label(car_egt_captions[i], fault ? egtFaults[i] : egtNames[i],
                          fault ? exhaust_limit_color(limit) : lv_color_hex(COLOR_CAPTION), true);
    }
}

void make_car_page(lv_obj_t *page) {
    lv_obj_t *bands[3];
    for (uint8_t i = 0; i < 3; ++i) {
        bands[i] = make_box(page, &style_ui_band, 8, BAND_Y[i], 1008, BAND_H[i]);
        const lv_coord_t height = BAND_H[i] > 120 ? 110 : 100;
        make_button(bands[i], "i", &style_ui_word, 896, (BAND_H[i] - height) / 2, 102, height);
    }
    // Motor
    make_label(bands[0], tr("Engine"), &style_ui_text, 18, 54);
    for (uint8_t i = 0; i < CAR_VALUES; ++i) car_tiles[i].make(bands[0], 160 + i * 230, 14, &style_ui_number, 38);
    // DPF: the state as colour and word, the soot and the distance, then the reason.
    car_dpf_box = make_box(bands[1], &style_ui_band, 10, 10, 382, 124);
    car_dpf_name = make_label(car_dpf_box, "DPF", &style_ui_text, 14, 6);
    car_dpf_word = make_label(car_dpf_box, tr("NO DATA"), &style_ui_word, 0, 0);
    lv_obj_set_style_text_letter_space(car_dpf_word, -2, 0); // room for "DE REGENERAT"
    lv_obj_align(car_dpf_word, LV_ALIGN_CENTER, 0, 14);
    car_dpf_note = make_label(car_dpf_box, "", &style_ui_caption, 0, 0);
    lv_obj_align(car_dpf_note, LV_ALIGN_TOP_RIGHT, -14, 10);
    make_label(bands[1], tr("Soot g"), &style_ui_caption, 412, 16);
    car_soot = make_label(bands[1], "--", &style_ui_number, 412, 56);
    // The distance is centred in its column, so that it does not stick to the soot.
    lv_obj_t *distanceCaption = make_label(bands[1], tr("Since regen. km"), &style_ui_caption, 632, 16);
    car_distance = make_label(bands[1], "--", &style_ui_number, 632, 56);
    lv_obj_t *const distanceColumn[] = {distanceCaption, car_distance};
    for (lv_obj_t *label : distanceColumn) {
        lv_obj_set_width(label, 260);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    }
    car_dpf_reason = make_label(bands[1], "", &style_ui_text, 14, 138);
    lv_obj_set_size(car_dpf_reason, 874, 66);
    lv_obj_set_style_text_line_space(car_dpf_reason, -2, 0);
    lv_label_set_long_mode(car_dpf_reason, LV_LABEL_LONG_WRAP);
    // EGT
    make_label(bands[2], "EGT C", &style_ui_text, 18, 44);
    for (uint8_t i = 0; i < 3; ++i) {
        const lv_coord_t x = 160 + i * 245;
        car_egt_captions[i] = make_label(bands[2], "", &style_ui_caption, x, 8);
        car_egt_values[i] = make_label(bands[2], "--", &style_ui_number, x, 40);
    }
}

void tap_car_page(const lv_point_t &point) {
    if (point.x < INFO_HIT_X) return;
    for (uint8_t i = 0; i < 3; ++i) {
        if (point.y < BAND_Y[i] || point.y >= BAND_Y[i] + BAND_H[i]) continue;
        buzzer_feedback_on_page_navigation();
        open_page(BAND_PAGES[i]);
        return;
    }
}
