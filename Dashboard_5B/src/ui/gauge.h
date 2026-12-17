#pragma once
// The drawing in the middle of the main page: engine speed, road speed and gear. It only
// draws; what it shows is chosen in dash.h. Included once, from the sketch, in the order given there.

// What the gauge shows now. Without a value the digits are "--" and the needle rests on 0.
struct GaugeReading {
    bool hasRpm = false, hasSpeed = false;
    float rpm = 0, speed = 0;
    uint32_t rpmAtMs = 0;    // when the engine speed was read: the needle moves by it
    uint8_t gear = 0;        // 0: none
};

class Gauge {
public:
    void make(lv_obj_t *page) {
        // From the back to the front: the needle is under the lines, which are never drawn again.
        makeNeedle(page);
        makeDial(page);
        rpm_ = makeNumber(page, &lv_font_montserrat_30, palette_white, RPM_X, -20);
        makeUnit(page, "rpm", RPM_X, 20);
        speed_ = makeNumber(page, &lv_font_montserrat_48, palette_white, 0, 0);
        makeUnit(page, "km/h", 10, 82);
        makeGearPlate(page);
        gear_ = makeNumber(page, &lv_font_montserrat_48, palette_amber, 0, 190);
        lv_label_set_text_static(gear_, "-");
    }

    // The digits do not wait for the needle.
    void show(const GaugeReading &in, uint32_t nowMs) {
        if (!in.hasRpm) motion_.jump(0);
        else if (fresh_) motion_.jump(in.rpm);
        if (in.hasRpm) motion_.reading(in.rpm, in.rpmAtMs);
        fresh_ = !in.hasRpm;
        showRpm(in.hasRpm ? static_cast<int>(in.rpm) : UNKNOWN);
        turnNeedle(motion_.at(nowMs));
        showSpeed(in.hasSpeed ? static_cast<int>(in.speed) : UNKNOWN);
        showGear(in.gear);
    }

    // The page was left: the next reading is shown at once, without movement.
    void rest() { fresh_ = true; }

    lv_obj_t *needle() const { return needle_; }
    lv_obj_t *rpm() const { return rpm_; }
    lv_obj_t *speed() const { return speed_; }
    lv_obj_t *gear() const { return gear_; }

private:
    static constexpr int UNKNOWN = -1;
    // Pixels from the centre to the outer edge of each ring, and degrees as LVGL counts them:
    // 0 is to the right, then clockwise.
    static constexpr int SIZE = 430, FROM_DEG = 120, TO_DEG = 344;
    static constexpr int ZONE_R = 215, ZONE_W = 8, TICK_R = 199, TICK_W = 40, NEEDLE_R = 191, NEEDLE_W = 24, RIM_R = 163, RIM_W = 4;
    static constexpr int TICK_RPM = 1000;
    static constexpr lv_coord_t RPM_X = 165;

    static constexpr int degreesOf(int rpm) { return (TO_DEG - FROM_DEG) * rpm / GAUGE_MAX_RPM; }

    static lv_color_t zoneColor(int rpm, bool needle) {
        if (rpm >= GAUGE_RED_RPM) return palette_red;
        if (rpm >= GAUGE_YELLOW_RPM) return lv_palette_darken(LV_PALETTE_YELLOW, needle ? 3 : 2);
        return lv_palette_darken(LV_PALETTE_GREEN, 2);
    }

    static lv_obj_t *makeNumber(lv_obj_t *page, const lv_font_t *font, lv_color_t color, lv_coord_t x, lv_coord_t y) {
        lv_obj_t *label = lv_label_create(page);
        lv_label_set_text_static(label, "--");
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_set_style_text_color(label, color, 0);
        lv_obj_align(label, LV_ALIGN_CENTER, x, y); // stays centred when the text changes
        return label;
    }
    static void makeUnit(lv_obj_t *page, const char *text, lv_coord_t x, lv_coord_t y) {
        lv_label_set_text_static(makeNumber(page, &lv_font_montserrat_26, palette_amber, x, y), text);
    }

