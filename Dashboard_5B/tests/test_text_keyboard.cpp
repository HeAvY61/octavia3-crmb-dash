// PC test: g++ -std=c++17 -Wall -Wextra tests/test_text_keyboard.cpp src/text_keyboard.cpp -o test_text_keyboard
// Not compiled by Arduino.
#include "../src/text_keyboard.h"
#include <cstdio>
#include <set>
#include <string>
static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static void every_character_once() {
    TextKeyboard k; k.begin(64); std::set<char> seen{' '}; int twice = 0;
    for (int layer = 0; layer < 3; ++layer) { for (uint8_t i = 0; i < TextKeyboard::KEYS; ++i) if (const char c = k.at(i)) if (!seen.insert(c).second && !(c >= '0' && c <= '9')) ++twice; if (layer == 0) k.press(TextKeyboard::SHIFT); else k.toggleSymbols(); }
    bool all = true; for (char c = ' '; c <= '~'; ++c) all = all && seen.count(c) == 1; CHECK(all && seen.size() == 95 && twice == 0);
}
static void writing() {
    TextKeyboard k; k.begin(5); k.press(10); k.press(TextKeyboard::SHIFT); k.press(11); k.press(TextKeyboard::SHIFT); k.press(0); k.space(); k.toggleSymbols(); k.press(0); CHECK(std::string(k.text()) == "qW1 !" && k.length() == 5);
    k.press(1); CHECK(k.length() == 5); char out[3 * TextKeyboard::MAX + 1]; k.hidden(out, sizeof(out), true); CHECK(std::string(out) == "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2!"); k.hidden(out, sizeof(out), false); CHECK(std::string(out).size() == 15);
    k.press(33); k.press(200); CHECK(k.length() == 5); k.press(TextKeyboard::ERASE); CHECK(std::string(k.text()) == "qW1 "); for (int i = 0; i < 9; ++i) k.press(TextKeyboard::ERASE); CHECK(k.length() == 0); k.hidden(out, sizeof(out), true); CHECK(out[0] == 0);
    k.toggleSymbols(); CHECK(k.layer() == TextKeyboard::Layer::Lower); k.begin(1000); for (int i = 0; i < 100; ++i) k.press(5); CHECK(k.length() == 64); k.hidden(out, sizeof(out), false); CHECK(std::string(out).size() == 192); k.clear(); CHECK(std::string(k.text(), 64) == std::string(64, '\0'));
}
int main() { every_character_once(); writing(); printf("text_keyboard: %d checks, %d failures\n", checks, failures); return failures != 0; }
