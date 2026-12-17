#pragma once

#include <stdint.h>

/*
 * V13.6: keeps the picture in its place. The screen driver copies the picture in blocks of
 * lines, alternately into two small buffers, and picks the buffer from a counter that only
 * grows. A write in the flash delays the interrupts; when one is lost, the counter stays odd
 * and the picture stays moved by one block until the restart. Newer drivers set the counter
 * to zero at every frame; this does the same for the driver built into ESP-IDF 5.5.5.
 *
 * The counter is a private field of the driver, so it is written only after it has grown
 * exactly as expected for FRAMES_TO_TRUST frames in a row.
 * No Arduino dependency: tests/test_picture_align.cpp.
 */
class PictureAlign {
public:
    static constexpr int LINES_PER_BLOCK = 30;       // the bounce buffer of the screen
    static constexpr uint32_t FRAMES_TO_TRUST = 16;

    explicit constexpr PictureAlign(uint32_t blocksPerFrame) : blocks_(blocksPerFrame) {}

    /** Once per frame, before its first block; true: the caller sets the counter to zero. */
    inline __attribute__((always_inline)) bool resetCounter(uint32_t count) {
        if (good_ >= FRAMES_TO_TRUST) return true;
        good_ = count - last_ == blocks_ ? good_ + 1 : 0;
        last_ = count;
        return false;
    }

private:
    const uint32_t blocks_;
    uint32_t last_ = 0, good_ = 0;
};
