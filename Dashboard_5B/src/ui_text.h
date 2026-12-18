#pragma once

#include <stddef.h>

/*
 * V13: the texts of the screen in Romanian and in English.
 *
 * The program is written with the English text: tr("Menu"). With the screen in Romanian, tr()
 * gives the pair from the dictionary in src/ui_text.cpp. A text that is not there appears in
 * English; tests/check_texts.py finds it. Without Romanian accents: the fonts do not have them.
 *
 * The log on the card is always in English, whatever the screen shows (from V13.10 on; up to
 * V13.9 it was always in Romanian): the texts are written there as they are in the code.
 *
 * No Arduino dependency: tests/test_ui_text.cpp.
 */
enum class Language : unsigned char { Ro, En };

struct UiText {
    const char *en;
    const char *ro;
};

void setLanguage(Language language);
Language currentLanguage();

const char *tr(const char *english);           // constant text
const char *romanianText(const char *english);
// A text that is already on the screen, in either language, in the current one. nullptr: not
// in the dictionary (a number, a name).
const char *translateShown(const char *shown);

size_t textCount();
const UiText &textAt(size_t index);
