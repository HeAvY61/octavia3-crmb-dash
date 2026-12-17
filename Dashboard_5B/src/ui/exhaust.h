#pragma once
// The DPF and EGT tables with the limits. Included once, from the sketch, in the order given there.

lv_color_t exhaust_limit_color(DpfLimit limit) {
    if (value_source.old) return value_color(ValueColor::Grey);
    switch (limit) {
        case DpfLimit::Normal: return lv_color_hex(0x81C784);
        case DpfLimit::Amber:
        case DpfLimit::Suspect: return lv_color_hex(0xFFD740);
        case DpfLimit::Orange: return lv_color_hex(0xFF9100);
        case DpfLimit::Red: return lv_color_hex(0xFF5252);
        case DpfLimit::Neutral: return palette_white;
        default: return lv_palette_main(LV_PALETTE_GREY);
    }
}

const char *missing_value_reason(ObdState state) {
    switch (state) {
        case ObdState::NoIdentifier: return tr("no identifier");
        case ObdState::Unsupported: return tr("refused by ECU");
        case ObdState::NeedsSession: return tr("needs session");
        case ObdState::NoReply: return tr("no answer");
        default: return tr("waiting");
    }
}

void format_exhaust_value(DpfRow row, float raw, char *text, size_t size) {
    const double value = static_cast<double>(dpfDisplayValue(row, raw));
    switch (row) {
        case DpfRow::SootCalculated:
        case DpfRow::SootMeasured:
        case DpfRow::AshMass: snprintf(text, size, "%.1f g", value); break;
        case DpfRow::Pressure:
        case DpfRow::Offset: snprintf(text, size, "%.1f hPa", value); break;
        case DpfRow::Distance: snprintf(text, size, "%.0f km", value); break;
        case DpfRow::Lock:
            if (value == 0.0) snprintf(text, size, tr("Allowed"));
            else snprintf(text, size, tr("Locked: code %.0f"), value);
            break;
        default: snprintf(text, size, "%.0f C", value); break;
    }
}

// Colour of the verdict band; "darkText" on light backgrounds.
lv_color_t dpf_level_color(DpfLevel level, bool &darkText) {
    darkText = level == DpfLevel::Attention || level == DpfLevel::RegenNeeded;
    switch (level) {
        case DpfLevel::Ok: return lv_color_hex(0x2E7D32);
        case DpfLevel::Attention: return lv_color_hex(0xFFD740);
        case DpfLevel::RegenNeeded: return lv_color_hex(0xFF9100);
        case DpfLevel::RegenActive: return lv_color_hex(0x1565C0);
        case DpfLevel::Critical: return lv_color_hex(0xC62828);
        default: return lv_color_hex(0x455A64); // grey: insufficient data
    }
}

// Background and text with good contrast; the words say the same thing as the colour.
struct VerdictBand {
    lv_obj_t *band, *title, *lines[2], *note;
};

void show_dpf_verdict(const VerdictBand &place, const DpfAnalysis &shown, const DpfAnalysis &current) {
    bool darkText = false;
    const lv_color_t bandColor = dpf_level_color(shown.level, darkText);
    const lv_color_t textColor = darkText ? palette_black : palette_white;
    set_box_color(place.band, bandColor);
    set_label(place.title, tr(shown.headline), textColor, true);
    for (uint8_t i = 0; i < 2; ++i) set_label(place.lines[i], tr(shown.lines[i]), textColor, true);

    char note[64] = "";
    if (current.available < current.total || current.unconfirmed) {
        snprintf(note, sizeof(note), tr("Guidance: %u of %u parameters%s"), current.available, current.total,
                 current.unconfirmed ? tr(", unconfirmed values") : "");
    }
    set_label(place.note, note, textColor);
}

