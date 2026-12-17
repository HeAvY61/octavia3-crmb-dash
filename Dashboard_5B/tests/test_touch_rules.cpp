// PC test: g++ -std=c++17 -Wall -Wextra tests/test_touch_rules.cpp -o test_touch_rules
#include "../src/touch_rules.h"
#include <cstdio>
#include <initializer_list>
#include "../src/config.h"

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static void what_the_finger_did() {
    CHECK(gestureOf(0, 0, false) == Gesture::Tap && gestureOf(79, -79, false) == Gesture::Tap);
    CHECK(gestureOf(0, -80, false) == Gesture::Up && gestureOf(0, 80, false) == Gesture::Down);
    CHECK(gestureOf(-80, 0, false) == Gesture::Left && gestureOf(80, 0, false) == Gesture::Right);
    CHECK(gestureOf(-200, 120, false) == Gesture::Left && gestureOf(120, 200, false) == Gesture::Down && gestureOf(90, 90, false) == Gesture::Down);
}

// On a list a short slide must not choose the row under the finger.
static void a_short_slide_on_a_list_is_no_tap() {
    CHECK(gestureOf(0, -40, true) == Gesture::Up && gestureOf(10, 40, true) == Gesture::Down);
    CHECK(gestureOf(0, -39, true) == Gesture::Tap && gestureOf(60, 45, true) == Gesture::Tap && gestureOf(0, -40, false) == Gesture::Tap);
}

static void only_the_main_pages_are_left_by_a_swipe() {
    const Gesture all[] = {Gesture::Tap, Gesture::Up, Gesture::Down, Gesture::Left, Gesture::Right};
    for (uint8_t page = MAIN_PAGE_COUNT; page < PAGE_COUNT; ++page)
        for (Gesture g : all) CHECK(swipeTarget(page, g) == page);
    for (uint8_t page : {PAGE_DASH, PAGE_CAR}) {
        CHECK(swipeTarget(page, Gesture::Down) == PAGE_TRIP && swipeTarget(page, Gesture::Up) == PAGE_STATUS && swipeTarget(page, Gesture::Tap) == page);
    }
    CHECK(swipeTarget(PAGE_DASH, Gesture::Left) == PAGE_CAR && swipeTarget(PAGE_CAR, Gesture::Left) == PAGE_CAR);
    CHECK(swipeTarget(PAGE_CAR, Gesture::Right) == PAGE_DASH && swipeTarget(PAGE_DASH, Gesture::Right) == PAGE_CONNECTION);
}

static void the_list_moves_by_whole_screens_and_stops_at_its_ends() {
    CHECK(listFirst(0, 4, 9, 1) == 4 && listFirst(4, 4, 9, 1) == 8 && listFirst(8, 4, 9, 1) == 8);
    CHECK(listFirst(8, 4, 9, -1) == 4 && listFirst(4, 4, 9, -1) == 0 && listFirst(0, 4, 9, -1) == 0);
    CHECK(listFirst(0, 4, 4, 1) == 0 && listFirst(0, 4, 0, 1) == 0 && listFirst(0, 4, 5, 1) == 4);
}

int main() {
    what_the_finger_did(); a_short_slide_on_a_list_is_no_tap(); only_the_main_pages_are_left_by_a_swipe(); the_list_moves_by_whole_screens_and_stops_at_its_ends();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
