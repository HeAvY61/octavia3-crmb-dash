#pragma once
// The Card page. Included once, from the sketch, in the order given there.

// ---- Card: what is on the card, and one button for each kind of files. V13.2: under them, the
// two histories from the memory of the board; they work without a card too.
constexpr uint8_t CARD_KINDS = static_cast<uint8_t>(SdFiles::Count);
constexpr uint8_t CARD_TRIPS = CARD_KINDS, CARD_ROWS = CARD_KINDS + 2;
constexpr HitArea CARD_DELETE_HIT[CARD_ROWS] = {{792, 112, 1007, 183}, {792, 186, 1007, 257}, {792, 260, 1007, 331},
                                                {792, 334, 1007, 405}, {792, 408, 1007, 479}};
// The question covers the rows. Neither answer is under a "Delete" button,
// so a double tap does nothing: it cannot delete and it does not close the question.
constexpr HitArea CARD_YES_HIT = {16, 420, 391, 533};
constexpr HitArea CARD_NO_HIT = {408, 420, 783, 533};
static_assert(CARD_NO_HIT.x2 < CARD_DELETE_HIT[0].x1, "The answers are under a Delete button");
lv_obj_t *card_space = nullptr;
lv_obj_t *card_counts[CARD_ROWS] = {};
lv_obj_t *card_buttons[CARD_ROWS] = {};
lv_obj_t *card_message = nullptr;
lv_obj_t *card_question = nullptr; // hidden until a "Delete" button is pressed
lv_obj_t *card_question_text = nullptr;
int8_t card_asked = -1;            // the row in the question
SdFileTotals card_confirmed;       // what the question shows
bool card_deleting = false;        // asked from this page; its result is still shown
bool card_counted = false;
uint32_t card_asked_entries = 0;   // how many entries of a history the question is about
uint32_t card_cleared = 0;         // entries removed from a history; their number is still shown

void format_card_size(char *out, size_t size, uint32_t kilobytes) {
    if (kilobytes < 1024) snprintf(out, size, "%lu KB", static_cast<unsigned long>(kilobytes));
    else if (kilobytes < 1024UL * 1024UL) snprintf(out, size, "%.1f MB", static_cast<double>(kilobytes) / 1024.0);
    else snprintf(out, size, "%.1f GB", static_cast<double>(kilobytes) / (1024.0 * 1024.0));
}

void format_card_files(char *out, size_t size, uint8_t row, uint32_t files) {
    const char *const one[CARD_ROWS] = {tr("log file"), tr("CAN capture"), tr("picture"), tr("trip"), tr("regeneration")};
    const char *const many[CARD_ROWS] = {tr("log files"), tr("CAN captures"), tr("pictures"), tr("trips"), tr("regenerations")};
    const uint32_t tens = files % 100;
    const bool de = currentLanguage() == Language::Ro && (tens >= 20 || (files >= 100 && tens == 0)); // Romanian plural: "19 poze", "20 de poze" (pictures)
    snprintf(out, size, "%lu %s%s", static_cast<unsigned long>(files), de ? "de " : "",
             files == 1 ? one[row] : many[row]);
}

// What can be removed from a history: not the regeneration that is running.
uint32_t history_entries(uint8_t row, bool removable) {
    if (row == CARD_TRIPS) return journey_shown.history.count;
    const RegenData &regens = journey_shown.regens;
    const bool running = regens.count > 0 && regens.records[0].result == RegenResult::Running;
    return regens.count - (removable && running ? 1 : 0);
}

void close_card_question() {
    card_asked = -1;
    if (card_question != nullptr) lv_obj_add_flag(card_question, LV_OBJ_FLAG_HIDDEN);
}

void open_card_page(uint8_t from) {
    (void)from;
    close_card_question();
    card_cleared = 0;
    card_deleting = sdLogger.filesStatus() == SdFilesStatus::Deleting; // left and came back
    card_counted = card_deleting || sdLogger.countFiles();
}

void show_card_question(uint8_t row, const char *text) {
    card_asked = static_cast<int8_t>(row);
    lv_label_set_text(card_question_text, text);
    lv_obj_clear_flag(card_question, LV_OBJ_FLAG_HIDDEN);
}

void ask_history_delete(uint8_t row) {
    const uint32_t entries = history_entries(row, true);
    if (entries == 0) return;
    card_asked_entries = entries;
    char what[40], text[224];
    format_card_files(what, sizeof(what), row, entries);
    snprintf(text, sizeof(text), tr("Delete %s from the history?\n\nThis cannot be undone.\n%s"), what,
             row == CARD_TRIPS ? tr("The trip of now, Trip A and Trip B stay.") : tr("The regeneration that is running stays."));
    show_card_question(row, text);
}

