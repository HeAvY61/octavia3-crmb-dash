#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ui_text.h"

/*
 * The only way a duration is shown on the screen: "45 s", "3 min 20 s", "2 h 05 min",
 * "1 zi 3 h", "25 de zile 3 h" (days). No Arduino dependency: tests/test_duration.cpp.
 */
constexpr size_t DURATION_SIZE = 24;

// The log is written in English, whatever the language of the screen: it gives Language::En (V13.10).
void formatDuration(char *out, size_t size, uint32_t seconds, Language language = currentLanguage());
// "acum 45 s" (45 s ago), or "niciodata" (never) if it never happened. Both times are
// millis(). An event slightly newer than nowMs (another task was faster) counts as now.
void formatAgo(char *out, size_t size, bool happened, uint32_t atMs, uint32_t nowMs);
