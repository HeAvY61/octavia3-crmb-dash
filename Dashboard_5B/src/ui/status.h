#pragma once
// The Status page: is everything working? Included once, from the sketch, in the order given there.

// Why nothing can be written on the card; nullptr = it can.
const char *card_problem(SdLogStatus card) {
    switch (card) {
        case SdLogStatus::Disabled: return tr("card not used");
        case SdLogStatus::NoCard: return tr("no card");
        case SdLogStatus::Full: return tr("card full");
        case SdLogStatus::Error: return tr("card error");
        default: return nullptr;
    }
}

constexpr uint8_t STATUS_ROWS = 9;
constexpr lv_coord_t STATUS_ROW_STEP = 46; // nine rows fit above the firmware line
constexpr uint32_t CAN_ERROR_SHOWN_MS = 60000; // yellow after an error on the bus; the count stays
lv_obj_t *status_values[STATUS_ROWS] = {};

void format_session_state(char *out, size_t size, uint32_t now) {
    const ObdSession state = obdClient.session(now);
    const uint8_t nrc = obdClient.sessionNrc();
    if (state == ObdSession::Refused && nrc != 0) {
        snprintf(out, size, tr("refused (NRC %02X)"), nrc);
        return;
    }
    snprintf(out, size, "%s",
             state == ObdSession::Off ? tr("off") :
             state == ObdSession::Open ? tr("open") :
             state == ObdSession::Refused ? tr("closed, it stopped the OBD reading") :
             state == ObdSession::OtherTester ? tr("another tester is active") : tr("waiting"));
}

enum class RowState : uint8_t { Plain, Good, Attention };
RowState good_if(bool good) { return good ? RowState::Good : RowState::Attention; }

RowState format_status_row(uint8_t row, char *text, size_t size, uint32_t now) {
    const CanStatistics &stats = canManager.statistics();
    switch (row) {
        case 0: {
            const bool online = obdClient.isOnline(now);
            snprintf(text, size, "%s", online ? tr("answers") : tr("no answer"));
            return good_if(online);
        }
        case 1:
            format_session_state(text, size, now);
            return extended_session_enabled ? good_if(obdClient.session(now) == ObdSession::Open) : RowState::Plain;
        case 2: {
            char last[DURATION_SIZE + 8];
            formatAgo(last, sizeof(last), stats.receivedFrames != 0, stats.lastFrameAtMs, now);
            const bool errorNow = stats.busErrors != 0 && static_cast<uint32_t>(now - stats.lastBusErrorAtMs) < CAN_ERROR_SHOWN_MS;
            snprintf(text, size, stats.busErrors == 1 ? tr("%s, %lu error, frame %s") : tr("%s, %lu errors, frame %s"),
                     listenMode.active() ? tr("only listens") : canManager.isRunning() ? tr("active") : tr("stopped"),
                     static_cast<unsigned long>(stats.busErrors), last);
            return good_if(canManager.isRunning() && !errorNow);
        }
        case 3:
            snprintf(text, size, "%lu / %lu / %lu", static_cast<unsigned long>(obdClient.requestCount()),
                     static_cast<unsigned long>(obdClient.responseCount()), static_cast<unsigned long>(stats.receivedFrames));
            return RowState::Plain;
        case 4: {
            float volts = 0;
            if (obdClient.value(ObdSignal::EcuVoltage, now, volts)) snprintf(text, size, "%.1f V", static_cast<double>(volts));
            else snprintf(text, size, "--");
            return RowState::Plain;
        }
        case 5: {
            const SdLogStatus card = sdLogger.status();
            const char *file = sdLogger.fileName();
            if (card == SdLogStatus::Writing)
                snprintf(text, size, tr("writes %s, %lu lines"), file[0] == '/' ? file + 1 : file, static_cast<unsigned long>(sdLogger.linesWritten()));
            else snprintf(text, size, "%s", card == SdLogStatus::Ready ? tr("ready") : card_problem(card));
            if (card == SdLogStatus::Disabled) return RowState::Plain;
            return good_if(card == SdLogStatus::Writing || card == SdLogStatus::Ready);
        }
        case 7: { // V13.9: which car the board has recognised; its limits are used only when it is green
            const Vehicle vehicle = current_vehicle();
            if (vehicle == Vehicle()) snprintf(text, size, "%s", tr("not recognised yet"));
            else describeVehicle(vehicle, currentLanguage() == Language::Ro, text, size);
            return engineSheet(vehicle.engine).limitsKnown ? RowState::Good : RowState::Plain;
        }
        case 6:
            snprintf(text, size, "%s", !rtcManager.isAvailable() ? tr("missing") : rtc_stopped ? tr("stopped: set the time") : tr("runs"));
            return good_if(rtcManager.isAvailable() && !rtc_stopped);
        default:
            snprintf(text, size, tr("%.0f frames a second, the longest %lu ms"), static_cast<double>(frame_stats.perSecond()),
                     static_cast<unsigned long>(frame_stats.worstMs()));
            return RowState::Plain;
    }
}

void refresh_status_page(bool force) {
    (void)force;
    const uint32_t now = millis();
    for (uint8_t i = 0; i < STATUS_ROWS; ++i) {
        char text[96];
        const RowState state = format_status_row(i, text, sizeof(text), now);
        set_label(status_values[i], text, state == RowState::Plain ? palette_white :
                          (state == RowState::Good ? lv_color_hex(COLOR_GOOD) : value_color(ValueColor::Yellow)));
    }
}

void make_status_page(lv_obj_t *page) {
    const char *const names[STATUS_ROWS] = {
        "ECU", tr("Extended session"), "CAN", tr("Requests / replies / frames"), tr("ECU voltage"), "Card", tr("Board clock"), tr("Car"), tr("Screen")
    };
    for (uint8_t i = 0; i < STATUS_ROWS; ++i) {
        lv_obj_t *row = make_box(page, &style_ui_band, 12, 76 + i * STATUS_ROW_STEP, 1000, STATUS_ROW_STEP - 4);
        make_label(row, names[i], &style_ui_caption, 20, 8);
        status_values[i] = make_right_label(row, "", &style_ui_caption, 980, 8);
    }
    // __DATE__ and __TIME__ are those of the compilation of the .ino sketch.
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text_fmt(label, "Firmware %s, %s %s, reset %s", FIRMWARE_VERSION, __DATE__, __TIME__, reset_reason_name(current_reset_reason));
    lv_obj_add_style(label, &style_ui_small, 0);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 496);
}
