// g++ -std=c++17 -Wall -Wextra -Werror tests/test_board_load.cpp src/board_load.cpp -o test_board_load
#include "../src/board_load.h"

#include <cmath>
#include <cstdint>
#include <cstdio>

static int checks = 0, failures = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static bool near(float a, float b) { return std::fabs(a - b) < 0.05f; }

static void one_second() {
    BoardLoad load;
    const TaskTime before[] = {{"IDLE0", 1, 1000}, {"IDLE1", 2, 2000}, {"lvgl", 3, 500}, {"loopTask", 4, 0},
                               {"can_rx", 5, 0}, {"sd_log", 6, 0}, {"usb_out", 7, 0}, {"Tmr Svc", 8, 0}};
    load.sample(before, 8, 10000);
    CHECK(!load.known());
    // One second later: core 0 free 82 %, core 1 free 38 %.
    const TaskTime after[] = {{"IDLE0", 1, 821000}, {"IDLE1", 2, 382000}, {"lvgl", 3, 540500}, {"loopTask", 4, 80000},
                              {"can_rx", 5, 80000}, {"sd_log", 6, 40000}, {"usb_out", 7, 20000}, {"Tmr Svc", 8, 40000}};
    load.sample(after, 8, 1010000);
    CHECK(load.known());
    CHECK(near(load.core(0), 18.0f) && near(load.core(1), 62.0f));
    CHECK(near(load.part(LoadPart::Screen), 27.0f) && near(load.part(LoadPart::Program), 4.0f));
    CHECK(near(load.part(LoadPart::Can), 4.0f) && near(load.part(LoadPart::Card), 3.0f) && near(load.part(LoadPart::Other), 2.0f));
    CHECK(near(load.part(LoadPart::Free), 60.0f));
    float all = 0;
    for (uint8_t i = 0; i < LOAD_PARTS; ++i) all += load.part(static_cast<LoadPart>(i));
    CHECK(near(all, 100.0f));
    BoardLoad few; // the small tasks are not asked: the same result
    few.sample(before, 7, 10000);
    few.sample(after, 7, 1010000);
    CHECK(near(few.part(LoadPart::Other), 2.0f) && near(few.part(LoadPart::Free), 60.0f));
}

static void counters_wrap() { // 32 bits of microseconds: about 71 minutes
    BoardLoad load;
    const TaskTime before[] = {{"IDLE0", 1, UINT32_MAX - 499999}, {"IDLE1", 2, 0}, {"lvgl", 3, UINT32_MAX}};
    load.sample(before, 3, UINT32_MAX - 99999);
    const TaskTime after[] = {{"IDLE0", 1, 500000}, {"IDLE1", 2, 500000}, {"lvgl", 3, 499999}};
    load.sample(after, 3, 900000);
    CHECK(load.known() && near(load.core(0), 0.0f) && near(load.core(1), 50.0f) && near(load.part(LoadPart::Screen), 25.0f));
}

static void new_tasks_and_limits() {
    BoardLoad load;
    const TaskTime before[] = {{"IDLE0", 1, 0}, {"IDLE1", 2, 0}};
    load.sample(before, 2, 0);
    // A task that was not there: not counted until the next sample. Small errors never give under 0.
    const TaskTime after[] = {{"IDLE0", 1, 1000400}, {"IDLE1", 2, 1000000}, {"new", 9, 300000}};
    load.sample(after, 3, 1000000);
    CHECK(load.known() && load.core(0) == 0.0f && near(load.part(LoadPart::Free), 100.0f) && load.part(LoadPart::Other) == 0.0f);
    // The other order of the tasks is the same thing.
    const TaskTime later[] = {{"new", 9, 800000}, {"IDLE1", 2, 1500000}, {"IDLE0", 1, 2000400}};
    load.sample(later, 3, 2000000);
    CHECK(near(load.part(LoadPart::Other), 25.0f) && near(load.core(1), 50.0f));
    load.reset(); // the page was closed and opened again
    CHECK(!load.known() && load.core(0) == 0.0f && load.part(LoadPart::Free) == 0.0f);
    load.sample(later, 3, 2000000);
    load.sample(later, 3, 2000000); // no time has passed
    CHECK(!load.known());
    CHECK(load.core(7) == 0.0f && load.part(LoadPart::Count) == 0.0f);
}

static void too_many() {
    static TaskTime many[BoardLoad::MAX_TASKS + 10];
    for (uint32_t i = 0; i < BoardLoad::MAX_TASKS + 10; ++i) many[i] = {"x", i, i};
    BoardLoad load;
    load.sample(many, BoardLoad::MAX_TASKS + 10, 5);
    load.sample(many, BoardLoad::MAX_TASKS + 10, 1000005);
    CHECK(load.known());
}

int main() {
    one_second();
    counters_wrap();
    new_tasks_and_limits();
    too_many();
    printf("test_board_load: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
