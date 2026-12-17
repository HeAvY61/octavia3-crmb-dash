#include "duration.h"

#include <stdio.h>

void formatDuration(char *out, size_t size, uint32_t seconds, Language language) {
    const unsigned long s = seconds, days = s / 86400;
    if (s < 60) snprintf(out, size, "%lu s", s);
    else if (s < 3600) snprintf(out, size, "%lu min %02lu s", s / 60, s % 60);
    else if (days == 0) snprintf(out, size, "%lu h %02lu min", s / 3600, s / 60 % 60);
    else {
        // Romanian plural of "zi" (day): "1 zi, 2 zile, 19 zile, 20 de zile, 101 zile, 120 de zile".
        const bool romanian = language == Language::Ro;
        const bool de = romanian && (days % 100 >= 20 || (days >= 100 && days % 100 == 0));
        snprintf(out, size, "%lu %s %lu h", days, days == 1 ? (romanian ? "zi" : "day") : de ? "de zile" : romanian ? "zile" : "days", s / 3600 % 24);
    }
}

void formatAgo(char *out, size_t size, bool happened, uint32_t atMs, uint32_t nowMs) {
    if (!happened) {
        snprintf(out, size, "%s", tr("never"));
        return;
    }
    constexpr uint32_t NEWER_MS = 5000;
    const uint32_t age = nowMs - atMs;
    char text[DURATION_SIZE];
    formatDuration(text, sizeof(text), age > UINT32_MAX - NEWER_MS ? 0 : age / 1000);
    snprintf(out, size, tr("%s ago"), text);
}
