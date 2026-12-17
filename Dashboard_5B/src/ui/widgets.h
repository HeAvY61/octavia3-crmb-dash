#pragma once
// Common labels, buttons, styles and touch areas. Included once, from the sketch, in the order given there.

// A text that is kept in English and translated where it is shown; tests/check_texts.py finds it.
#define TEXT(text) text

// Changes the label only if the text or the colour differs:
// any set call invalidates its area, even with the same value.
void set_label(lv_obj_t *label, const char *text, lv_color_t color, bool constantText = false) {
    if (lv_obj_get_style_text_color(label, LV_PART_MAIN).full != color.full)
        lv_obj_set_style_text_color(label, color, 0);
    if (strcmp(lv_label_get_text(label), text) == 0) return;
    if (constantText) lv_label_set_text_static(label, text);
    else lv_label_set_text(label, text);
}

void set_value_label(lv_obj_t *label, bool available, const char *format, float value,
                     lv_color_t color = lv_color_white()) {
    char text[16] = "--";
    if (available) snprintf(text, sizeof(text), format, static_cast<double>(value));
    set_label(label, text, available ? color : lv_palette_main(LV_PALETTE_GREY));
}

// The texts are constant, so they use no LVGL memory.
lv_obj_t *make_label(lv_obj_t *parent, const char *text, lv_style_t *style, lv_coord_t x, lv_coord_t y) {
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text_static(label, text);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_pos(label, x, y);
    return label;
}

// Label centred vertically on "centerY", however many lines it has.
lv_obj_t *make_exhaust_cell(lv_obj_t *page, const char *text, lv_style_t *style, lv_coord_t x, lv_coord_t centerY) {
    lv_obj_t *label = make_label(page, text, style, 0, 0);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, x, centerY - 300);
    return label;
}

// ---- The look: every colour has one meaning, and the pages do not invent others. -----------
constexpr uint32_t COLOR_HEADER = 0x101820;
constexpr uint32_t COLOR_BAND = 0x101A20;    // behind a group of values
constexpr uint32_t COLOR_TILE = 0x1A262D;    // can be touched
constexpr uint32_t COLOR_BUTTON = 0x203038;
constexpr uint32_t COLOR_LINE = 0x37474F;
constexpr uint32_t COLOR_CAPTION = 0xB0BEC5;
constexpr uint32_t COLOR_GEAR_PLATE = 0x2D2D2D;
constexpr uint32_t COLOR_CHOSEN = 0x1B5E20;  // the one that is chosen, or the main action
constexpr uint32_t COLOR_ON = 0x2E7D32;      // switched on
constexpr uint32_t COLOR_DANGER = 0xC62828;
constexpr uint32_t COLOR_GOOD = 0x81C784;    // a text or a bar that says "in order"

// Sizes for a driver at about 70 cm: numbers from 48 px, touch areas from 70 px.
constexpr lv_coord_t HEADER_H = 68;
constexpr lv_coord_t HEADER_HIT_Y2 = HEADER_H + 4; // the first row of a page starts at 74
constexpr HitArea LEFT_HIT = {0, 0, 209, HEADER_HIT_Y2};
constexpr HitArea RIGHT_HIT = {814, 0, 1023, HEADER_HIT_Y2};
// The regeneration light, between "Back" and the title.
constexpr HitArea FLAME_HIT = {224, 0, 327, HEADER_HIT_Y2};
// The picture button, on every page while it is turned on in Settings.
constexpr HitArea SHOT_HIT = {450, 544, 613, 599}; // after the longest text of the footer
// V13.9: while the main page shows a message (a regeneration, a warning), the message leaves
// this end of the footer to the button, so that a picture can be taken exactly then.
constexpr HitArea SHOT_MESSAGE_HIT = {860, 544, 1023, 599};
static_assert(SHOT_MESSAGE_HIT.x2 - SHOT_MESSAGE_HIT.x1 == SHOT_HIT.x2 - SHOT_HIT.x1, "The same button, moved");
bool shot_button_by_message = false; // only in the LVGL task
const HitArea &shot_hit() { return shot_button_by_message ? SHOT_MESSAGE_HIT : SHOT_HIT; }

bool hit(const HitArea &area, const lv_point_t &point) {
    return point.x >= area.x1 && point.x <= area.x2 && point.y >= area.y1 && point.y <= area.y2;
}

// Area number i of a grid, from left to right and from top to bottom.
HitArea grid_area(uint8_t i, uint8_t columns, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, lv_coord_t gap) {
    const lv_coord_t left = x + (i % columns) * (w + gap), top = y + (i / columns) * (h + gap);
    return {left, top, static_cast<lv_coord_t>(left + w - 1), static_cast<lv_coord_t>(top + h - 1)};
}

