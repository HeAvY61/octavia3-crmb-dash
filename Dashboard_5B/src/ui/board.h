#pragma once
// How busy the board is. Measured only while the page is open. Included once, from the sketch, in the order given there.

BoardLoad board_load;
constexpr uint8_t BOARD_ROWS = 7;
lv_obj_t *core_values[BoardLoad::CORES] = {};
PartBar core_bars[BoardLoad::CORES];
lv_obj_t *part_values[LOAD_PARTS] = {};
PartBar part_bars[LOAD_PARTS];
lv_obj_t *board_values[BOARD_ROWS] = {};

// The tasks by name, one at a time: a list of all would stop the scheduler while it is made.
void sample_board_load() {
    static const char *const names[] = {"lvgl", "loopTask", "can_rx", "sd_log", "usb_out"};
    TaskTime tasks[sizeof(names) / sizeof(names[0]) + BoardLoad::CORES];
    uint32_t count = 0;
    const auto add = [&](const char *name, TaskHandle_t task) {
        if (task == nullptr) return;
        TaskStatus_t status;
        vTaskGetInfo(task, &status, pdFALSE, eRunning); // without the free stack, which is slow to find
        tasks[count++] = {name, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(task)), static_cast<uint32_t>(status.ulRunTimeCounter)};
    };
    for (const char *name : names) add(name, xTaskGetHandle(name));
    add("IDLE0", xTaskGetIdleTaskHandleForCore(0));
    add("IDLE1", xTaskGetIdleTaskHandleForCore(1));
    board_load.sample(tasks, count, micros());
}

void format_bytes(char *text, size_t size, size_t bytes) {
    if (bytes >= 1024UL * 1024UL) snprintf(text, size, "%.1f MB", static_cast<double>(bytes) / 1048576.0);
    else snprintf(text, size, "%lu KB", static_cast<unsigned long>(bytes / 1024));
}

void format_board_row(uint8_t row, char *text, size_t size) {
    switch (row) {
        case 0: snprintf(text, size, "%.1f", static_cast<double>(frame_stats.perSecond())); break;
        case 1: snprintf(text, size, "%lu ms", static_cast<unsigned long>(frame_stats.worstMs())); break;
        case 2: format_bytes(text, size, heap_caps_get_free_size(MALLOC_CAP_INTERNAL)); break;
        case 3: format_bytes(text, size, heap_caps_get_free_size(MALLOC_CAP_SPIRAM)); break;
        case 4: {
            lv_mem_monitor_t screen;
            lv_mem_monitor(&screen);
            format_bytes(text, size, screen.free_size);
            break;
        }
        case 5: snprintf(text, size, "%.0f C", static_cast<double>(temperatureRead())); break;
        default: formatDuration(text, size, millis() / 1000UL);
    }
}

void show_load(lv_obj_t *label, PartBar &bar, float percent, const char *format, lv_color_t text_color, lv_color_t bar_color) {
    const bool known = board_load.known();
    char text[16] = "--";
    if (known) snprintf(text, sizeof(text), format, static_cast<double>(percent));
    set_label(label, text, known ? text_color : lv_palette_main(LV_PALETTE_GREY));
    bar.show(known ? percent / 100.0f : -1.0f, bar_color);
}

void refresh_board_page(bool force) {
    if (!force) sample_board_load();
    for (uint8_t i = 0; i < BoardLoad::CORES; ++i) {
        const float load = board_load.core(BoardLoad::CORES - 1 - i); // the one of the screen first
        const lv_color_t color = load >= 95.0f ? value_color(ValueColor::Red) : load >= 80.0f ? value_color(ValueColor::Yellow) : lv_color_hex(COLOR_GOOD);
        show_load(core_values[i], core_bars[i], load, "%.0f", color, color);
    }
    for (uint8_t i = 0; i < LOAD_PARTS; ++i) {
        const LoadPart part = static_cast<LoadPart>(i);
        show_load(part_values[i], part_bars[i], board_load.part(part), "%.0f %%", palette_white,
                  lv_color_hex(part == LoadPart::Free ? COLOR_CAPTION : COLOR_GOOD));
    }
    for (uint8_t i = 0; i < BOARD_ROWS; ++i) {
        char text[32];
        format_board_row(i, text, sizeof(text));
        set_label(board_values[i], text, palette_white);
    }
}

void open_board_page(uint8_t from) {
    (void)from;
    board_load.reset();
    sample_board_load();
    frame_stats.resetWorst();
}

void make_board_page(lv_obj_t *page) {
    const char *const cores[BoardLoad::CORES] = {tr("Core 1: the screen"), tr("Core 0: CAN and card")};
    for (uint8_t i = 0; i < BoardLoad::CORES; ++i) {
        lv_obj_t *box = make_box(page, &style_ui_band, 12 + i * 504, 78, 496, 136);
        make_label(box, cores[i], &style_ui_caption, 18, 10);
        core_values[i] = make_label(box, "--", &style_ui_value, 18, 46);
        make_label(box, "%", &style_ui_text, 130, 62);
        core_bars[i].make(box, 18, 112, 460, 12);
    }
    const char *const parts[LOAD_PARTS] = {tr("Screen"), tr("Main program"), tr("CAN reading"), tr("Card and USB"), tr("Others"), tr("Free")};
    lv_obj_t *left = make_box(page, &style_ui_band, 12, 222, 496, 320);
    make_label(left, tr("Work by part"), &style_ui_item, 18, 12);
    for (uint8_t i = 0; i < LOAD_PARTS; ++i) {
        const lv_coord_t y = 54 + i * 43;
        make_label(left, parts[i], &style_ui_caption, 18, y);
        part_bars[i].make(left, 230, y + 9, 160, 10);
        part_values[i] = make_right_label(left, "--", &style_ui_caption, 478, y);
    }
    const char *const names[BOARD_ROWS] = {
        tr("Screen frames a second"), tr("The longest frame"), tr("Fast memory, free"), tr("Large memory, free"),
        tr("Screen memory, free"), tr("Chip temperature"), tr("Running for")
    };
    lv_obj_t *right = make_box(page, &style_ui_band, 516, 222, 496, 320);
    for (uint8_t i = 0; i < BOARD_ROWS; ++i) {
        const lv_coord_t y = 14 + i * 43;
        make_label(right, names[i], &style_ui_caption, 18, y);
        board_values[i] = make_right_label(right, "--", &style_ui_caption, 478, y);
    }
}
