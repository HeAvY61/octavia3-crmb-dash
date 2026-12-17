// g++ -std=c++17 -Wall -Wextra tests/test_drag_settle.cpp src/drag_settle.cpp -o t && ./t
#include "../src/drag_settle.h"
#include <cstdio>

static int checks = 0, failures = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    printf("FAIL %s:%d %s\n", __func__, __LINE__, #condition); } } while (0)

static void while_it_moves_nothing_is_applied() {
    DragSettle drag;
    int applied = 0;
    uint32_t now = 1000;
    for (int level = 100; level >= 20; --level, now += 20) applied += drag.update(level, true, now);
    CHECK(applied == 0);
    CHECK(drag.update(20, false, now)); // the finger is lifted
}

static void a_finger_that_waits_shows_the_level_once() {
    DragSettle drag;
    int applied = 0;
    for (uint32_t now = 1000; now < 3000; now += 20) {
        const bool apply = drag.update(60, true, now);
        if (apply) CHECK(now - 1000 >= DragSettle::SETTLE_MS && now - 1000 < DragSettle::SETTLE_MS + 20);
        applied += apply;
    }
    CHECK(applied == 1);
    CHECK(!drag.update(59, true, 3000)); // it moves again
    CHECK(drag.update(59, true, 3000 + DragSettle::SETTLE_MS));
}

static void a_short_touch_applies_at_once() {
    DragSettle drag;
    CHECK(!drag.update(40, true, 500));
    CHECK(drag.update(40, false, 540));
    CHECK(!drag.update(40, true, 900)); // the same level in another touch
    CHECK(drag.update(40, false, 940));
}

static void moving_is_forgotten_by_itself() {
    DragSettle drag;
    CHECK(!drag.moving(0));
    drag.update(40, true, 500);
    CHECK(drag.moving(510));
    CHECK(!drag.moving(500 + DragSettle::LOST_MS)); // another page opened under the finger
    drag.update(41, true, 2000);
    drag.update(41, false, 2020);
    CHECK(!drag.moving(2021));
}

static void the_clock_of_the_board_wraps() {
    DragSettle drag;
    const uint32_t start = 0xFFFFFFFF - 50;
    CHECK(!drag.update(40, true, start));
    CHECK(!drag.update(40, true, start + 100));
    CHECK(drag.update(40, true, start + DragSettle::SETTLE_MS));
}

int main() {
    while_it_moves_nothing_is_applied();
    a_finger_that_waits_shows_the_level_once();
    a_short_touch_applies_at_once();
    moving_is_forgotten_by_itself();
    the_clock_of_the_board_wraps();
    printf("test_drag_settle: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