// The verdict shown on screen, the same on the Car page and in the DPF
// table. While there is no verdict yet, confirmation is not awaited. When
// one of the two pages is opened from elsewhere, show_page() starts it over.
const DpfAnalysis &filtered_dpf_verdict(const DpfAnalysis &analysis, uint32_t now) {
    static bool wasLive = false; // the verdict of another source is not waited for
    const bool live = mode_is(DataMode::Live);
    static DpfLevel shownLevel = DpfLevel::Unknown;
    if (!live || !wasLive || shownLevel == DpfLevel::Unknown) dpf_verdict_filter.reset();
    wasLive = live;
    const DpfAnalysis &shown = dpf_verdict_filter.update(analysis, now);
    shownLevel = shown.level;
    return shown;
}

// The three values of 22 14F5 (src/dpf_raw.h), only where the ECU gives no value in hPa.
// The limits are for the corrected one; the read one and the offset stay white.
bool dpf_raw_shown = false;

void set_dpf_raw_visible(bool visible) {
    if (dpf_raw_corrected == nullptr || visible == dpf_raw_shown) return;
    dpf_raw_shown = visible;
    for (lv_obj_t *label : {dpf_raw_corrected, dpf_raw_captions[0], dpf_raw_captions[1]}) {
        if (visible) lv_obj_clear_flag(label, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    }
}

bool show_dpf_raw(DpfRow row, DpfLimit limit, uint32_t now, char *text, size_t textSize, char *note, size_t noteSize) {
    constexpr bool scaled = DPF_RAW_HPA_PER_UNIT > 0.0f;
    int16_t raw = 0;
    uint32_t atMs = 0;
    const bool known = obdClient.rawPressure(now, raw, atMs);
    const bool measured = dpf_raw_offset.measured();
    const int16_t offset = dpf_raw_offset.value();
    if (row == DpfRow::Offset) {
        if (!known && !measured) return false;
        formatDpfRaw(text, textSize, true, offset);
        snprintf(note, noteSize, tr("%s\nthe one of the ECU (IDE00428) is not read yet"),
                 !measured ? tr("default; measured with the engine stopped") :
                 scaled ? tr("hPa, unconfirmed; measured by the board") : tr("raw, unconfirmed; measured by the board"));
        return true;
    }
    if (!known) return false; // the usual reason, for example "refused by ECU"
    formatDpfRaw(text, textSize, true, raw);
    char corrected[16];
    formatDpfRaw(corrected, sizeof(corrected), true, static_cast<int32_t>(raw) - offset);
    set_label(dpf_raw_corrected, corrected, scaled ? exhaust_limit_color(limit) : palette_white);
    set_dpf_raw_visible(true);
    note[0] = 0; // the captions say it
    return true;
}

// Runs only in the LVGL task or under the mutex.
void refresh_exhaust_page(uint8_t page) {
    const uint32_t now = millis();
    const DpfInput &input = exhaust_input;
    const ObdReading &ashVolume = exhaust_ash_volume;
    const DpfAnalysis &analysis = exhaust_analysis;
    const lv_color_t noteColor = lv_palette_lighten(LV_PALETTE_GREY, 1);

    int16_t rawNow = 0;
    uint32_t rawAtMs = 0;
    const bool boardPressure = mode_is(DataMode::Live) && (analysis.row(DpfRow::Pressure) == DpfLimit::Missing ||
                                         !input.at(DpfRow::Pressure).standard);
    if (page == PAGE_DPF_TABLE && (!boardPressure || !obdClient.rawPressure(now, rawNow, rawAtMs))) set_dpf_raw_visible(false);
    const uint8_t first = static_cast<uint8_t>(page == PAGE_DPF_TABLE ? DpfRow::SootCalculated : DpfRow::Egt1);
    const uint8_t last = static_cast<uint8_t>(page == PAGE_DPF_TABLE ? DpfRow::Lock : DpfRow::Egt4);
    for (uint8_t i = first; i <= last; ++i) {
        const DpfRow row = static_cast<DpfRow>(i);
        const DpfLimit limit = analysis.rows[i];
        const ObdReading &reading = input.rows[i];
        char text[32] = "--";
        char note[96] = "";
        const bool raw = page == PAGE_DPF_TABLE && boardPressure && // never next to a value of the ECU in hPa
                         (row == DpfRow::Pressure || row == DpfRow::Offset) &&
                         show_dpf_raw(row, limit, now, text, sizeof(text), note, sizeof(note));
        if (raw) {
            // The read value and the offset have no limits of their own: white, like distance.
            set_label(exhaust_values[i], text, strcmp(text, "--") == 0 ? exhaust_limit_color(limit) : palette_white);
            set_label(exhaust_notes[i], note, noteColor);
            continue;
        }
        if (limit == DpfLimit::Missing) {
            snprintf(note, sizeof(note), "%s", missing_value_reason(reading.state));
        } else {
            format_exhaust_value(row, reading.value, text, sizeof(text));
            const char *fault = limit == DpfLimit::Suspect ? tr("Sensor?") : "";
            const char *separator = fault[0] != '\0' ? "\n" : "";
            if (!reading.standard)
                snprintf(note, sizeof(note), tr("%s%sunconfirmed\n%s"), fault, separator, obdClient.source(exhaust_signals[i]));
            else snprintf(note, sizeof(note), "%s", fault);
        }
        set_label(exhaust_values[i], text, exhaust_limit_color(limit));
        set_label(exhaust_notes[i], note,
                          limit == DpfLimit::Suspect ? exhaust_limit_color(limit) : noteColor);
    }

    if (page == PAGE_EGT_TABLE) return;
    // The volume is not part of the analysis: it has no known identifier.
    char volume[48];
    if (ashVolume.state == ObdState::Value)
        snprintf(volume, sizeof(volume), "vol. %.3f l\n%s", static_cast<double>(ashVolume.value),
                 ashVolume.standard ? "" : tr("unconfirmed"));
    else // with the mass missing too, its reason is beside it and says enough
        snprintf(volume, sizeof(volume), "vol. --\n%s",
                 exhaust_input.at(DpfRow::AshMass).state != ObdState::Value ? "" : missing_value_reason(ashVolume.state));
    set_label(dpf_ash_volume_label, volume, noteColor);

    const VerdictBand band = {dpf_verdict_band, dpf_verdict_title, {dpf_verdict_lines[0], dpf_verdict_lines[1]}, dpf_verdict_note};
    show_dpf_verdict(band, filtered_dpf_verdict(analysis, now), analysis);
}

void refresh_dpf_table(bool force) {
    (void)force;
    refresh_exhaust_page(PAGE_DPF_TABLE);
}

void refresh_egt_table(bool force) {
    (void)force;
    refresh_exhaust_page(PAGE_EGT_TABLE);
}

// ---- The Car page and the pages opened from buttons ----------------------
// White = normal, grey = "--"; state colours only where the guide gives limits.

// The verdict behind any page, for the warning lights: from sensors 3 and 4 and from 01 8B
// (analyzeDpf), with a filter of its own. Runs in the LVGL task, with or without a card: the
// values come from the background reading and expire after at most 60 s.
const char *background_reason = "";

void update_background_verdict(uint32_t now) {
    static DpfVerdictFilter filter;
    if (!mode_is(DataMode::Live)) {
        filter.reset();
        background_level = DpfLevel::Unknown;
        background_reason = "";
        return;
    }
    const DpfAnalysis &verdict = filter.update(exhaust_analysis, now);
    background_level = verdict.level;
    background_reason = verdict.lines[0];
}

// A whole column in a single label: one line for each row.
void make_exhaust_column(lv_obj_t *page, const char *text, lv_style_t *style, lv_coord_t x, lv_coord_t y, lv_coord_t pitch) {
    lv_obj_t *label = make_label(page, text, style, x, y);
    const lv_coord_t lineHeight = lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN));
    lv_obj_set_style_text_line_space(label, pitch - lineHeight, 0);
}

