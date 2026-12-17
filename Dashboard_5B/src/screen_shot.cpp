#include "screen_shot.h"

#include <stdio.h>
#include <string.h>

size_t formatShotFileName(const char *page, const LogTime &time, uint32_t boot, uint32_t number,
                          char *out, size_t size) {
    int length;
    if (logTimeHasDate(time)) {
        length = snprintf(out, size, "/SHOT/%s_%04u%02u%02u_%02u%02u%02u", page, time.year, time.month, time.day,
                          time.hour, time.minute, time.second);
    } else {
        length = snprintf(out, size, "/SHOT/%s_%08lX", page, static_cast<unsigned long>(boot));
        if (number == 0) number = 1;
    }
    if (length < 0 || static_cast<size_t>(length) >= size) return 0;
    const size_t used = static_cast<size_t>(length);
    const int rest = number == 0 ? snprintf(out + used, size - used, ".bmp") :
                                   snprintf(out + used, size - used, "_%02lu.bmp", static_cast<unsigned long>(number));
    return rest < 0 || static_cast<size_t>(rest) >= size - used ? 0 : used + static_cast<size_t>(rest);
}

bool isShotFileName(const char *name) {
    if (name == nullptr) return false;
    char page[SHOT_PAGE_SIZE];
    size_t letters = 0;
    while ((name[letters] >= 'A' && name[letters] <= 'Z') || (name[letters] >= 'a' && name[letters] <= 'z')) {
        if (letters + 1 == sizeof(page)) return false;
        page[letters] = name[letters];
        ++letters;
    }
    page[letters] = '\0';
    if (letters == 0 || name[letters] != '_') return false;
    // Read the fields, write the name again: it must be the same.
    const char *rest = name + letters + 1;
    char again[SHOT_NAME_SIZE];
    LogTime time;
    unsigned year, month, day, hour, minute, second, number = 0;
    unsigned long boot = 0;
    int used = 0;
    if (sscanf(rest, "%4u%2u%2u_%2u%2u%2u%n", &year, &month, &day, &hour, &minute, &second, &used) == 6 && used == 15) {
        time.rtcValid = true;
        time.year = static_cast<uint16_t>(year);
        time.month = static_cast<uint8_t>(month);
        time.day = static_cast<uint8_t>(day);
        time.hour = static_cast<uint8_t>(hour);
        time.minute = static_cast<uint8_t>(minute);
        time.second = static_cast<uint8_t>(second);
        if (!logTimeIsReal(time)) return false;
        if (rest[used] == '_' && (sscanf(rest + used, "_%2u", &number) != 1 || number < 2)) return false;
    } else if (sscanf(rest, "%8lx_%2u", &boot, &number) != 2 || number == 0) {
        return false;
    }
    return formatShotFileName(page, time, static_cast<uint32_t>(boot), number, again, sizeof(again)) != 0 &&
           sameFileName(again + 6, name); // after "/SHOT/"
}

void formatBmpHeader(uint8_t *out, uint16_t width, uint16_t height) {
    memset(out, 0, BMP_HEADER_SIZE);
    const auto put32 = [out](size_t at, uint32_t value) {
        for (uint8_t i = 0; i < 4; ++i) out[at + i] = static_cast<uint8_t>(value >> (8 * i));
    };
    const uint32_t pixels = 2u * width * height;
    out[0] = 'B';
    out[1] = 'M';
    put32(2, BMP_HEADER_SIZE + pixels);
    put32(10, BMP_HEADER_SIZE);
    put32(14, 40);
    put32(18, width);
    put32(22, height); // positive: the first row in the file is the lowest one
    out[26] = 1;       // planes
    out[28] = 16;      // bits per pixel
    out[30] = 3;       // BI_BITFIELDS: the three masks follow the 40 bytes
    put32(34, pixels);
    put32(54, 0xF800); // red
    put32(58, 0x07E0); // green
    put32(62, 0x001F); // blue
}
