#include "ui_text.h"

#include <string.h>

namespace {

// In alphabetical order of the English text (as strcmp): it is searched by halves.
constexpr UiText TEXTS[] = {
#include "ui_text_ro.h"
};
constexpr size_t COUNT = sizeof(TEXTS) / sizeof(TEXTS[0]);

volatile Language shownLanguage = Language::Ro;

const UiText *find(const char *english) {
    size_t first = 0, end = COUNT;
    while (first < end) {
        const size_t middle = (first + end) / 2;
        const int order = strcmp(english, TEXTS[middle].en);
        if (order == 0) return &TEXTS[middle];
        if (order < 0) end = middle;
        else first = middle + 1;
    }
    return nullptr;
}

} // namespace

void setLanguage(Language language) { shownLanguage = language; }
Language currentLanguage() { return shownLanguage; }

const char *romanianText(const char *english) {
    const UiText *text = find(english);
    return text == nullptr ? english : text->ro;
}

const char *tr(const char *english) {
    return shownLanguage == Language::En ? english : romanianText(english);
}

const char *translateShown(const char *shown) {
    const UiText *text = find(shown);
    for (size_t i = 0; text == nullptr && i < COUNT; ++i)
        if (strcmp(TEXTS[i].ro, shown) == 0) text = &TEXTS[i];
    if (text == nullptr) return nullptr;
    return shownLanguage == Language::En ? text->en : text->ro;
}

size_t textCount() { return COUNT; }
const UiText &textAt(size_t index) { return TEXTS[index]; }
