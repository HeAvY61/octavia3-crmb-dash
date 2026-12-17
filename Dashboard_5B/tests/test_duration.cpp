// PC test: g++ -std=c++17 -Wall -Wextra tests/test_duration.cpp src/duration.cpp src/ui_text.cpp -o test_duration
#include "../src/duration.h"
#include "../src/ui_text.h"
#include <cstdio>
#include <string>

static int failures = 0, checks = 0;
static void same(const std::string &got, const char *want) { ++checks; if (got != want) { ++failures; printf("FAIL <%s> want <%s>\n", got.c_str(), want); } }
static std::string d(uint32_t s) { char t[DURATION_SIZE]; formatDuration(t, sizeof(t), s); return t; }
static std::string ago(bool h, uint32_t at, uint32_t now) { char t[DURATION_SIZE + 8]; formatAgo(t, sizeof(t), h, at, now); return t; }

int main() {
    same(d(0), "0 s"); same(d(45), "45 s"); same(d(59), "59 s"); same(d(60), "1 min 00 s"); same(d(200), "3 min 20 s");
    same(d(3599), "59 min 59 s"); same(d(3600), "1 h 00 min"); same(d(7500), "2 h 05 min"); same(d(86399), "23 h 59 min");
    same(d(86400), "1 zi 0 h"); same(d(97200), "1 zi 3 h"); same(d(2 * 86400 + 3600), "2 zile 1 h"); same(d(19 * 86400), "19 zile 0 h");
    same(d(20 * 86400), "20 de zile 0 h"); same(d(49 * 86400), "49 de zile 0 h"); same(d(100 * 86400), "100 de zile 0 h");
    same(d(101 * 86400), "101 zile 0 h"); same(d(UINT32_MAX), "49710 zile 6 h");
    same(ago(false, 0, 99999), "niciodata"); same(ago(true, 1000, 46999), "acum 45 s"); same(ago(true, 1000, 1000), "acum 0 s");
    same(ago(true, 1005, 1000), "acum 0 s");                 // the frame came after "now" was read
    same(ago(true, 0xFFFFF000u, 0x00002710u), "acum 14 s");  // millis() wrapped
    same(ago(true, 0, 200000), "acum 3 min 20 s");
    setLanguage(Language::En); same(d(86400), "1 day 0 h"); same(d(20 * 86400), "20 days 0 h"); same(ago(true, 1000, 46999), "45 s ago"); same(ago(false, 0, 1), "never");
    { char t[DURATION_SIZE]; formatDuration(t, sizeof(t), 86400, Language::Ro); same(t, "1 zi 0 h"); } // the log, whatever the screen shows
    printf("duration: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
