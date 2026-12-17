#pragma once
// The light of the screen. Included once, from the sketch, in the order given there.
//
// With a wire to the PWM pad (BACKLIGHT_PIN in src/config.h) the light itself changes.
// Without it a black layer over everything makes the picture darker; at 100% it is hidden
// and costs nothing.

lv_obj_t *dim_layer = nullptr;
uint8_t brightness_applied = BRIGHTNESS_MAX;
DragSettle brightness_drag; // the finger on the slider in Settings

void write_backlight(uint8_t percent) {
    const uint32_t duty = backlightDuty(percent, (1UL << BACKLIGHT_PWM_RESOLUTION) - 1UL, BACKLIGHT_INVERTED);
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BACKLIGHT_PIN, duty);
#else
    ledcWrite(BACKLIGHT_PWM_CHANNEL, duty);
#endif
}

void apply_brightness(uint8_t percent) {
    brightness_applied = brightnessLimit(percent);
    if (BACKLIGHT_PIN >= 0) return write_backlight(brightness_applied);
    if (dim_layer == nullptr) return;
    const uint8_t opacity = dimOpacity(brightness_applied);
    if (lv_obj_get_style_bg_opa(dim_layer, LV_PART_MAIN) != opacity) lv_obj_set_style_bg_opa(dim_layer, opacity, 0);
    set_visible(dim_layer, opacity != 0);
}

// While a new version is written in the flash the picture would jump: the light goes off.
// Without it nothing is seen, and nothing has to be drawn.
std::atomic<bool> screen_is_dark{false}; // also read by the network

void darken_screen(bool dark) {
    if (screen_is_dark == dark) return;
    if (BACKLIGHT_PIN >= 0) write_backlight(dark ? 0 : brightness_applied);
    auto light = active_board == nullptr ? nullptr : active_board->getBacklight();
    if (light != nullptr) dark ? light->off() : light->on();
    screen_is_dark = dark;
}

void begin_backlight() {
    if (BACKLIGHT_PIN < 0) return;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    const bool attached = ledcAttachChannel(BACKLIGHT_PIN, BACKLIGHT_PWM_FREQUENCY, BACKLIGHT_PWM_RESOLUTION, BACKLIGHT_PWM_CHANNEL);
#else
    const bool attached = ledcSetup(BACKLIGHT_PWM_CHANNEL, BACKLIGHT_PWM_FREQUENCY, BACKLIGHT_PWM_RESOLUTION) > 0;
    ledcAttachPin(BACKLIGHT_PIN, BACKLIGHT_PWM_CHANNEL);
#endif
    usbLog.printf("Backlight: PWM on GPIO%d %s\n", BACKLIGHT_PIN, attached ? "ready" : "failed");
}

void make_dim_layer() {
    if (BACKLIGHT_PIN >= 0) return;
    dim_layer = make_box(lv_layer_sys(), &style_ui_band, 0, 0, 1024, 600);
    lv_obj_set_style_radius(dim_layer, 0, 0);
    lv_obj_set_style_bg_color(dim_layer, palette_black, 0);
    lv_obj_add_flag(dim_layer, LV_OBJ_FLAG_HIDDEN);
}

// ---- Auto: by the clock, or by the light sensor if one is built in.
struct LightMoment { bool trusted; uint8_t month; uint16_t minute; };

LightMoment light_moment() {
    const LogTime clock = current_log_time();
    const uint16_t minute = static_cast<uint16_t>(clock.hour * 60 + clock.minute);
    return {clock_is_trusted(clock), static_cast<uint8_t>(clock.month), minute};
}

float light_night_share = -1.0f; // from the sensor, 0 = day, 1 = night; under 0 = no sensor

#if DASH_LIGHT_SENSOR_BACKEND != 0
#if DASH_LIGHT_SENSOR_BACKEND == 1
constexpr float LIGHT_OF_NIGHT = 10.0f, LIGHT_OF_DAY = 1000.0f; // lux
#else
constexpr float LIGHT_OF_NIGHT = 100.0f, LIGHT_OF_DAY = 850.0f; // the LDR divider
#endif

void read_light_sensor() {
    static uint8_t errors = 0;
    float light = 0;
    if (!lightSensor.isAvailable()) return;
    if (!lightSensor.readLux(light)) {
        if (++errors >= 3) light_night_share = -1.0f; // the clock decides
        return;
    }
    errors = 0;
    const float share = constrain(logf(LIGHT_OF_DAY / max(light, 0.1f)) / logf(LIGHT_OF_DAY / LIGHT_OF_NIGHT), 0.0f, 1.0f);
    light_night_share = light_night_share < 0.0f ? share : light_night_share * 0.8f + share * 0.2f;
}
#endif

bool night_now() {
    if (light_night_share >= 0.0f) return light_night_share >= 0.5f;
    const LightMoment moment = light_moment();
    return moment.trusted && nightShare(moment.month, moment.minute) >= 50;
}

uint8_t wanted_brightness() {
    if (brightness.automatic && light_night_share >= 0.0f)
        return static_cast<uint8_t>(brightness.day + (brightness.night - brightness.day) * light_night_share + 0.5f);
    const LightMoment moment = light_moment();
    return brightnessNow(brightness, moment.trusted, moment.month, moment.minute);
}

// The level that the slider changes: the manual one, the one for the day or the one for the night.
uint8_t &edited_brightness() {
    if (!brightness.automatic) return brightness.manual;
    return night_now() ? brightness.night : brightness.day;
}

void light_lvgl_timer_cb(lv_timer_t *timer) {
    (void)timer;
#if DASH_LIGHT_SENSOR_BACKEND != 0
    read_light_sensor();
#endif
    if (brightness_drag.moving(millis()) || screen_is_dark) return;
    const uint8_t wanted = wanted_brightness();
    if (wanted != brightness_applied) apply_brightness(wanted);
}

// "manual" is the one of V12.9. "auto" and "floor" meant the light sensor there: not used.
void restore_brightness() {
    brightness.automatic = settings_preferences.getBool("lightauto", false);
    brightness.manual = brightnessLimit(settings_preferences.getUChar("manual", brightness.manual));
    brightness.day = brightnessLimit(settings_preferences.getUChar("day", brightness.day));
    brightness.night = brightnessLimit(settings_preferences.getUChar("night", brightness.night));
}

void save_brightness() {
    if (!settings_preferences_ready) return;
    settings_preferences.putBool("lightauto", brightness.automatic);
    settings_preferences.putUChar("manual", brightness.manual);
    settings_preferences.putUChar("day", brightness.day);
    settings_preferences.putUChar("night", brightness.night);
}
