#pragma once

#include <stddef.h>
#include <stdint.h>

#include "log_format.h"

/*
 * Pictures of the screen on the card: /SHOT/<page>_<date>_<time>.bmp, 16 bits
 * per pixel (RGB565, with color masks in the header): exactly the pixels on the panel.
 * 1.2 MB each; 24 bits would take 1.8 MB without any extra information.
 *
 * The LVGL task copies the visible buffer to PSRAM, the card task writes it
 * (sd_logger). The folder is not /LOG, so the cleanup never sees these files.
 *
 * No Arduino dependency: tests/test_log_format.cpp.
 */

constexpr size_t SHOT_PAGE_SIZE = 12; // page name with the final zero
constexpr size_t SHOT_NAME_SIZE = 48;
constexpr size_t BMP_HEADER_SIZE = 66;
constexpr uint8_t MAX_SHOTS = 50; // then new ones are refused; nothing is deleted by itself

// number 0: no suffix. Without a date the random number of this start is used:
// "/SHOT/DPF_3FA2910C_01.bmp". Returns the length, 0 = does not fit.
size_t formatShotFileName(const char *page, const LogTime &time, uint32_t boot, uint32_t number,
                          char *out, size_t size);
// Only names (without folder) that formatShotFileName() can produce.
bool isShotFileName(const char *name);
// width must be even: then a row needs no padding.
void formatBmpHeader(uint8_t *out, uint16_t width, uint16_t height);
