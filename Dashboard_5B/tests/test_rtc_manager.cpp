// PC test: g++ -std=c++17 -Wall -Wextra -Itests/fakes tests/test_rtc_manager.cpp src/rtc_manager.cpp -o test_rtc
// A fake PCF85063 register file. Its clock counts only while STOP and EXT_TEST are both clear, like the chip.
#include "../src/rtc_manager.h"
#include <driver/i2c.h>
#include <cstdio>
#include <cstring>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static uint8_t reg[0x12];
static std::vector<uint8_t> written; // every register address written
static int ignoreWrites = -1;        // register whose writes are lost
static bool absent = false;

int i2c_master_write_read_device(int, uint8_t address, const uint8_t *out, size_t, uint8_t *in, size_t size, uint32_t) {
    if (absent || address != 0x51) return -1;
    memcpy(in, reg + out[0], size);
    return ESP_OK;
}
int i2c_master_write_to_device(int, uint8_t address, const uint8_t *data, size_t size, uint32_t) {
    if (absent || address != 0x51) return -1;
    for (size_t i = 1; i < size; ++i) {
        const uint8_t r = static_cast<uint8_t>(data[0] + i - 1);
        written.push_back(r);
        if (r != ignoreWrites) reg[r] = data[i];
    }
    return ESP_OK;
}
static void second() { // one second of real time
    if (reg[0] & 0xA0) return;
    if ((reg[4] & 0x7F) < 0x59) reg[4] = static_cast<uint8_t>((reg[4] & 0x0F) == 9 ? reg[4] + 7 : reg[4] + 1);
}
static void chip(uint8_t control1) {
    memset(reg, 0, sizeof(reg));
    const uint8_t time[7] = {0x10, 0x20, 0x09, 0x15, 2, 0x12, 0x26}; // 2026-12-15 09:20:10
    reg[0] = control1;
    memcpy(reg + 4, time, sizeof(time));
    written.clear(); ignoreWrites = -1; absent = false;
}
static bool timeWritten() { for (uint8_t r : written) if (r >= 4 && r <= 10) return true; return false; }

static void ext_test_is_cleared_at_start() { // 0x88: the value read on the board
    for (bool cold : {false, true}) for (uint8_t control : {0x88, 0x80, 0xA8, 0x28, 0x89}) {
        chip(control); RtcManager rtc; RtcDateTime t;
        CHECK(rtc.begin(cold)); CHECK(rtc.wasClockResumed()); CHECK(!rtc.wasInitialized());
        CHECK(reg[0] == (control & ~0xA0)); CHECK(!timeWritten());
        CHECK(rtc.getLastDateTime(t) && t.hour == 9 && t.minute == 20 && t.second == 10);
        second(); second(); CHECK(rtc.read(t) && t.second == 12);
    }
}
static void healthy_chip_is_left_alone() {
    chip(0x09); RtcManager rtc;
    CHECK(rtc.begin(false)); CHECK(!rtc.wasClockResumed()); CHECK(written.empty()); CHECK(reg[0] == 0x09);
}
static void read_reports_a_stopped_clock() {
    for (uint8_t control : {0x80, 0x20, 0x88}) {
        chip(0x08); RtcManager rtc; RtcDateTime t; CHECK(rtc.begin(false));
        reg[0] = control; CHECK(!rtc.read(t)); CHECK(t.oscillatorStopped); CHECK(t.minute == 20);
    }
}
static RtcDateTime wish() { RtcDateTime t; t.year = 2026; t.month = 12; t.day = 16; t.hour = 11; t.minute = 5; return t; }
static void set_clears_ext_test_and_keeps_other_bits() {
    chip(0x08); RtcManager rtc; CHECK(rtc.begin(false));
    reg[0] = 0x8B; // EXT_TEST, bit 3, 12-hour mode, CAP_SEL
    CHECK(rtc.setDateTime(wish())); CHECK(reg[0] == 0x09);
    RtcDateTime t; second(); CHECK(rtc.read(t) && t.day == 16 && t.hour == 11 && t.minute == 5 && t.second == 1);
}
static void set_fails_when_not_verified() {
    for (int lost : {0, 4, 5, 6, 7, 9, 10}) {
        chip(0x08); RtcManager rtc; CHECK(rtc.begin(false));
        RtcDateTime w = wish(); w.year = 2027; w.month = 11;
        if (lost == 0) reg[0] = 0x88;
        ignoreWrites = lost; CHECK(!rtc.setDateTime(w));
    }
    chip(0x08); RtcManager rtc; CHECK(rtc.begin(false)); absent = true; CHECK(!rtc.setDateTime(wish()));
}
static void cold_start_from_build_time_clears_ext_test() {
    chip(0x88); reg[4] |= 0x80; // oscillator stop flag: the time is not valid
    RtcManager rtc; CHECK(rtc.begin(true)); CHECK(rtc.wasInitialized()); CHECK(reg[0] == 0x08); CHECK(!(reg[4] & 0x80));
}

int main() {
    ext_test_is_cleared_at_start(); healthy_chip_is_left_alone(); read_reports_a_stopped_clock();
    set_clears_ext_test_and_keeps_other_bits(); set_fails_when_not_verified(); cold_start_from_build_time_clears_ext_test();
    printf("rtc_manager: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