void ask_card_delete(SdFiles kind) {
    card_confirmed = sdLogger.fileTotals(kind);
    if (card_confirmed.freeFiles == 0) return;
    char files[40], size[16], text[224];
    format_card_files(files, sizeof(files), static_cast<uint8_t>(kind), card_confirmed.freeFiles);
    format_card_size(size, sizeof(size), card_confirmed.freeKilobytes);
    snprintf(text, sizeof(text), tr("Delete %s?\n%s\n\nThis cannot be undone. The files cannot be recovered.%s"), files, size,
             card_confirmed.files > card_confirmed.freeFiles ? tr("\nWhat is being written now stays on the card.") : "");
    show_card_question(static_cast<uint8_t>(kind), text);
}

// Not from the page buttons of LVGL: all taps come from handle_tap().
void tap_card_page(const lv_point_t &point) {
    if (card_asked >= 0) {
        const bool yes = hit(CARD_YES_HIT, point);
        if (!yes && !hit(CARD_NO_HIT, point)) return;
        buzzer_feedback_on_page_navigation();
        const uint8_t row = static_cast<uint8_t>(card_asked);
        close_card_question();
        if (yes && row < CARD_KINDS) {
            card_cleared = 0;
            card_deleting = sdLogger.deleteFiles(static_cast<SdFiles>(row), card_confirmed);
        } else if (yes && history_entries(row, true) != card_asked_entries) {
            ask_history_delete(row); // a regeneration or a trip ended meanwhile
        } else if (yes) {
            card_cleared = card_asked_entries;
            history_clears_requested.fetch_or(row == CARD_TRIPS ? CLEAR_TRIPS : CLEAR_REGENERATIONS);
        }
        refresh_card_page(true);
        return;
    }
    for (uint8_t i = 0; i < CARD_ROWS; ++i) {
        if (!hit(CARD_DELETE_HIT[i], point)) continue;
        if (i < CARD_KINDS && sdLogger.filesStatus() != SdFilesStatus::Ready) return;
        buzzer_feedback_on_page_navigation();
        if (i < CARD_KINDS) ask_card_delete(static_cast<SdFiles>(i));
        else ask_history_delete(i);
    }
}

void make_card_page(lv_obj_t *page) {
    const char *const names[CARD_ROWS] = {tr("Logs"), tr("Captures"), tr("Pictures"), tr("Trips"), tr("Regenerations")};
    card_space = make_label(page, "", &style_ui_caption, 24, 78);
    for (uint8_t i = 0; i < CARD_ROWS; ++i) {
        const HitArea &area = CARD_DELETE_HIT[i];
        lv_obj_t *row = make_box(page, &style_ui_band, 8, area.y1, 1008, area.y2 - area.y1 + 1);
        make_label(row, names[i], &style_ui_word, 16, 10);
        card_counts[i] = make_label(row, "--", &style_ui_item, 390, 5);
        card_buttons[i] = make_button(page, tr("Delete"), &style_ui_text, area.x1, area.y1 + 3,
                                      area.x2 - area.x1 + 1, area.y2 - area.y1 - 5);
    }
    card_message = make_label(page, "", &style_ui_caption, 24, 484);
    lv_obj_set_width(card_message, 976);
    lv_label_set_long_mode(card_message, LV_LABEL_LONG_WRAP);

    card_question = make_box(page, &style_ui_band, 8, 76, 1008, 466);
    card_question_text = make_label(card_question, "", &style_ui_text, 0, 0);
    lv_obj_set_style_text_line_space(card_question_text, 10, 0);
    lv_obj_align(card_question_text, LV_ALIGN_TOP_LEFT, 24, 40);
    lv_obj_t *yes = make_button(card_question, tr("YES, DELETE"), &style_ui_word, CARD_YES_HIT.x1 - 8, CARD_YES_HIT.y1 - 76,
                                CARD_YES_HIT.x2 - CARD_YES_HIT.x1 + 1, CARD_YES_HIT.y2 - CARD_YES_HIT.y1 + 1);
    lv_obj_set_style_bg_color(yes, lv_color_hex(COLOR_DANGER), 0);
    make_button(card_question, tr("NO"), &style_ui_word, CARD_NO_HIT.x1 - 8, CARD_NO_HIT.y1 - 76,
                CARD_NO_HIT.x2 - CARD_NO_HIT.x1 + 1, CARD_NO_HIT.y2 - CARD_NO_HIT.y1 + 1);
    lv_obj_add_flag(card_question, LV_OBJ_FLAG_HIDDEN);
}

