#pragma once
// The simple DPF and EGT pages: large values, without the limits. Included once, from the sketch, in the order given there.

// One value of the exhaust: its number, how far it is from the limit, and a short note.
class ExhaustCard {
public:
    void make(lv_obj_t *page, const HitArea &area, DpfRow row, const char *title, const char *unit, uint8_t decimals,
              float full, const char *note) {
        row_ = row;
        decimals_ = decimals;
        full_ = full;
        note_ = note;
        lv_obj_t *box = make_box(page, &style_ui_band, area);
        const lv_coord_t width = area.x2 - area.x1 + 1;
        make_label(box, title, &style_ui_caption, 18, 10);
        number_ = make_label(box, "--", &style_ui_card, 18, 50);
        make_right_label(box, unit, &style_ui_text, width - 18, 78);
        bar_.make(box, 18, 124, width - 36, 10);
        noteLabel_ = make_label(box, "", &style_ui_small, 18, 144);
    }
    // The large cards of the EGT page
    void makeLarge(lv_obj_t *page, const HitArea &area, DpfRow row, const char *title, const char *place, float full, const char *note) {
        row_ = row;
        full_ = full;
        note_ = note;
        lv_obj_t *box = make_box(page, &style_ui_band, area);
        const lv_coord_t width = area.x2 - area.x1 + 1;
        make_label(box, title, &style_ui_text, 20, 16);
        make_label(box, place, &style_ui_caption, 20, 56);
        number_ = make_label(box, "--", &style_ui_number, 20, 116);
        make_right_label(box, "C", &style_ui_text, width - 20, 158);
        bar_.make(box, 20, 228, width - 40, 12);
        noteLabel_ = make_label(box, "", &style_ui_caption, 20, 260);
    }
    void show() {
        const DpfLimit limit = exhaust_analysis.row(row_);
        const ObdReading &reading = exhaust_input.at(row_);
        const bool known = limit != DpfLimit::Missing;
        const float value = dpfDisplayValue(row_, reading.value);
        const lv_color_t color = exhaust_limit_color(limit);
        char text[16] = "--";
        if (known) snprintf(text, sizeof(text), "%.*f", decimals_, static_cast<double>(value));
        set_label(number_, text, color);
        bar_.show(known ? max(value, 0.0f) / full_ : -1.0f, color);
        const bool fault = limit == DpfLimit::Suspect;
        set_label(noteLabel_, fault ? tr("Sensor?") : known ? tr(note_) : missing_value_reason(reading.state),
                          fault ? color : lv_color_hex(COLOR_CAPTION), true);
    }

private:
    DpfRow row_ = DpfRow::SootCalculated;
    uint8_t decimals_ = 0;
    float full_ = 1;         // the end of the bar
    const char *note_ = "";  // English
    lv_obj_t *number_ = nullptr, *noteLabel_ = nullptr;
    PartBar bar_;
};

// ---- DPF
constexpr uint8_t DPF_CARDS = 5;
ExhaustCard dpf_cards[DPF_CARDS];
VerdictBand dpf_simple_band;
constexpr HitArea DPF_LIMITS_HIT = {684, 364, 1011, 447};
constexpr HitArea DPF_REGENS_HIT = {684, 456, 1011, 539};

HitArea dpf_card_area(uint8_t i) { return grid_area(i, 3, 12, 174, 328, 182, 8); }

void refresh_dpf_page(bool force) {
    (void)force;
    for (ExhaustCard &card : dpf_cards) card.show();
    show_dpf_verdict(dpf_simple_band, filtered_dpf_verdict(exhaust_analysis, millis()), exhaust_analysis);
}

void make_dpf_page(lv_obj_t *page) {
    lv_obj_t *band = make_box(page, &style_ui_band, 12, 76, 1000, 92);
    dpf_simple_band.band = band;
    dpf_simple_band.title = make_label(band, "", &style_ui_text, 18, 4);
    dpf_simple_band.lines[0] = make_label(band, "", &style_exhaust_text, 18, 40);
    dpf_simple_band.lines[1] = make_label(band, "", &style_exhaust_text, 18, 64);
    dpf_simple_band.note = make_right_label(band, "", &style_exhaust_small, 982, 10);
    dpf_cards[0].make(page, dpf_card_area(0), DpfRow::SootCalculated, tr("Calculated soot"), "g", 1, 40, TEXT("normal up to 24"));
    dpf_cards[1].make(page, dpf_card_area(1), DpfRow::SootMeasured, tr("Measured soot"), "g", 1, 30, TEXT("attention from 24"));
    dpf_cards[2].make(page, dpf_card_area(2), DpfRow::Distance, tr("Since regeneration"), "km", 0, 300, TEXT("in town 150-300"));
    dpf_cards[3].make(page, dpf_card_area(3), DpfRow::Pressure, tr("Pressure"), "hPa", 0, 250, TEXT("under load 50-150"));
    dpf_cards[4].make(page, dpf_card_area(4), DpfRow::AshMass, tr("Ash"), "g", 1, 80, TEXT("maximum 80"));
    make_button(page, tr("Limits and details"), &style_ui_item, DPF_LIMITS_HIT);
    make_button(page, tr("Regeneration history"), &style_ui_item, DPF_REGENS_HIT);
}

// Beside the buttons a touch anywhere is "Back", as on the other pages of details.
void tap_dpf_page(const lv_point_t &point) {
    buzzer_feedback_on_page_navigation();
    if (hit(DPF_LIMITS_HIT, point)) open_page(PAGE_DPF_TABLE);
    else if (hit(DPF_REGENS_HIT, point)) open_page(PAGE_REGEN);
    else go_back();
}

// ---- EGT
ExhaustCard egt_cards[3];
constexpr HitArea EGT_LIMITS_HIT = {348, 440, 675, 529};

void refresh_egt_page(bool force) {
    (void)force;
    for (ExhaustCard &card : egt_cards) card.show();
}

void make_egt_page(lv_obj_t *page) {
    const auto area = [](uint8_t i) { return grid_area(i, 3, 12, 84, 328, 340, 8); };
    egt_cards[0].makeLarge(page, area(0), DpfRow::Egt1, tr("Sensor 1"), tr("before the turbo"), 800, TEXT("under load 400-650\nmaximum 800"));
    egt_cards[1].makeLarge(page, area(1), DpfRow::Egt3, tr("Sensor 3"), tr("before the DPF"), 750, TEXT("normal 150-300\nmaximum 750"));
    egt_cards[2].makeLarge(page, area(2), DpfRow::Egt4, tr("Sensor 4"), tr("after the DPF"), 750, TEXT("normal 130-280\nmaximum 750"));
    make_button(page, tr("Limits and details"), &style_ui_item, EGT_LIMITS_HIT);
}

void tap_egt_page(const lv_point_t &point) {
    buzzer_feedback_on_page_navigation();
    if (hit(EGT_LIMITS_HIT, point)) open_page(PAGE_EGT_TABLE);
    else go_back();
}
