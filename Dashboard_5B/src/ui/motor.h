#pragma once
// The Motor (Engine) page. Included once, from the sketch, in the order given there.

constexpr uint8_t MOTOR_VALUES = sizeof(MOTOR_PAGE_VALUES) / sizeof(MOTOR_PAGE_VALUES[0]);
ValueTile motor_tiles[MOTOR_VALUES];

void refresh_motor_page(bool force) {
    (void)force;
    for (uint8_t i = 0; i < MOTOR_VALUES; ++i) motor_tiles[i].show(MOTOR_PAGE_VALUES[i], value_source);
    ask_for(MOTOR_PAGE_VALUES, MOTOR_VALUES);
}

void make_motor_page(lv_obj_t *page) {
    for (uint8_t i = 0; i < MOTOR_VALUES; ++i)
        motor_tiles[i].make(page, 40 + (i % 3) * 336, 84 + (i / 3) * 156, &style_ui_number, 44);
}
