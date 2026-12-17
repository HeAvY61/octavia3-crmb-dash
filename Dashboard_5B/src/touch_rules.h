#pragma once

#include <stdint.h>

#include "config.h"

/*
 * V13.8: what a touch means. A swipe changes the page only from a main page; everywhere else the
 * page is left only through the buttons of the header, so a wrong touch does not lose it.
 *
 * No Arduino or LVGL dependency: tests/test_touch_rules.cpp.
 */
enum class Gesture : uint8_t { Tap, Up, Down, Left, Right }; // where the finger went

constexpr int32_t SWIPE_MIN_DISTANCE = 80;
constexpr int32_t LIST_MIN_DISTANCE = 40; // up or down on a list: a short slide must not choose a row

constexpr Gesture gestureOf(int32_t dx, int32_t dy, bool onList) {
    const int32_t x = dx < 0 ? -dx : dx, y = dy < 0 ? -dy : dy;
    if (y >= x && y >= (onList ? LIST_MIN_DISTANCE : SWIPE_MIN_DISTANCE)) return dy > 0 ? Gesture::Down : Gesture::Up;
    if (x >= SWIPE_MIN_DISTANCE) return dx > 0 ? Gesture::Right : Gesture::Left;
    return Gesture::Tap;
}

// The page that a gesture opens; the same page: none.
constexpr uint8_t swipeTarget(uint8_t page, Gesture gesture) {
    if (page >= MAIN_PAGE_COUNT) return page;
    switch (gesture) {
        case Gesture::Down: return SWIPE_DOWN_PAGE;
        case Gesture::Up: return SWIPE_UP_PAGE;
        case Gesture::Left: return page + 1 < MAIN_PAGE_COUNT ? page + 1 : page;
        case Gesture::Right: return page > 0 ? page - 1 : SWIPE_RIGHT_PAGE;
        default: return page;
    }
}

// The first row shown after a list moved by a screen of rows: step 1 further, -1 back.
constexpr uint8_t listFirst(uint8_t first, uint8_t rows, uint8_t count, int8_t step) {
    if (step > 0) return first + rows < count ? static_cast<uint8_t>(first + rows) : first;
    return first > rows ? static_cast<uint8_t>(first - rows) : 0;
}