lv_color_t value_color(ValueColor color) {
    switch (color) {
        case ValueColor::Grey: return lv_palette_main(LV_PALETTE_GREY);
        case ValueColor::Blue: return lv_color_hex(0x42A5F5);
        case ValueColor::Yellow: return lv_color_hex(0xFFD740);
        case ValueColor::Orange: return lv_color_hex(0xFF9100);
        case ValueColor::Red: return lv_color_hex(0xFF5252);
        default: return lv_color_white();
    }
}

// Common styles: a shared style uses much less LVGL
// memory than the same properties set on every object.
lv_style_t style_ui_band;
lv_style_t style_ui_tile;
lv_style_t style_ui_button;
lv_style_t style_ui_caption; // 24 px, light grey
lv_style_t style_ui_small;   // 20 px, light grey
lv_style_t style_ui_text;    // 30 px, white
lv_style_t style_ui_item;    // 26 px, white
lv_style_t style_ui_word;    // 48 px, white
lv_style_t style_ui_value;   // 56 px digits
lv_style_t style_ui_card;    // 72 px digits
lv_style_t style_ui_number;  // 96 px digits, "-" and "."

void make_text_style(lv_style_t &style, const lv_font_t *font, uint32_t color = 0xFFFFFF) {
    lv_style_init(&style);
    lv_style_set_text_font(&style, font);
    lv_style_set_text_color(&style, lv_color_hex(color));
}

void make_box_style(lv_style_t &style, uint32_t color, lv_coord_t radius, uint32_t border = 0, lv_coord_t borderWidth = 0) {
    lv_style_init(&style);
    lv_style_set_bg_opa(&style, LV_OPA_COVER);
    lv_style_set_bg_color(&style, lv_color_hex(color));
    lv_style_set_radius(&style, radius);
    if (borderWidth == 0) return;
    lv_style_set_border_width(&style, borderWidth);
    lv_style_set_border_color(&style, lv_color_hex(border));
}

void make_ui_styles() {
    make_box_style(style_ui_band, COLOR_BAND, 12);
    make_box_style(style_ui_tile, COLOR_TILE, 12, COLOR_LINE, 3);
    make_box_style(style_ui_button, COLOR_BUTTON, 12, 0xFFFFFF, 3);
    make_text_style(style_ui_caption, &lv_font_montserrat_24, COLOR_CAPTION);
    make_text_style(style_ui_small, &lv_font_montserrat_20, COLOR_CAPTION);
    make_text_style(style_ui_text, &lv_font_montserrat_30);
    make_text_style(style_ui_item, &lv_font_montserrat_26);
    make_text_style(style_ui_word, &lv_font_montserrat_48);
    make_text_style(style_ui_value, &montserrat_big_56);
    make_text_style(style_ui_card, &montserrat_big_72);
    make_text_style(style_ui_number, &montserrat_bold_96_aa);
}

lv_obj_t *make_box(lv_obj_t *parent, lv_style_t *style, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h) {
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_add_style(box, style, 0);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return box;
}

lv_obj_t *make_box(lv_obj_t *parent, lv_style_t *style, const HitArea &area) {
    return make_box(parent, style, area.x1, area.y1, area.x2 - area.x1 + 1, area.y2 - area.y1 + 1);
}

// The buttons are only drawn: touches are interpreted in a single place,
// touch_navigation_timer_cb(), so that a touch does not also change the page.
lv_obj_t *make_button(lv_obj_t *parent, const char *text, lv_style_t *textStyle,
                      lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h) {
    lv_obj_t *button = make_box(parent, &style_ui_button, x, y, w, h);
    lv_obj_center(make_label(button, text, textStyle, 0, 0));
    return button;
}

lv_obj_t *make_button(lv_obj_t *parent, const char *text, lv_style_t *textStyle, const HitArea &area) {
    return make_button(parent, text, textStyle, area.x1, area.y1, area.x2 - area.x1 + 1, area.y2 - area.y1 + 1);
}

lv_obj_t *button_text(lv_obj_t *button) { return lv_obj_get_child(button, 0); }