void refresh_card_page(bool force) {
    (void)force;
    if (current_page_index != PAGE_CARD) return;
    // Another request (a picture from USB never blocks it) may have been running.
    if (!card_counted) card_counted = sdLogger.countFiles();
    SdFilesStatus status = sdLogger.filesStatus();
    // The card was put back while the page is open.
    const bool usable = sdLogger.status() == SdLogStatus::Ready || sdLogger.status() == SdLogStatus::Writing;
    if (usable && !card_deleting && (status == SdFilesStatus::NoCard || status == SdFilesStatus::Error) && sdLogger.countFiles())
        status = SdFilesStatus::Counting;
    const bool ready = status == SdFilesStatus::Ready;
    const SdLogStatus card = sdLogger.status();
    char text[200], size[16], total[16];
    if (card == SdLogStatus::Disabled || card == SdLogStatus::NoCard || card == SdLogStatus::Error || sdLogger.totalMegabytes() == 0) {
        snprintf(text, sizeof(text), tr("Free space: --"));
    } else {
        format_card_size(size, sizeof(size), sdLogger.freeMegabytes() * 1024UL);
        format_card_size(total, sizeof(total), sdLogger.totalMegabytes() * 1024UL);
        snprintf(text, sizeof(text), tr("Free %s of %s"), size, total);
    }
    set_label(card_space, text, card == SdLogStatus::Full ? lv_color_hex(0xFF5252) : palette_white);

    bool writing = false;
    for (uint8_t i = 0; i < CARD_KINDS; ++i) {
        const SdFiles kind = static_cast<SdFiles>(i);
        SdFileTotals files;
        if (ready) files = sdLogger.fileTotals(kind);
        if (ready) {
            char count[40];
            format_card_files(count, sizeof(count), i, files.files);
            format_card_size(size, sizeof(size), files.kilobytes);
            snprintf(text, sizeof(text), "%s\n%s", count, size);
        } else {
            snprintf(text, sizeof(text), "--");
        }
        set_label(card_counts[i], text, palette_white);
        writing = writing || files.files > files.freeFiles;
        set_visible(card_buttons[i], files.freeFiles > 0);
    }
    for (uint8_t i = CARD_KINDS; i < CARD_ROWS; ++i) {
        char count[40];
        format_card_files(count, sizeof(count), i, history_entries(i, false));
        snprintf(text, sizeof(text), "%s\n%s", count, tr("in the memory of the board"));
        set_label(card_counts[i], text, palette_white);
        set_visible(card_buttons[i], history_entries(i, true) > 0);
    }

    const SdDeleteResult result = card_deleting && ready ? sdLogger.deleteResult() : SdDeleteResult::None;
    const unsigned long deleted = sdLogger.deletedFiles();
    if (status == SdFilesStatus::Deleting)
        snprintf(text, sizeof(text), tr("Deleting: %lu of %lu..."), deleted, static_cast<unsigned long>(card_confirmed.freeFiles));
    else if (card_cleared > 0) snprintf(text, sizeof(text), tr("Deleted: %lu"), static_cast<unsigned long>(card_cleared));
    else if (status == SdFilesStatus::Counting) snprintf(text, sizeof(text), tr("Counting the files..."));
    else if (card == SdLogStatus::Disabled) snprintf(text, sizeof(text), tr("The card is not used"));
    else if (!ready) {
        const char *reason = status == SdFilesStatus::Error ? tr("Error reading the card") : tr("No card");
        if (card_deleting) snprintf(text, sizeof(text), tr("%s. Deleted: %lu"), reason, deleted);
        else snprintf(text, sizeof(text), "%s", reason);
    } else if (result == SdDeleteResult::Done) snprintf(text, sizeof(text), tr("Deleted: %lu"), deleted);
    else if (result == SdDeleteResult::Partial) snprintf(text, sizeof(text), tr("Deleted: %lu. Some files could not be deleted"), deleted);
    else if (result == SdDeleteResult::Changed) snprintf(text, sizeof(text), tr("Nothing was deleted: the files have changed meanwhile. Try again"));
    else if (sdLogger.fileTotals(SdFiles::Shots).files >= MAX_SHOTS) snprintf(text, sizeof(text), tr("There are %u pictures, the most allowed. Delete them to take others"), static_cast<unsigned>(MAX_SHOTS));
    else snprintf(text, sizeof(text), "%s", writing ? tr("What is being written now is not deleted") : "");
    set_label(card_message, text, palette_white);
}