lv_style_t style_exhaust_small;  // 16 px: table headings, source of the value
lv_style_t style_exhaust_limit;  // 16 px: the limits in the DPF table
lv_style_t style_exhaust_text;   // 20 px: parameters, EGT limits, reasons

void make_exhaust_styles() {
    make_text_style(style_exhaust_small, &lv_font_montserrat_16);
    lv_style_set_text_color(&style_exhaust_small, lv_palette_lighten(LV_PALETTE_GREY, 1));
    make_text_style(style_exhaust_limit, &lv_font_montserrat_16, 0xE0E0E0);
    make_text_style(style_exhaust_text, &lv_font_montserrat_20);
}

// All the lines between rows, drawn by a single object.
// The vertical segments of the path fall outside the page.
void make_exhaust_grid(lv_obj_t *page, lv_point_t *points, uint8_t lines, lv_coord_t top, lv_coord_t pitch) {
    for (uint8_t i = 0; i < lines; ++i) {
        const lv_coord_t y = i * pitch;
        points[2 * i] = {static_cast<lv_coord_t>(i % 2 ? 1060 : 0), y};
        points[2 * i + 1] = {static_cast<lv_coord_t>(i % 2 ? 0 : 1060), y};
    }
    lv_obj_t *grid = lv_line_create(page);
    lv_line_set_points(grid, points, 2 * lines);
    lv_obj_set_pos(grid, -18, top);
    lv_obj_set_style_line_width(grid, 1, 0);
    lv_obj_set_style_line_color(grid, lv_color_hex(0x37474F), 0);
}

