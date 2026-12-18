#pragma once
// Where the shown values come from, and the DEMO tour. Included once, from the sketch, in the order given there.

// Chosen and read only in the LVGL task, so it never changes in the middle of a drawing.
DataModeChooser data_mode;
DemoTour demo_tour;

bool mode_is(DataMode mode) { return data_mode.mode() == mode; }

DataModeInput data_mode_input(uint32_t now) {
    DataModeInput in;
    in.nowMs = now;
    in.listening = listenMode.active();
    in.ecuOnline = obdClient.isOnline(now);
    in.otherTester = obdClient.otherTesterActive(now);
    in.tourWanted = demo_tour.running();
    return in;
}

bool tour_possible() { return data_mode.canTour(data_mode_input(millis())); }

void start_tour() {
    if (tour_possible()) demo_tour.start(millis());
}

// true: another mode than at the previous call.
bool update_data_mode(uint32_t now) {
    demo_tour.update(now);
    const DataMode before = data_mode.mode();
    const bool changed = data_mode.update(data_mode_input(now));
    if (changed) {
        static const char *const names[] = {"waiting for the ECU", "the ECU answers", "the ECU does not answer: last values", "Demo started from Settings", "Listening"};
        const char *name = names[static_cast<uint8_t>(data_mode.mode())];
        usbLog.printf("Dashboard: %s\n", name);
        log_event("MODE", name);
    }
    if (mode_is(DataMode::Tour)) {
        if (current_page_index != demo_tour.step().page) show_page(demo_tour.step().page);
    } else {
        demo_tour.stop(); // also one asked for just when the ECU answered: it must not wait for the next silence
        // With the engine started the driver wants the main page; otherwise, back to where it was started.
        if (before == DataMode::Tour) show_page(mode_is(DataMode::Live) ? PAGE_DASH : PAGE_SETTINGS);
    }
    return changed;
}
