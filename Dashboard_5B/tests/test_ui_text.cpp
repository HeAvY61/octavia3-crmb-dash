// PC test: g++ -std=c++17 -Wall -Wextra tests/test_ui_text.cpp src/ui_text.cpp -o test_text
#include "../src/ui_text.h"
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

static int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL %s:%d %s\n", __func__, __LINE__, #x); } } while (0)

// "%lu" "%s" ... in their order: a wrong one would read memory that is not there.
static std::string formats(const char *s) {
    std::string out;
    for (; *s; ++s) { if (*s != '%' || s[1] == 0) continue; const char *e = s + 1; while (*e && !strchr("diuxXfsclp%", *e)) ++e; while (*e == 'l') ++e; out.append(s, e + 1); out += ' '; s = e; }
    return out;
}
static void the_dictionary_is_sound() {
    std::set<std::string> romanian;
    for (size_t i = 0; i < textCount(); ++i) {
        const UiText &t = textAt(i);
        if (i > 0 && strcmp(textAt(i - 1).en, t.en) >= 0) { printf("  order: %s\n", t.en); CHECK(false); }
        if (formats(t.en) != formats(t.ro)) { printf("  formats: %s\n", t.en); CHECK(false); }
        if (!romanian.insert(t.ro).second) { printf("  twice: %s\n", t.ro); CHECK(false); } // the way back must be clear
        for (const char *s : {t.en, t.ro}) for (; *s; ++s) if (static_cast<unsigned char>(*s) >= 0x80) { printf("  not in the fonts: %s\n", t.en); CHECK(false); break; }
        setLanguage(Language::En); CHECK(tr(t.en) == t.en || strcmp(tr(t.en), t.en) == 0);
        setLanguage(Language::Ro); CHECK(strcmp(tr(t.en), t.ro) == 0); CHECK(strcmp(romanianText(t.en), t.ro) == 0);
    }
    // A Romanian text that is the key of another pair would change into a third text.
    for (size_t i = 0; i < textCount(); ++i) for (size_t k = 0; k < textCount(); ++k)
        if (i != k && strcmp(textAt(i).ro, textAt(k).en) == 0) { printf("  also a key: %s\n", textAt(i).ro); CHECK(false); }
    CHECK(textCount() > 100);
}
static void changing_the_language_of_what_is_shown() {
    setLanguage(Language::Ro); const char *shown = tr("Menu"); CHECK(strcmp(shown, "Meniu") == 0);
    setLanguage(Language::En); CHECK(strcmp(translateShown(shown), "Menu") == 0); setLanguage(Language::Ro); CHECK(strcmp(translateShown("Menu"), "Meniu") == 0);
    CHECK(translateShown("12.4") == nullptr); CHECK(strcmp(tr("not there"), "not there") == 0);
    setLanguage(Language::En); CHECK(strcmp(romanianText("Menu"), "Meniu") == 0); // whatever the language shown
}
int main() { the_dictionary_is_sound(); changing_the_language_of_what_is_shown(); printf("test_ui_text: %d checks, %d failures\n", checks, failures); return failures != 0; }