void make_dpf_table_page(lv_obj_t *page) {
    dpf_verdict_band = lv_obj_create(page);
    lv_obj_remove_style_all(dpf_verdict_band);
    lv_obj_set_pos(dpf_verdict_band, 8, 74);
    lv_obj_set_size(dpf_verdict_band, 1008, 102);
    lv_obj_set_style_bg_opa(dpf_verdict_band, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(dpf_verdict_band, 8, 0);
    lv_obj_clear_flag(dpf_verdict_band, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    dpf_verdict_title = make_label(dpf_verdict_band, "", &style_ui_text, 14, 6);
    dpf_verdict_lines[0] = make_label(dpf_verdict_band, "", &style_exhaust_text, 14, 46);
    dpf_verdict_lines[1] = make_label(dpf_verdict_band, "", &style_exhaust_text, 14, 72);
    dpf_verdict_note = make_label(dpf_verdict_band, "", &style_exhaust_small, 0, 0);
    lv_obj_align(dpf_verdict_note, LV_ALIGN_TOP_RIGHT, -14, 12);

    constexpr lv_coord_t top = 202, pitch = 48;
    constexpr lv_coord_t valueX = 244, noteRight = 614, normalX = 626, maximX = 828;
    constexpr lv_coord_t line1 = top + 6, line2 = top + 25; // the two lines of a row
    make_label(page, tr("Parameter"), &style_exhaust_small, 14, 180);
    make_label(page, tr("Value"), &style_exhaust_small, valueX, 180);
    make_label(page, tr("Normal"), &style_exhaust_small, normalX, 180);
    make_label(page, tr("Maximum"), &style_exhaust_small, maximX, 180);
    make_exhaust_column(page,
        tr("Calculated soot\nMeasured soot\nOil ash\nDifferential pressure\n"
           "Pressure offset\nDistance since regen.\nRegeneration lock"),
        &style_exhaust_text, 14, top + 13, pitch);
    make_exhaust_column(page,
        tr("4-6 g after regen.\n-5...+6 g after regen.\n0-65 g\n3-12 hPa at idle\n"
           "-3...+3 hPa\n150-300 km in town\n0"),
        &style_exhaust_limit, normalX, line1, pitch);
    make_exhaust_column(page,
        tr("up to 23-24 g\nthen ~2 x calculated\n0-0.14 l\n50-150 hPa under load\n"
           "engine stopped\n400-700 out of town\nregeneration allowed"),
        &style_exhaust_limit, normalX, line2, pitch);
    make_exhaust_column(page,
        tr("30 g: none on the road\n24 g: attention\n80 g\n25 hPa at idle\n"
           "+/-10 hPa\nalways under 120 km:\nnot 0"),
        &style_exhaust_limit, maximX, line1, pitch);
    make_exhaust_column(page,
        tr("40 g: risk of fire\n30 g: critical\n0.175 l\n250 hPa under load\n"
           "sensor G450\ninterrupted regen.\nregeneration locked"),
        &style_exhaust_limit, maximX, line2, pitch);
    static lv_point_t gridPoints[16];
    make_exhaust_grid(page, gridPoints, 8, top, pitch);

    for (uint8_t i = 0; i <= static_cast<uint8_t>(DpfRow::Lock); ++i) {
        const lv_coord_t y = top + i * pitch;
        exhaust_values[i] = make_label(page, "--", &style_ui_text, valueX, y + 8);
        exhaust_notes[i] = make_label(page, "", &style_exhaust_small, 0, 0);
        lv_obj_set_style_text_align(exhaust_notes[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(exhaust_notes[i], LV_ALIGN_RIGHT_MID, noteRight - 1024, y + pitch / 2 - 300);
    }
    // Raw pressure: "42 citita  37 corectata" (read, corrected), room for 4 digits. The first number is the usual label.
    const lv_coord_t pressureY = top + static_cast<uint8_t>(DpfRow::Pressure) * pitch;
    dpf_raw_captions[0] = make_label(page, DPF_RAW_HPA_PER_UNIT > 0.0f ? tr("read\nhPa") : tr("read\nraw"), &style_exhaust_small,
                                             valueX + 84, pressureY + 6);
    dpf_raw_corrected = make_label(page, "--", &style_ui_text, valueX + 142, pressureY + 8);
    dpf_raw_captions[1] = make_label(page, DPF_RAW_HPA_PER_UNIT > 0.0f ? tr("corrected\nhPa, unconfirmed") : tr("corrected\nraw, unconfirmed"),
                                             &style_exhaust_small, valueX + 226, pressureY + 6);
    for (lv_obj_t *label : {dpf_raw_corrected, dpf_raw_captions[0], dpf_raw_captions[1]})
        lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    // The volume sits between the mass and its source.
    dpf_ash_volume_label = make_label(page, "", &style_exhaust_small, valueX + 114,
                                              top + static_cast<uint8_t>(DpfRow::AshMass) * pitch + 6);
}

void make_egt_table_page(lv_obj_t *page) {
    constexpr lv_coord_t top = 124, pitch = 128;
    constexpr lv_coord_t valueX = 198, noteX = 374, normalX = 514, regenX = 712, maximX = 866;
    make_label(page, tr("Sensor"), &style_exhaust_text, 14, 98);
    make_label(page, tr("Value"), &style_exhaust_text, valueX, 98);
    make_label(page, tr("Normal"), &style_exhaust_text, normalX, 98);
    make_label(page, tr("Regenerating"), &style_exhaust_text, regenX, 98);
    make_label(page, tr("Maximum"), &style_exhaust_text, maximX, 98);
    const char *const names[3] = {tr("Sensor 1\nbefore the turbo"), tr("Sensor 3\nbefore the DPF"), tr("Sensor 4\nafter the DPF")};
    const char *const normal[3] = {tr("150-350 C at idle\n400-650 C loaded"), "150-300 C", "130-280 C"};
    static const char *const regen[3] = {"550-750 C", "580-650 C", "600-680 C"};
    const char *const maxim[3] = {"800-850 C", tr("750 C\nunder 500 C\nin regen."), "750-800 C"};
    static lv_point_t gridPoints[8];
    make_exhaust_grid(page, gridPoints, 4, top, pitch);
    for (uint8_t i = 0; i < 3; ++i) {
        const uint8_t row = static_cast<uint8_t>(DpfRow::Egt1) + i;
        const lv_coord_t middle = top + i * pitch + pitch / 2;
        make_exhaust_cell(page, names[i], &style_exhaust_text, 14, middle);
        exhaust_values[row] = make_exhaust_cell(page, "--", &style_ui_word, valueX, middle);
        exhaust_notes[row] = make_exhaust_cell(page, "", &style_exhaust_small, noteX, middle);
        make_exhaust_cell(page, normal[i], &style_exhaust_text, normalX, middle);
        make_exhaust_cell(page, regen[i], &style_exhaust_text, regenX, middle);
        make_exhaust_cell(page, maxim[i], &style_exhaust_text, maximX, middle);
    }
    make_label(page, tr("Sensor 2 may be missing on the CRMB engine; it can then show a constant 0 C, without an error."),
                       &style_exhaust_small, 14, 518);
}
