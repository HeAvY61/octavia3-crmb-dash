#include "text_keyboard.h"

#include <string.h>

namespace {
// In the order of the keys; ' ' = shift, erase or an empty key.
constexpr char LOWER[] = "1234567890" "qwertyuiop" "asdfghjkl" " zxcvbnm ";
constexpr char UPPER[] = "1234567890" "QWERTYUIOP" "ASDFGHJKL" " ZXCVBNM ";
constexpr char SYMBOLS[] = "!@#$%^&*()" "-_=+[]{}\\|" ";:'\",.<>/" " ?`~     ";
static_assert(sizeof(LOWER) == TextKeyboard::KEYS + 1 && sizeof(UPPER) == sizeof(LOWER) && sizeof(SYMBOLS) == sizeof(LOWER), "One for each key");
constexpr char DOT[] = "\xE2\x80\xA2";
} // namespace

void TextKeyboard::begin(size_t longest) {
    clear();
    longest_ = longest < MAX ? longest : MAX;
    layer_ = Layer::Lower;
}

void TextKeyboard::clear() {
    memset(text_, 0, sizeof(text_));
    length_ = 0;
}

char TextKeyboard::at(uint8_t key) const {
    if (key >= KEYS) return '\0';
    const char c = (layer_ == Layer::Lower ? LOWER : layer_ == Layer::Upper ? UPPER : SYMBOLS)[key];
    return c == ' ' ? '\0' : c;
}

void TextKeyboard::add(char c) {
    if (length_ < longest_) text_[length_++] = c;
}

void TextKeyboard::press(uint8_t key) {
    if (key == SHIFT) {
        layer_ = layer_ == Layer::Upper ? Layer::Lower : Layer::Upper;
    } else if (key == ERASE) {
        if (length_ > 0) text_[--length_] = '\0';
    } else if (at(key) != '\0') {
        add(at(key));
    }
}

void TextKeyboard::hidden(char *out, size_t size, bool showLast) const {
    size_t used = 0;
    for (size_t i = 0; i < length_ && used + sizeof(DOT) <= size; ++i) {
        if (showLast && i + 1 == length_) {
            out[used++] = text_[i];
            break;
        }
        memcpy(out + used, DOT, sizeof(DOT) - 1);
        used += sizeof(DOT) - 1;
    }
    out[used] = '\0';
}