lv_obj_t *make_centered_label(lv_obj_t *page, const char *text, lv_style_t *style, lv_coord_t y) {
    lv_obj_t *label = make_label(page, text, style, 0, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
    return label;
}

// Text that ends at x, also after it changes.
lv_obj_t *make_right_label(lv_obj_t *page, const char *text, lv_style_t *style, lv_coord_t right, lv_coord_t y) {
    lv_obj_t *label = make_label(page, text, style, 0, 0);
    lv_obj_align(label, LV_ALIGN_TOP_RIGHT, right - lv_obj_get_style_width(page, LV_PART_MAIN), y);
    return label;
}

// A symbol from fonts/ui_icons.h: only its shape is stored, the colour is given here.
lv_obj_t *make_icon(lv_obj_t *parent, const lv_img_dsc_t &icon, lv_coord_t x, lv_coord_t y, uint32_t color = 0xFFFFFF) {
    lv_obj_t *image = lv_img_create(parent);
    lv_img_set_src(image, &icon);
    lv_obj_set_pos(image, x, y);
    lv_obj_set_style_img_recolor(image, lv_color_hex(color), 0);
    lv_obj_set_style_img_recolor_opa(image, LV_OPA_COVER, 0);
    return image;
}

// The following change the object only if something is different.
void set_box_color(lv_obj_t *box, lv_color_t color) {
    if (lv_obj_get_style_bg_color(box, LV_PART_MAIN).full != color.full) lv_obj_set_style_bg_color(box, color, 0);
}

void set_visible(lv_obj_t *object, bool visible) {
    if (visible != lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return;
    if (visible) lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

void set_chosen(lv_obj_t *tile, bool chosen) {
    const lv_color_t border = lv_color_hex(chosen ? 0xFFFFFF : COLOR_LINE);
    set_box_color(tile, lv_color_hex(chosen ? COLOR_CHOSEN : COLOR_TILE));
    if (lv_obj_get_style_border_color(tile, LV_PART_MAIN).full != border.full) lv_obj_set_style_border_color(tile, border, 0);
}

// One value of the catalog (src/dash_values.h): its title and its number.
class ValueTile {
public:
    void make(lv_obj_t *page, lv_coord_t x, lv_coord_t y, lv_style_t *numberStyle, lv_coord_t numberDown) {
        title_ = make_label(page, "", &style_ui_caption, x, y);
        number_ = make_label(page, "", numberStyle, x, y + numberDown);
    }
    void show(ValueId id, const ValueSource &source) {
        ShownValue shown;
        showValue(id, source, shown);
        // The 96 px font has only digits, "-" and "."; its long numbers would reach the next value.
        const bool smaller = strspn(shown.text, "0123456789.-") != strlen(shown.text) || strlen(shown.text) > 4;
        if (smaller != smaller_ && (smaller_ || lv_obj_get_style_text_font(number_, LV_PART_MAIN) == &montserrat_bold_96_aa)) {
            smaller_ = smaller;
            if (smaller) lv_obj_set_style_text_font(number_, &lv_font_montserrat_48, 0);
            else lv_obj_remove_local_style_prop(number_, LV_STYLE_TEXT_FONT, 0);
        }
        set_label(title_, shown.title, lv_color_hex(COLOR_CAPTION), true);
        set_label(number_, shown.text, value_color(shown.color));
    }
    lv_obj_t *title() const { return title_; }
    lv_obj_t *number() const { return number_; }

private:
    lv_obj_t *title_ = nullptr, *number_ = nullptr;
    bool smaller_ = false;
};

// A number in its own box: title above, unit at the right.
class NumberCell {
public:
    void make(lv_obj_t *page, const HitArea &area, const char *title, const char *unit, lv_style_t *numberStyle) {
        box_ = make_box(page, &style_ui_band, area);
        make_label(box_, title, &style_ui_caption, 20, 10);
        number_ = make_label(box_, "--", numberStyle, 0, 0);
        lv_obj_align(number_, LV_ALIGN_BOTTOM_LEFT, 20, -14);
        unit_ = make_label(box_, unit, &style_ui_caption, 0, 0);
        lv_obj_align(unit_, LV_ALIGN_BOTTOM_RIGHT, -20, -14);
    }
    void show(const char *text, lv_color_t color = lv_color_white()) {
        set_label(number_, text, strcmp(text, "--") == 0 ? lv_palette_main(LV_PALETTE_GREY) : color);
    }
    void setUnit(const char *unit) { set_label(unit_, unit, lv_color_hex(COLOR_CAPTION), true); }
    lv_obj_t *number() const { return number_; }
    lv_obj_t *unit() const { return unit_; }

private:
    lv_obj_t *box_ = nullptr, *number_ = nullptr, *unit_ = nullptr;
};

// A bar that shows a part of a whole.
class PartBar {
public:
    void make(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h) {
        width_ = w;
        lv_obj_t *track = make_box(parent, &style_ui_band, x, y, w, h);
        lv_obj_set_style_bg_color(track, lv_color_hex(COLOR_LINE), 0);
        lv_obj_set_style_radius(track, h / 2, 0);
        fill_ = make_box(track, &style_ui_band, 0, 0, h, h);
        lv_obj_set_style_radius(fill_, h / 2, 0);
    }
    void show(float part, lv_color_t color) { // 0...1; under 0 = nothing to show
        set_visible(fill_, part >= 0.0f);
        if (part < 0.0f) return;
        const lv_coord_t height = lv_obj_get_style_height(fill_, LV_PART_MAIN);
        const lv_coord_t w = max<lv_coord_t>(height, static_cast<lv_coord_t>(min(part, 1.0f) * width_));
        if (lv_obj_get_style_width(fill_, LV_PART_MAIN) != w) lv_obj_set_width(fill_, w);
        set_box_color(fill_, color);
    }

private:
    lv_obj_t *fill_ = nullptr;
    lv_coord_t width_ = 0;
};
