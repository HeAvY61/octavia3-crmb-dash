// g++ -std=c++17 -Wall -Wextra tests/test_loop_step.cpp -o t && ./t
#include "../src/loop_step.h"
#include <cstdio>

static int checks = 0, failures = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    printf("FAIL %s:%d %s\n", __func__, __LINE__, #condition); } } while (0)

// Always at least 1 ms of sleep, so that the tasks below can run, and never over one step.
static void always_sleeps_and_never_too_long() {
    for (uint32_t now = 0; now < 1000; ++now) {
        const uint32_t wait = untilNextStep(now, 10);
        CHECK(wait >= 1 && wait <= 10 && (now + wait) % 10 == 0);
    }
}

// The work takes a few ms: the next turn still starts on time, so the 50 ms between two
// requests do not become 60.
static void late_work_does_not_move_the_rhythm() {
    CHECK(untilNextStep(1000, 10) == 10);
    CHECK(untilNextStep(1003, 10) == 7);
    CHECK(untilNextStep(1009, 10) == 1);
    CHECK(untilNextStep(1012, 10) == 8);
}

static void the_clock_turns_over() {
    const uint32_t wait = untilNextStep(0xFFFFFFFFUL, 10);
    CHECK(wait >= 1 && wait <= 10);
}

int main() {
    always_sleeps_and_never_too_long();
    late_work_does_not_move_the_rhythm();
    the_clock_turns_over();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
