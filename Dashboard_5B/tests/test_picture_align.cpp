// PC test: g++ -std=c++17 -Wall -Wextra tests/test_picture_align.cpp -o test_picture_align
// The picture must never stay moved by one block of lines after a lost interrupt.
#include "../src/picture_align.h"
#include <cstdio>
#include <initializer_list>

int failures = 0, checks = 0;
void check(bool ok, const char *what) {
    ++checks;
    if (!ok) { ++failures; printf("FAIL %s\n", what); }
}

/** The counter of the screen driver: it only grows, like in the library. */
struct Driver {
    uint32_t count = 0;
    PictureAlign align{20};
    bool frame(uint32_t blocks) {
        count += blocks;
        const bool reset = align.resetCounter(count);
        if (reset) count = 0;
        return reset;
    }
    bool moved() const { return count % 2 != 0; }
};

void trustsOnlyAKnownCounter() {
    Driver d;
    for (uint32_t i = 0; i < PictureAlign::FRAMES_TO_TRUST; ++i) check(!d.frame(20), "no reset before the counter is known");
    check(d.frame(20), "reset once the counter is known");
    Driver other;
    for (int i = 0; i < 1000; ++i) check(!other.frame(7), "another layout of the driver is never written");
    Driver still;
    for (int i = 0; i < 1000; ++i) check(!still.frame(0), "a value that does not grow is never written");
}

void startsOverAfterAnOddFrame() {
    Driver d;
    for (uint32_t i = 0; i + 1 < PictureAlign::FRAMES_TO_TRUST; ++i) d.frame(20);
    check(!d.frame(19), "a lost block while learning");
    for (uint32_t i = 0; i < PictureAlign::FRAMES_TO_TRUST; ++i) check(!d.frame(20), "learning starts over");
    check(d.frame(20) && !d.moved(), "a picture moved during the start is put back");
}

void everyFrameStartsStraight() {
    Driver d;
    for (int i = 0; i < 50; ++i) d.frame(20);
    for (uint32_t blocks : {19u, 1u, 0u, 21u, 20u, 3u}) {
        check(d.frame(blocks) && !d.moved(), "the next frame is straight after a lost block");
    }
}

void growsPastTheEnd() {
    Driver d;
    d.count = 0xFFFFFFF0u;
    d.frame(20);
    for (uint32_t i = 0; i < PictureAlign::FRAMES_TO_TRUST; ++i) d.frame(20);
    check(d.frame(20), "the counter may pass its largest value");
}

int main() {
    trustsOnlyAKnownCounter();
    startsOverAfterAnOddFrame();
    everyFrameStartsStraight();
    growsPastTheEnd();
    printf("test_picture_align: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