    void makeNeedle(lv_obj_t *page) {
        needle_ = lv_arc_create(page);
        lv_obj_remove_style(needle_, nullptr, LV_PART_KNOB);
        lv_obj_clear_flag(needle_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(needle_, 2 * NEEDLE_R, 2 * NEEDLE_R);
        lv_obj_center(needle_);
        lv_arc_set_bg_angles(needle_, FROM_DEG + 2, TO_DEG - 1); // not over the first and the last line
        lv_arc_set_range(needle_, 0, GAUGE_MAX_RPM);
        lv_arc_set_value(needle_, 0);
        lv_obj_set_style_arc_color(needle_, palette_black, LV_PART_MAIN);
        lv_obj_set_style_arc_color(needle_, zoneColor(0, true), LV_PART_INDICATOR);
        lv_obj_set_style_arc_width(needle_, NEEDLE_W, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(needle_, false, LV_PART_INDICATOR);
    }

    // A transparent picture in PSRAM, kept for as long as the board runs. nullptr: no memory.
    static lv_obj_t *makePicture(lv_obj_t *page, lv_coord_t side, lv_coord_t y) {
        void *pixels = heap_caps_malloc(LV_CANVAS_BUF_SIZE_TRUE_COLOR_ALPHA(side, side), MALLOC_CAP_SPIRAM);
        if (pixels == nullptr) {
            usbLog.println("Gauge: no PSRAM for its fixed part");
            return nullptr;
        }
        lv_obj_t *picture = lv_canvas_create(page);
        lv_canvas_set_buffer(picture, pixels, side, side, LV_IMG_CF_TRUE_COLOR_ALPHA);
        lv_canvas_fill_bg(picture, palette_black, LV_OPA_TRANSP);
        lv_obj_align(picture, LV_ALIGN_CENTER, 0, y);
        return picture;
    }

    // The rim, a line at each 1000 rpm and the three zones: drawn once.
    static void makeDial(lv_obj_t *page) {
        lv_obj_t *dial = makePicture(page, SIZE, 0);
        if (dial == nullptr) return;
        const auto ring = [dial](int radius, int width, int fromDeg, int toDeg, lv_color_t color) {
            lv_draw_arc_dsc_t style;
            lv_draw_arc_dsc_init(&style);
            style.width = width;
            style.color = color;
            lv_canvas_draw_arc(dial, SIZE / 2, SIZE / 2, radius, fromDeg, toDeg, &style);
            vTaskDelay(pdMS_TO_TICKS(1)); // each ring takes long: the watchdog of the idle task
        };
        ring(RIM_R, RIM_W, FROM_DEG, TO_DEG, palette_white);
        for (int rpm = 0; rpm <= GAUGE_MAX_RPM; rpm += TICK_RPM) {
            const int at = FROM_DEG + degreesOf(rpm);
            ring(TICK_R, TICK_W, at, at + 1, palette_white);
        }
        const int edges[] = {0, GAUGE_YELLOW_RPM, GAUGE_RED_RPM, GAUGE_MAX_RPM};
        for (uint8_t i = 0; i < 3; ++i)
            ring(ZONE_R, ZONE_W, FROM_DEG + degreesOf(edges[i]), FROM_DEG + degreesOf(edges[i + 1]), zoneColor(edges[i], false));
    }

    static void makeGearPlate(lv_obj_t *page) {
        constexpr lv_coord_t SIDE = 120, TOP = 15; // narrower at the top
        lv_obj_t *plate = makePicture(page, SIDE, 180);
        if (plate == nullptr) return;
        const lv_point_t corners[] = {{TOP, TOP}, {SIDE - TOP, TOP}, {SIDE, SIDE}, {0, SIDE}};
        lv_draw_rect_dsc_t style;
        lv_draw_rect_dsc_init(&style);
        style.bg_color = lv_color_hex(COLOR_GEAR_PLATE);
        lv_canvas_draw_polygon(plate, corners, 4, &style);
    }

    void showRpm(int rpm) {
        if (rpm == shownRpm_) return;
        const lv_color_t color = zoneColor(rpm, true);
        if (color.full != zoneColor(shownRpm_, true).full) lv_obj_set_style_arc_color(needle_, color, LV_PART_INDICATOR);
        if (rpm == UNKNOWN) lv_label_set_text_static(rpm_, "--");
        else if (shownRpm_ == UNKNOWN || rpm / 10 != shownRpm_ / 10) lv_label_set_text_fmt(rpm_, "%d", rpm / 10 * 10);
        shownRpm_ = rpm;
    }

    // It stops at the end of the scale; the digits go on. Drawn again only for a whole degree.
    void turnNeedle(float rpm) {
        const int value = constrain(static_cast<int>(rpm), 0, GAUGE_MAX_RPM);
        if (degreesOf(value) != degreesOf(lv_arc_get_value(needle_))) lv_arc_set_value(needle_, value);
    }

    void showSpeed(int speed) {
        if (speed == shownSpeed_) return;
        // The 96 px font has only digits.
        if (speed == UNKNOWN || shownSpeed_ == UNKNOWN)
            lv_obj_set_style_text_font(speed_, speed == UNKNOWN ? &lv_font_montserrat_48 : &montserrat_bold_96_aa, 0);
        if (speed == UNKNOWN) lv_label_set_text_static(speed_, "--");
        else lv_label_set_text_fmt(speed_, "%d", speed);
        shownSpeed_ = speed;
    }

    void showGear(uint8_t gear) {
        if (gear == shownGear_) return;
        if (gear == 0) lv_label_set_text_static(gear_, "-");
        else if (gear == GearboxGear::REVERSE) lv_label_set_text_static(gear_, "R"); // V13.9, said by the gearbox
        else lv_label_set_text_fmt(gear_, "%u", gear);
        shownGear_ = gear;
    }

    lv_obj_t *needle_ = nullptr, *rpm_ = nullptr, *speed_ = nullptr, *gear_ = nullptr;
    SmoothNeedle motion_;
    bool fresh_ = true;
    int shownRpm_ = UNKNOWN, shownSpeed_ = UNKNOWN;
    uint8_t shownGear_ = 0;
};
