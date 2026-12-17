#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * What the keys of the page Keyboard write: the name of a network or its password. All the
 * characters of ASCII can be written. Four rows: 10, 10, 9 and 7 keys between "shift" and "erase".
 * No Arduino dependency: tests/test_text_keyboard.cpp. How it looks: src/ui/keyboard.h.
 */
class TextKeyboard {
public:
    static constexpr size_t MAX = 64; // the longest Wi-Fi key
    static constexpr uint8_t KEYS = 38, SHIFT = 29, ERASE = 37;
    enum class Layer : uint8_t { Lower, Upper, Symbols };

    void begin(size_t longest); // also forgets what was written
    void clear();
    Layer layer() const { return layer_; }
    char at(uint8_t key) const; // 0: not a character, or an empty key
    void press(uint8_t key);
    void space() { add(' '); }
    void toggleSymbols() { layer_ = layer_ == Layer::Symbols ? Layer::Lower : Layer::Symbols; }

    const char *text() const { return text_; }
    size_t length() const { return length_; }
    // A dot for each character; the last one is shown. out: 3 * MAX + 1.
    void hidden(char *out, size_t size, bool showLast) const;

private:
    void add(char c);

    char text_[MAX + 1] = "";
    size_t length_ = 0, longest_ = MAX;
    Layer layer_ = Layer::Lower;
};
