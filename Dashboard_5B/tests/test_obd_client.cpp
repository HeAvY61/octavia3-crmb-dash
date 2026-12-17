// PC tests: g++ -std=c++17 -Wall -Wextra tests/test_obd_client.cpp src/obd/*.cpp -o test_obd
// The tests/ folder is not compiled by Arduino. Frames marked VCDS come from the log analysis.
#include "../src/obd_client.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

struct Sent { uint32_t id; uint8_t data[8]; uint8_t length; };
static std::vector<Sent> sent;
static bool sendOk = true;
static bool fakeSend(uint32_t id, const uint8_t *data, uint8_t length) {
    if (!sendOk) return false;
    Sent s{}; s.id = id; s.length = length; memcpy(s.data, data, length); sent.push_back(s);
    return true;
}
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static void rx(ObdClient &c, uint32_t id, std::vector<uint8_t> d, uint32_t now, bool ext = false) {
    d.resize(8, 0x55); c.onFrame(id, ext, d.data(), 8, now);
}
static void reset() { sent.clear(); sendOk = true; }

// Simulated ECU with the real mask from the log: 41 00 98 3B A0 13 (PID 20 supported).
static void answer(ObdClient &c, uint32_t now) {
    if (sent.empty()) return;
    const uint8_t pid = sent.back().data[2];
    switch (pid) {
        case 0x00: rx(c, 0x7E8, {0x06,0x41,0x00,0x98,0x3B,0xA0,0x13}, now); break;
        case 0x20: rx(c, 0x7E8, {0x06,0x41,0x20,0x00,0x00,0x20,0x01}, now); break; // 33, 40
        case 0x40: rx(c, 0x7E8, {0x06,0x41,0x40,0x40,0x00,0x00,0x10}, now); break; // 42, 5C
        case 0x01: rx(c, 0x7E8, {0x06,0x41,0x01,0x82,0x00,0x00,0x00}, now); break;
        case 0x0C: rx(c, 0x7E8, {0x04,0x41,0x0C,0x0C,0x0A}, now); break;
        case 0x0D: rx(c, 0x7E8, {0x03,0x41,0x0D,0x32}, now); break;
        case 0x05: rx(c, 0x7E8, {0x03,0x41,0x05,0x82}, now); break;
        case 0x42: rx(c, 0x7E8, {0x04,0x41,0x42,0x36,0xB0}, now); break;
        default:   rx(c, 0x7E8, {0x03,0x41,pid,0x64}, now); break;
    }
}

static void first_request_matches_vcds_frame() {
    reset(); ObdClient c; c.begin(fakeSend, 0); c.poll(10);
    CHECK(sent.size() == 1);
    const uint8_t expected[8] = {0x02,0x01,0x00,0,0,0,0,0}; // VCDS, ID 7DF
    CHECK(sent[0].id == 0x7DF && sent[0].length == 8 && memcmp(sent[0].data, expected, 8) == 0);
}
static void decodes_vcds_uds_rpm_passively() {
    reset(); ObdClient c; c.begin(fakeSend, 0); float v = 0;
    rx(c, 0x7E8, {0x05,0x62,0xF4,0x0C,0x0C,0x0A}, 100); // VCDS
    CHECK(c.value(ObdSignal::Rpm, 100, v) && std::fabs(v - 770.5f) < 0.01f);
    CHECK(c.isOnline(100));
}
static void discovery_then_polls_only_supported() {
    reset(); ObdClient c; c.begin(fakeSend, 0); uint32_t t = 0; size_t seen = 0;
    for (; t < 6000; ++t) { c.poll(t); if (sent.size() > seen) { seen = sent.size(); answer(c, t); } }
    CHECK(sent[0].data[2] == 0x00 && sent[1].data[2] == 0x20 && sent[2].data[2] == 0x40);
    int rpm = 0; bool oil = false, forbidden = false, onlyReads = true;
    for (auto &s : sent) {
        const uint8_t p = s.data[2];
        rpm += p == 0x0C; oil |= p == 0x5C; forbidden |= p == 0x62 || p == 0x63 || p == 0x60;
        onlyReads &= s.id == 0x7DF && s.data[0] == 0x02 && s.data[1] == 0x01;
    }
    CHECK(oil); CHECK(!forbidden); CHECK(onlyReads);
    CHECK(rpm >= 50 && rpm <= 62);            // ~10 Hz
    CHECK(sent.size() <= 6000 / 50 + 1);      // never more often than every 50 ms
    float v = 0;
    CHECK(c.value(ObdSignal::Speed, t, v) && v == 50);
    CHECK(c.value(ObdSignal::CoolantTemp, t, v) && v == 90);
    CHECK(c.value(ObdSignal::DtcCount, t, v) && v == 2);
    CHECK(c.value(ObdSignal::EcuVoltage, t, v) && std::fabs(v - 14.0f) < 0.01f);
    CHECK(!c.value(ObdSignal::TorquePercent, t, v));
}
static void background_traffic_is_not_ecu_signal() {
    reset(); ObdClient c; c.begin(fakeSend, 0);
    for (uint32_t t = 0; t < 10000; t += 500) rx(c, 0x17F00010, {0x20,0x10,0,0,0,0,0,0}, t, true); // VCDS
    CHECK(!c.isOnline(10000)); CHECK(!c.otherTesterActive(10000));
}
static void silent_bus_probes_slowly() {
    reset(); ObdClient c; c.begin(fakeSend, 0);
    for (uint32_t t = 0; t < 60000; ++t) c.poll(t);
    CHECK(sent.size() >= 55 && sent.size() <= 61);
    const size_t n = sent.size();
    for (uint32_t t = 60000; t < 160000; ++t) c.poll(t);
    CHECK(sent.size() - n >= 18 && sent.size() - n <= 21);
    for (auto &s : sent) CHECK(s.data[2] == 0x00);
}
static void yields_to_other_tester() {
    reset(); ObdClient c; c.begin(fakeSend, 0);
    uint32_t t = 0;
    for (; t < 3000; ++t) { if (t % 200 == 0) rx(c, 0x700, {0x02,0x3E,0x80}, t); c.poll(t); } // VCDS TesterPresent
    CHECK(sent.empty()); CHECK(c.otherTesterActive(t));
    for (; t < 9000; ++t) c.poll(t);
    CHECK(!sent.empty());                      // resumes after 5 s without a tester
}
static void yields_to_tester_on_other_modules() {
    // IDs from the VCDS log and other VAG modules, without TesterPresent on 700.
    for (uint32_t id : {0x710u, 0x773u, 0x77Au, 0x7B4u, 0x7DDu, 0x714u, 0x746u, 0x7E0u, 0x7E1u}) {
        reset(); ObdClient c; c.begin(fakeSend, 0);
        for (uint32_t t = 0; t < 8000; ++t) { if (t % 1000 == 0) rx(c, id, {0x02,0x10,0x03}, t); c.poll(t); }
        if (!sent.empty()) printf("  transmits over tester 0x%X\n", (unsigned)id);
        CHECK(sent.empty());
    }
    // Another ECU's reply to our own 7DF request does not mean another tester.
    reset(); ObdClient c; c.begin(fakeSend, 0); rx(c, 0x7E9, {0x06,0x41,0x00,0x80,0,0,0x01}, 5);
    CHECK(!c.otherTesterActive(6));
    rx(c, 0x3C0, {0,0,0,0}, 7); CHECK(!c.otherTesterActive(8));
}
static void slow_values_do_not_flicker() {
    // loop() delayed by drawing: one poll every 130 ms, all PIDs supported.
    reset(); ObdClient c; c.begin(fakeSend, 0); size_t seen = 0; bool had = false, lost = false; float v;
    for (uint32_t t = 0; t < 60000; t += 130) {
        c.poll(t);
        if (sent.size() > seen) {
            seen = sent.size(); const uint8_t pid = sent.back().data[2];
            if (pid % 0x20 == 0) rx(c, 0x7E8, {0x06,0x41,pid,0xFF,0xFF,0xFF,0xFF}, t);
            else rx(c, 0x7E8, {0x06,0x41,pid,0x64,0x64,0x64,0x64}, t);
        }
        const bool ok = c.value(ObdSignal::CoolantTemp, t, v);
        had |= ok; lost |= had && !ok;
    }
    CHECK(had); CHECK(!lost);
}
static void stale_rpm_disappears_quickly() {
    reset(); ObdClient c; c.begin(fakeSend, 0); float v;
    rx(c, 0x7E8, {0x04,0x41,0x0C,0x0C,0x0A}, 100);
    for (uint32_t t = 200; t <= 3200; t += 100) rx(c, 0x7E8, {0x03,0x41,0x05,0x82}, t);
    CHECK(c.isOnline(3200)); CHECK(!c.value(ObdSignal::Rpm, 3200, v));
}
static void loss_of_signal_goes_offline_and_restarts_discovery() {
    reset(); ObdClient c; c.begin(fakeSend, 0); uint32_t t = 0; size_t seen = 0;
    for (; t < 2000; ++t) { c.poll(t); if (sent.size() > seen) { seen = sent.size(); answer(c, t); } }
    CHECK(c.isOnline(t));
    for (; t < 5200; ++t) c.poll(t);
    float v; CHECK(!c.isOnline(t)); CHECK(!c.value(ObdSignal::Rpm, t, v));
    sent.clear(); for (; t < 7000; ++t) c.poll(t);
    CHECK(!sent.empty() && sent.back().data[2] == 0x00);
}
static void optional_mask_timeout_does_not_block() {
    reset(); ObdClient c; c.begin(fakeSend, 0); size_t seen = 0; bool rpm = false;
    for (uint32_t t = 0; t < 3000; ++t) {
        c.poll(t);
        if (sent.size() > seen) { seen = sent.size(); if (sent.back().data[2] != 0x20) answer(c, t); rpm |= sent.back().data[2] == 0x0C; }
    }
    CHECK(rpm);
}
static void rejects_malformed_and_foreign() {
    reset(); ObdClient c; c.begin(fakeSend, 0);
    rx(c, 0x7E9, {0x04,0x41,0x0C,0x10,0x00}, 1);          // another ECU
    rx(c, 0x7E8, {0x04,0x41,0x0C,0x10,0x00}, 1, true);    // extended ID
    rx(c, 0x7E8, {0x03,0x41,0x0C,0x10}, 1);               // too short
    rx(c, 0x7E8, {0x10,0x14,0x49,0x02,0x01}, 1);          // multi-frame
    rx(c, 0x7E8, {0x03,0x7F,0x01,0x12}, 1);               // negative reply
    rx(c, 0x7E8, {0xA8,0,0,0,0,0,0,0}, 1);
    const uint8_t shortFrame[2] = {0x04,0x41}; c.onFrame(0x7E8, false, shortFrame, 2, 1);
    CHECK(!c.isOnline(1));
}
static void survives_millis_wrap_and_send_failure() {
    reset(); const uint32_t start = 0xFFFFFE00u; ObdClient c; c.begin(fakeSend, start); size_t seen = 0; uint32_t t = start;
    for (int i = 0; i < 2000; ++i, ++t) { c.poll(t); if (sent.size() > seen) { seen = sent.size(); answer(c, t); } }
    CHECK(c.isOnline(t)); CHECK(sent.size() > 30);
    reset(); sendOk = false; ObdClient d; d.begin(fakeSend, 0);
    for (uint32_t i = 0; i < 5000; ++i) d.poll(i);
    CHECK(!d.isOnline(5000)); sendOk = true;
    for (uint32_t i = 5000; i < 7000; ++i) d.poll(i);
    CHECK(!sent.empty());
}
// ECU that supports all PIDs and replies after 10 ms.
// reply(pid, t): 0 = lost reply, 1 = positive, 2 = negative (7F 01 12).
template <typename Reply>
static void simulate(ObdClient &c, uint32_t from, uint32_t to, Reply reply) {
    size_t seen = sent.size(); uint32_t due = 0; int kind = 0; uint8_t pid = 0;
    for (uint32_t t = from; t < to; ++t) {
        if (kind != 0 && t == due) {
            if (kind == 2) rx(c, 0x7E8, {0x03,0x7F,0x01,0x12}, t);
            else if (pid % 0x20 == 0) rx(c, 0x7E8, {0x06,0x41,pid,0xFF,0xFF,0xFF,0xFF}, t);
            else rx(c, 0x7E8, {0x06,0x41,pid,0x64,0x64,0x64,0x64}, t);
            kind = 0;
        }
        c.poll(t);
        if (sent.size() > seen) { seen = sent.size(); pid = sent.back().data[2]; kind = reply(pid, t); due = t + 10; }
    }
}
static int countSent(uint8_t pid, size_t from = 0) {
    int n = 0; for (size_t i = from; i < sent.size(); ++i) n += sent[i].data[2] == pid; return n;
}
static void missing_mask_is_retried_slowly_until_answered() {
    for (uint8_t mask : {0x20, 0x40, 0x60}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); float v;
        simulate(c, 0, 35000, [mask](uint8_t pid, uint32_t) { return pid == mask ? 0 : 1; });
        CHECK(countSent(0x0C) > 300); CHECK(c.value(ObdSignal::Speed, 35000, v));
        CHECK(countSent(mask) >= 4 && countSent(mask) <= 6); // 2 quick ones, then one every 10 s
        CHECK(countSent(0x63) == 0);                         // mask 60 has not been read
        simulate(c, 35000, 60000, [](uint8_t, uint32_t) { return 1; });
        CHECK(c.value(ObdSignal::OilTemp, 60000, v)); CHECK(c.value(ObdSignal::EcuVoltage, 60000, v));
        CHECK(c.value(ObdSignal::TorquePercent, 60000, v));
        const int asked = countSent(mask);
        simulate(c, 60000, 90000, [](uint8_t, uint32_t) { return 1; });
        CHECK(countSent(mask) == asked);                     // no longer requested after a reply
    }
}
static void missing_mask_is_dropped_if_no_longer_offered() {
    reset(); ObdClient c; c.begin(fakeSend, 0);
    simulate(c, 0, 5000, [](uint8_t pid, uint32_t) { return pid == 0x20 ? 0 : 1; });
    rx(c, 0x7E8, {0x06,0x41,0x00,0xFF,0xFF,0xFF,0xFE}, 5000); // the ECU no longer announces PID 20
    const size_t n = sent.size();
    simulate(c, 5001, 40000, [](uint8_t pid, uint32_t) { return pid == 0x20 ? 0 : 1; });
    CHECK(countSent(0x20, n) == 0); CHECK(countSent(0x0C, n) > 300);
}
static void negative_mask_reply_does_not_block() {
    for (uint8_t mask : {0x00, 0x20, 0x40, 0x60}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); float v;
        simulate(c, 0, 60000, [mask](uint8_t pid, uint32_t) { return pid == mask ? 2 : 1; });
        CHECK(c.value(ObdSignal::Rpm, 60000, v)); CHECK(c.value(ObdSignal::Speed, 60000, v));
        CHECK(countSent(mask) >= 2 && countSent(mask) <= 9);
        if (mask == 0x00) CHECK(countSent(0x05) == 0);       // no mask: only RPM and road speed
    }
    // A negative reply to a value is not blamed on the mask.
    reset(); ObdClient c; c.begin(fakeSend, 0);
    simulate(c, 0, 5000, [](uint8_t pid, uint32_t) { return pid == 0x0D ? 2 : 1; });
    rx(c, 0x7E8, {0x03,0x7F,0x01,0x12}, 5000);
    CHECK(countSent(0x60) == 1); CHECK(countSent(0x63) > 0);
    // After PID 00 is refused and silence follows, the search returns to PID 00.
    reset(); ObdClient d; d.begin(fakeSend, 0);
    simulate(d, 0, 4000, [](uint8_t, uint32_t) { return 2; });
    simulate(d, 4000, 8000, [](uint8_t, uint32_t) { return 0; });
    const size_t n = sent.size();
    simulate(d, 8000, 20000, [](uint8_t, uint32_t) { return 0; });
    CHECK(sent.size() > n); CHECK(countSent(0x00, n) == static_cast<int>(sent.size() - n));
    CHECK(!d.isOnline(20000));
}
static void one_byte_pids_do_not_read_past_the_frame() {
#ifdef _WIN32
    // The frame ends exactly at the boundary of an inaccessible page.
    uint8_t *page = static_cast<uint8_t *>(VirtualAlloc(nullptr, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    DWORD old; VirtualProtect(page + 4096, 4096, PAGE_NOACCESS, &old);
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS *) -> LONG {
        printf("FAIL one_byte_pids_do_not_read_past_the_frame: read past the end of the frame\n");
        fflush(stdout); ExitProcess(1);
    });
    ObdClient c; c.begin(fakeSend, 0); float v;
    const uint8_t obd[4] = {0x03,0x41,0x0D,0x32}; memcpy(page + 4096 - 4, obd, 4);
    c.onFrame(0x7E8, false, page + 4096 - 4, 4, 1);
    CHECK(c.value(ObdSignal::Speed, 1, v) && v == 50);
    const uint8_t uds[5] = {0x04,0x62,0xF4,0x05,0x82}; memcpy(page + 4096 - 5, uds, 5);
    c.onFrame(0x7E8, false, page + 4096 - 5, 5, 2);
    CHECK(c.value(ObdSignal::CoolantTemp, 2, v) && v == 90);
    SetUnhandledExceptionFilter(nullptr); VirtualFree(page, 0, MEM_RELEASE);
#endif
}
static void reader_clock_slightly_behind_is_fresh() {
    // The LVGL task reads millis(), then loop() receives a newer frame.
    for (uint32_t at : {1100u, 5u, 0u, 0x80000005u}) {
        reset(); ObdClient c; c.begin(fakeSend, at); float v;
        rx(c, 0x7E8, {0x04,0x41,0x0C,0x0C,0x0A}, at); rx(c, 0x700, {0x02,0x3E,0x80}, at);
        for (uint32_t behind : {0u, 1u, 20u, 200u}) {
            CHECK(c.isOnline(at - behind)); CHECK(c.value(ObdSignal::Rpm, at - behind, v));
            CHECK(c.otherTesterActive(at - behind));
        }
        CHECK(c.isOnline(at + 2999)); CHECK(!c.isOnline(at + 3000));
        CHECK(c.value(ObdSignal::Rpm, at + 2999, v)); CHECK(!c.value(ObdSignal::Rpm, at + 3000, v));
        CHECK(c.otherTesterActive(at + 4999)); CHECK(!c.otherTesterActive(at + 5000));
        // A silence of 25-49 days must not look like a fresh value.
        for (uint32_t age : {0x7FFFFFFFu, 0x8000000Au, 0xC0000000u}) {
            CHECK(!c.isOnline(at + age)); CHECK(!c.otherTesterActive(at + age));
        }
    }
}
static uint32_t clockMs = 0;
static std::vector<uint32_t> attempts;
static bool refuseEverySecond(uint32_t id, const uint8_t *data, uint8_t length) {
    attempts.push_back(clockMs);
    return attempts.size() % 2 == 0 ? false : fakeSend(id, data, length);
}
static void refused_send_keeps_the_turn() {
    reset(); attempts.clear(); ObdClient c; c.begin(refuseEverySecond, 0); size_t seen = 0;
    for (clockMs = 0; clockMs < 60000; ++clockMs) { c.poll(clockMs); if (sent.size() > seen) { seen = sent.size(); answer(c, clockMs); } }
    const int rpm = countSent(0x0C), speed = countSent(0x0D);
    CHECK(rpm > 250); CHECK(rpm >= 2 * speed - 2 && rpm <= 2 * speed + 2);
    for (uint8_t pid : {0x01, 0x04, 0x05, 0x0B, 0x0F, 0x33, 0x42, 0x5C}) CHECK(countSent(pid) > 10);
    for (size_t i = 1; i < attempts.size(); ++i) CHECK(attempts[i] - attempts[i - 1] >= 50);
}
static ObdClient *syncClient = nullptr;
static bool replyInsideSend(uint32_t id, const uint8_t *data, uint8_t length) {
    fakeSend(id, data, length); answer(*syncClient, clockMs); return true;
}
static void reply_delivered_inside_send_is_accepted() {
    reset(); ObdClient c; syncClient = &c; c.begin(replyInsideSend, 0);
    for (clockMs = 0; clockMs < 6000; ++clockMs) c.poll(clockMs);
    CHECK(sent.size() >= 95);                  // without waiting for the 250 ms timeout
    CHECK(countSent(0x00) == 1); CHECK(countSent(0x5C) > 0);
}
// ---------------------------------------------------------------- V12: DPF, EGT
static std::vector<std::string> logLines;
static void fakeLog(const char *line) { logLines.push_back(line); }
static int countLogged(const char *part) {
    int n = 0; for (auto &l : logLines) n += l.find(part) != std::string::npos; return n;
}
static bool sessionAllowed = false;
static bool modulesAllowed = false; // V13.9: only in the tests that turn the module reads on
// List written independently of the client. Any other frame transmitted is an error.
static bool allowedFrame(const Sent &s) {
    static const uint8_t pids[] = {0x00,0x20,0x40,0x60,0x0C,0x0D,0x04,0x0B,0x05,0x0F,0x5C,0x33,0x42,0x62,0x63,0x01,0x78,0x7A,0x7C,
                                   0x80,0x10,0x23,0x46,0x49,0x69,0x77,0x8B, // V12.8
                                   0x34,0x4F, // V12.9
                                   0x4C,0x11,0x35,0x1F,0x31,0x30,0x21,0x67, // V13.3, the study values
                                   0x24}; // V13.7, lambda where there is no 01 34
    static const uint16_t dids[] = {0x2609,0x208B,0x114F,0x1ABE,0x208C,0x114E,0x406C,0x178C,0x1ABA,0x208D,0x1156,0x1AC8,0x11B2,0x10F9,0x11BE,0x14F5};
    if (s.length != 8) return false;
    // V13.9: exactly these six frames, each to its own address.
    struct Module { uint32_t id; uint8_t frame[8]; };
    static const Module modules[] = {{0x7DF, {0x02,0x09,0x02,0,0,0,0,0}}, {0x7E0, {0x03,0x22,0xF1,0xAD,0x55,0x55,0x55,0x55}},
        {0x714, {0x03,0x22,0x20,0x2F,0x55,0x55,0x55,0x55}}, {0x7E1, {0x03,0x22,0x38,0x16,0x55,0x55,0x55,0x55}},
        {0x7E1, {0x03,0x22,0x10,0x2B,0x55,0x55,0x55,0x55}}, {0x7E1, {0x03,0x22,0x10,0x2C,0x55,0x55,0x55,0x55}}};
    for (const Module &m : modules) if (s.id == m.id && !memcmp(m.frame, s.data, 8)) return modulesAllowed;
    if (s.id == 0x7DF) {
        for (uint8_t p : pids) { const uint8_t w[8] = {2,1,p,0,0,0,0,0}; if (!memcmp(w, s.data, 8)) return true; }
        return false;
    }
    if (s.id != 0x7E0) return false;
    const uint8_t fc[8] = {0x30,0,0,0x55,0x55,0x55,0x55,0x55};
    if (!memcmp(fc, s.data, 8)) return true;
    // The extended session: exactly these three frames, only in the tests that turn it on.
    const uint8_t session[3][8] = {{0x02,0x10,0x03,0x55,0x55,0x55,0x55,0x55}, {0x02,0x3E,0x80,0x55,0x55,0x55,0x55,0x55},
                                   {0x02,0x10,0x01,0x55,0x55,0x55,0x55,0x55}};
    for (auto &w : session) if (!memcmp(w, s.data, 8)) return sessionAllowed;
    for (uint16_t d : dids) {
        const uint8_t w[8] = {3,0x22,static_cast<uint8_t>(d >> 8),static_cast<uint8_t>(d & 0xFF),0x55,0x55,0x55,0x55};
        if (!memcmp(w, s.data, 8)) return true;
    }
    return false;
}
// Key of a request: 0x01PP for Mode 01, 0x10000 + DID for 22, 0x30 for flow control.
static constexpr uint32_t FC = 0x30, OPEN = 0x1003, KEEP = 0x3E80, CLOSE = 0x1001, VIN = 0x0902;
static uint32_t did(uint16_t d) { return 0x10000u | d; }
// V13.9: a read from another computer: 0x7140000 + DID for the cluster, 0x7E10000 + DID for the gearbox.
static uint32_t at(uint32_t id, uint16_t d) { return (id << 16) | d; }
static uint32_t keyOf(const Sent &s) {
    if (s.id != 0x7DF && s.id != 0x7E0) return at(s.id, static_cast<uint16_t>((s.data[2] << 8) | s.data[3]));
    if (s.id == 0x7DF && s.data[1] == 0x09) return VIN;
    if (s.id == 0x7DF) return 0x0100u | s.data[2];
    if (s.data[0] == 0x02) return static_cast<uint32_t>((s.data[1] << 8) | s.data[2]);
    return s.data[0] == 0x30 ? FC : did(static_cast<uint16_t>((s.data[2] << 8) | s.data[3]));
}
static int countKey(uint32_t key, size_t from = 0) {
    int n = 0; for (size_t i = from; i < sent.size(); ++i) n += keyOf(sent[i]) == key; return n;
}
static int countService22(size_t from = 0) {
    int n = 0; for (size_t i = from; i < sent.size(); ++i) n += keyOf(sent[i]) >= 0x10000u && sent[i].id == 0x7E0; return n;
}
static int countTo(uint32_t id, size_t from = 0) {
    int n = 0; for (size_t i = from; i < sent.size(); ++i) n += sent[i].id == id; return n;
}

// Simulated ECU for V12. The reply to each key can be changed during the test.
struct Ecu {
    struct Reply { int kind = 1; std::vector<uint8_t> data; uint8_t nrc = 0; }; // 0 silent, 1 data, 2 NRC
    struct Due { uint32_t at; std::vector<uint8_t> frame; uint32_t from = 0x7E8; };
    bool gearbox = false;           // V13.9: a second computer answers the functional requests from 7E9
    uint32_t otherLatency = 10;     // of the cluster and of the gearbox
    std::map<uint32_t, Reply> replies;
    std::vector<Due> due;
    std::vector<uint8_t> tail;      // the rest of a long reply, sent after flow control
    std::vector<uint32_t> sentAt;   // parallel to sent[]
    size_t seen = 0;
    uint32_t latency = 10, step = 1;
    bool alive = true;
    // The session: a 5 s S3, restarted by any request; without it, the DIDs in needs are refused.
    bool extended = false;
    uint32_t requestMs = 0, refuseMs = 0;
    std::map<uint32_t, uint8_t> needs;
    int mode01InSession = 1; // 0 silent, 1 normal, 2 refuses with 7F 01 7F
    bool mode01EndsSession = false;

    Ecu() {
        data(0x0178, {0x0F,0x0D,0x48,0x0B,0xB8,0x0C,0x1C,0x0B,0xB8}); // 300 260 270 260 C
        data(0x017C, {0x03,0x0D,0x48,0x0C,0x1C,0,0,0,0});             // 300 270 C
        data(0x017A, {0x01,0x00,0x7B,0,0,0,0});                       // 12.3 hPa
        data(did(0x2609), {0x04,0xD2}); data(did(0x1ABE), {0xFE,0x0C}); data(did(0x406C), {0x0B,0xB8});
        data(did(0x1ABA), {0x09,0xC4}); data(did(0x1AC8), {0x00}); data(did(0x14F5), {0x00,0x1A});
    }
    void data(uint32_t key, std::vector<uint8_t> d) { Reply r; r.data = d; replies[key] = r; }
    void nrc(uint32_t key, uint8_t code) { Reply r; r.kind = 2; r.nrc = code; replies[key] = r; }
    void silent(uint32_t key) { Reply r; r.kind = 0; replies[key] = r; }
    void request(const Sent &s, uint32_t t) {
        const uint32_t key = keyOf(s);
        if (s.id != 0x7DF && s.id != 0x7E0) { // the cluster or the gearbox: silent unless the test gives it an answer
            const uint32_t from = s.id + 0x6A == 0x77E ? 0x77E : s.id + 8;
            auto found = replies.find(key);
            if (found == replies.end() || found->second.kind == 0) return;
            if (found->second.kind == 2) { due.push_back({t + otherLatency, {0x03,0x7F,0x22,found->second.nrc}, from}); return; }
            std::vector<uint8_t> f{static_cast<uint8_t>(3 + found->second.data.size()), 0x62, s.data[2], s.data[3]};
            f.insert(f.end(), found->second.data.begin(), found->second.data.end());
            if (found->second.data.size() > 4) f = {0x10, static_cast<uint8_t>(3 + found->second.data.size()), 0x62, s.data[2], s.data[3], 1, 2, 3};
            due.push_back({t + otherLatency, f, from}); return;
        }
        if (gearbox && s.id == 0x7DF && key == 0x0100) due.push_back({t + latency + 2, {0x06,0x41,0x00,0x98,0x18,0x00,0x01}, 0x7E9});
        if (extended && t - requestMs >= 5000) extended = false;
        requestMs = t;
        if (key == KEEP) return;
        if (key == OPEN || key == CLOSE) {
            auto found = replies.find(key);
            if (found != replies.end() && found->second.kind == 2) { due.push_back({t + latency, {0x03,0x7F,0x10,found->second.nrc}}); return; }
            extended = key == OPEN;
            if (found != replies.end() && found->second.kind == 0) return;
            due.push_back({t + latency, {0x06,0x50,static_cast<uint8_t>(key & 0xFF),0x00,0x32,0x01,0xF4}});
            return;
        }
        if (key == FC) {
            uint8_t seq = 0x21;
            for (size_t i = 0; i < tail.size(); i += 7, ++seq) {
                std::vector<uint8_t> f{seq};
                for (size_t k = i; k < i + 7 && k < tail.size(); ++k) f.push_back(tail[k]);
                due.push_back({t + latency, f});
            }
            tail.clear(); return;
        }
        const uint8_t service = key >= 0x10000u ? 0x22 : key == VIN ? 0x09 : 0x01;
        std::vector<uint8_t> body;
        if (service == 0x01 && extended) {
            if (mode01EndsSession) extended = false;
            else if (mode01InSession == 0) return;
            else if (mode01InSession == 2) { due.push_back({t + latency, {0x03,0x7F,0x01,0x7F}}); return; }
        }
        if (!extended && needs.count(key)) { due.push_back({t + latency, {0x03,0x7F,0x22,needs[key]}}); return; }
        auto it = replies.find(key);
        if (it != replies.end()) {
            if (it->second.kind == 0) return;
            if (it->second.kind == 2) { due.push_back({t + latency, {0x03,0x7F,service,it->second.nrc}}); return; }
            body = it->second.data;
        } else if (service == 0x22) { due.push_back({t + latency, {0x03,0x7F,0x22,0x31}}); return; }
        else if (service == 0x09) return; // an ECU that does not know the request
        else if (s.data[2] % 0x20 == 0) body = {0xFF,0xFF,0xFF,0xFF};
        else body = {0x64,0x64,0x64,0x64};
        std::vector<uint8_t> p{static_cast<uint8_t>(service | 0x40)};
        if (service == 0x22) p.push_back(s.data[2]);
        p.push_back(static_cast<uint8_t>(key & 0xFF));
        if (service == 0x09) p.push_back(0x01); // one item follows
        p.insert(p.end(), body.begin(), body.end());
        if (p.size() <= 7) { p.insert(p.begin(), static_cast<uint8_t>(p.size())); due.push_back({t + latency, p}); return; }
        std::vector<uint8_t> f{0x10, static_cast<uint8_t>(p.size())};
        f.insert(f.end(), p.begin(), p.begin() + 6);
        tail.assign(p.begin() + 6, p.end());
        due.push_back({t + latency, f});
    }
    void collect(uint32_t t) {
        while (seen < sent.size()) {
            if (!allowedFrame(sent[seen])) {
                ++failures; printf("FAIL forbidden frame: %03X %02X %02X %02X %02X\n", static_cast<unsigned>(sent[seen].id),
                                   sent[seen].data[0], sent[seen].data[1], sent[seen].data[2], sent[seen].data[3]);
            }
            sentAt.push_back(t); request(sent[seen], t); ++seen;
        }
    }
    template <typename Each>
    void run(ObdClient &c, uint32_t from, uint32_t to, Each each) {
        for (uint32_t t = from; t < to; t += step) {
            for (size_t i = 0; i < due.size();) {
                if (t < due[i].at) { ++i; continue; }
                const std::vector<uint8_t> f = due[i].frame;
                const uint32_t from = due[i].from;
                due.erase(due.begin() + static_cast<std::ptrdiff_t>(i));
                if (alive) rx(c, from, f, t);
                collect(t);
            }
            c.poll(t); collect(t);
            each(t);
        }
    }
    void run(ObdClient &c, uint32_t from, uint32_t to) { run(c, from, to, [](uint32_t) {}); }
};
static ObdState stateOf(const ObdClient &c, ObdSignal s, uint32_t t) { return c.reading(s, t).state; }
static bool from(const ObdClient &c, ObdSignal s, const char *name) { return !strcmp(c.source(s), name); }
static bool shows(const ObdClient &c, ObdSignal s, uint32_t t, double expected) {
    float v = -9999; const ObdReading r = c.reading(s, t);
    return c.value(s, t, v) && r.state == ObdState::Value && r.value == v && std::fabs(v - expected) < 0.011;
}

static void reading_of_mode01_signals() {
    reset(); ObdClient c; c.begin(fakeSend, 0);
    CHECK(stateOf(c, ObdSignal::Rpm, 5) == ObdState::Waiting); CHECK(from(c, ObdSignal::Rpm, "-"));
    rx(c, 0x7E8, {0x04,0x41,0x0C,0x0C,0x0A}, 10);
    CHECK(shows(c, ObdSignal::Rpm, 10, 770.5)); CHECK(c.reading(ObdSignal::Rpm, 10).standard); CHECK(from(c, ObdSignal::Rpm, "01 0C"));
    for (ObdSignal s : {ObdSignal::AshVolume, ObdSignal::DpfPressureOffset}) {
        CHECK(stateOf(c, s, 10) == ObdState::NoIdentifier); CHECK(from(c, s, "-")); CHECK(!c.reading(s, 10).standard);
    }
}
static void decodes_every_did_passively() {
    struct Row { uint16_t id; std::vector<uint8_t> d; ObdSignal s; double v; const char *name; };
    const std::vector<Row> rows = {
        {0x2609, {0x04,0xD2}, ObdSignal::SootCalculated, 12.34, "22 2609"}, {0x2609, {0xFE,0x0C}, ObdSignal::SootCalculated, -5.00, "22 2609"},
        {0x208B, {0x04,0xD2}, ObdSignal::SootCalculated, 12.34, "22 208B"}, {0x114F, {0x04,0xD2}, ObdSignal::SootCalculated, 12.34, "22 114F"},
        {0x1ABE, {0xFE,0x0C}, ObdSignal::SootMeasured, -5.00, "22 1ABE"}, {0x208C, {0xFE,0x0C}, ObdSignal::SootMeasured, -5.00, "22 208C"},
        {0x114E, {0xFE,0x0C}, ObdSignal::SootMeasured, -5.00, "22 114E"},
        {0x406C, {0x13,0x88}, ObdSignal::AshMass, 50.00, "22 406C"}, {0x178C, {0x01,0xF4}, ObdSignal::AshMass, 50.0, "22 178C"},
        {0x1ABA, {0x09,0xC4}, ObdSignal::DpfDistance, 250.0, "22 1ABA"}, {0x208D, {0x09,0xC4}, ObdSignal::DpfDistance, 250.0, "22 208D"},
        {0x1156, {0x00,0x03,0xD0,0x90}, ObdSignal::DpfDistance, 250.0, "22 1156"}, {0x1AC8, {0x07}, ObdSignal::RegenLock, 7, "22 1AC8"},
        {0x11B2, {0x16,0xC7}, ObdSignal::Egt3, 310.0, "22 11B2"}, {0x10F9, {0x16,0xC7}, ObdSignal::Egt4, 310.0, "22 10F9"},
        {0x11B2, {0x00,0x1F}, ObdSignal::Egt3, -270.0, "22 11B2"}, // faulty circuit: must reach the screen
        {0x10F9, {0x2E,0xFF}, ObdSignal::Egt4, 930.0, "22 10F9"},
    };
    for (auto &r : rows) {
        reset(); ObdClient c; c.begin(fakeSend, 0);
        std::vector<uint8_t> f{static_cast<uint8_t>(3 + r.d.size()), 0x62, static_cast<uint8_t>(r.id >> 8), static_cast<uint8_t>(r.id & 0xFF)};
        f.insert(f.end(), r.d.begin(), r.d.end()); rx(c, 0x7E8, f, 100);
        CHECK(shows(c, r.s, 100, r.v)); CHECK(from(c, r.s, r.name)); CHECK(!c.reading(r.s, 100).standard); CHECK(c.isOnline(100));
        for (uint32_t t = 1000; t <= 15100; t += 1000) rx(c, 0x7E8, {0x03,0x41,0x05,0x82}, t); // ECU present
        CHECK(shows(c, r.s, 15099, r.v)); CHECK(stateOf(c, r.s, 15100) == ObdState::Waiting); CHECK(from(c, r.s, r.name));
    }
}
static void rejects_wrong_layout_and_implausible_passively() {
    reset(); ObdClient c; c.begin(fakeSend, 0);
    rx(c, 0x7E8, {0x06,0x62,0x26,0x09,0,0x04,0xD2}, 1);   // 3 bytes instead of 2
    rx(c, 0x7E8, {0x04,0x62,0x20,0x8B,0x04}, 1);          // 1 byte
    rx(c, 0x7E8, {0x05,0x62,0x11,0x4F,0xFF,0xFF}, 1);     // 655.35 g
    rx(c, 0x7E8, {0x05,0x62,0x14,0xF5,0x00,0x1A}, 1);     // unknown scale
    rx(c, 0x7E8, {0x05,0x62,0x12,0x34,0x00,0x1A}, 1);     // unknown DID
    for (int i = static_cast<int>(ObdSignal::SootCalculated); i < static_cast<int>(ObdSignal::Count); ++i) {
        float v; CHECK(!c.value(static_cast<ObdSignal>(i), 1, v)); CHECK(from(c, static_cast<ObdSignal>(i), "-"));
    }
}
static void pid78_example_from_documentation() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Egt);
    e.data(0x0178, {0x0D,0x0D,0x48,0x00,0x00,0x0C,0x1C,0x0B,0xB8}); e.nrc(0x017C, 0x12);
    e.run(c, 0, 4000);
    CHECK(shows(c, ObdSignal::Egt1, 4000, 300)); CHECK(shows(c, ObdSignal::Egt3, 4000, 270)); CHECK(shows(c, ObdSignal::Egt4, 4000, 260));
    CHECK(from(c, ObdSignal::Egt1, "01 78")); CHECK(from(c, ObdSignal::Egt4, "01 78")); CHECK(c.reading(ObdSignal::Egt3, 4000).standard);
    CHECK(countKey(0x017C) == 1); CHECK(countKey(0x0178) > 10); CHECK(std::abs(countKey(FC) - countKey(0x0178)) <= 1);
    CHECK(countService22() == 0);
}
static void dpf_page_uses_first_candidates() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.run(c, 0, 8000);
    const uint32_t t = 8000;
    CHECK(shows(c, ObdSignal::SootCalculated, t, 12.34)); CHECK(shows(c, ObdSignal::SootMeasured, t, -5));
    CHECK(shows(c, ObdSignal::AshMass, t, 30)); CHECK(shows(c, ObdSignal::DpfPressure, t, 12.3));
    CHECK(shows(c, ObdSignal::DpfDistance, t, 250)); CHECK(shows(c, ObdSignal::RegenLock, t, 0));
    CHECK(shows(c, ObdSignal::Egt1, t, 300)); CHECK(shows(c, ObdSignal::Egt3, t, 300)); CHECK(shows(c, ObdSignal::Egt4, t, 270));
    CHECK(from(c, ObdSignal::DpfPressure, "01 7A")); CHECK(from(c, ObdSignal::Egt3, "01 7C"));
    CHECK(c.reading(ObdSignal::DpfPressure, t).standard); CHECK(!c.reading(ObdSignal::AshMass, t).standard);
    CHECK(countKey(did(0x208B)) == 0); CHECK(countKey(did(0x178C)) == 0); CHECK(countKey(did(0x11B2)) == 0);
    // V12.5: asked once per round while the DPF page is open, logged once.
    CHECK(countKey(did(0x14F5)) > 3 && countKey(did(0x14F5)) <= countKey(did(0x2609)) + 1);
    CHECK(countLogged("UDS: 22 14F5 ->") <= 1);
    // V12.6: the raw value is available apart from the signals, for 15 s at most.
    int16_t raw = 0; uint32_t at = 0;
    CHECK(c.rawPressure(t, raw, at) && raw == 0x1A && at <= t && t - at < 3000);
    CHECK(!c.rawPressure(at + ObdClient::RAW_TIMEOUT_MS, raw, at));
    { ObdClient fresh; fresh.begin(fakeSend, 0); CHECK(!fresh.rawPressure(1, raw, at)); }
    // A single request per round, even if one reply feeds several signals.
    CHECK(countKey(did(0x2609)) > 5);
    CHECK(std::abs(countKey(0x0178) - countKey(did(0x2609))) <= 1); CHECK(std::abs(countKey(0x017C) - countKey(did(0x2609))) <= 1);
}
static void egt_page_asks_only_temperatures() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Egt); e.run(c, 0, 8000);
    CHECK(shows(c, ObdSignal::Egt1, 8000, 300)); CHECK(countService22() == 0); CHECK(countKey(0x017A) == 0);
    CHECK(countKey(0x0178) > 10 && countKey(0x017C) > 10);
}
static void no_focus_means_v11_requests_only() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.run(c, 0, 30000);
    CHECK(countService22() == 0); CHECK(countKey(FC) == 0); CHECK(countKey(0x0178) + countKey(0x017A) + countKey(0x017C) == 0);
    c.setFocus(ObdFocus::Dpf); e.run(c, 30000, 33000); CHECK(countService22() > 5);
    c.setFocus(ObdFocus::None); e.run(c, 33000, 33100);
    const size_t n = sent.size(); e.run(c, 33100, 60000);
    CHECK(countService22(n) == 0); CHECK(countKey(FC, n) == 0); CHECK(countKey(0x010C, n) > 200);
}
static void no_uds_while_offline() {
    reset(); ObdClient c; c.begin(fakeSend, 0); c.setFocus(ObdFocus::Dpf);
    for (uint32_t t = 0; t < 30000; ++t) c.poll(t);
    CHECK(!sent.empty()); for (auto &s : sent) CHECK(keyOf(s) == 0x0100u);
}
static void pressure_is_signed_and_support_bits_matter() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf);
    e.data(0x017A, {0x01,0xFF,0xE2,0,0,0,0});                           // -3.0 hPa
    e.data(0x0178, {0x02,0x0D,0x48,0x0B,0xB8,0x0C,0x1C,0x0B,0xB8});     // only sensor 2
    e.data(0x017C, {0x01,0x0D,0x48,0x0C,0x1C,0,0,0,0});                 // only the inlet
    e.data(did(0x10F9), {0x16,0xC7});
    e.run(c, 0, 10000);
    CHECK(shows(c, ObdSignal::DpfPressure, 10000, -3.0)); CHECK(stateOf(c, ObdSignal::Egt1, 10000) == ObdState::Unsupported);
    CHECK(shows(c, ObdSignal::Egt3, 10000, 300)); CHECK(shows(c, ObdSignal::Egt4, 10000, 310)); CHECK(from(c, ObdSignal::Egt4, "22 10F9"));
}
// Seen on the car: after the engine stops, 22 10F9 stays at raw 0AAB, exactly 0.0 C.
static void egt4_default_is_no_value_with_the_engine_stopped() {
    const std::vector<uint8_t> def = {0x05,0x62,0x10,0xF9,0x0A,0xAB}, close = {0x05,0x62,0x10,0xF9,0x0A,0xAC}, run = {0x04,0x41,0x0C,0x0C,0x80}, stop = {0x04,0x41,0x0C,0,0};
    reset(); ObdClient c; c.begin(fakeSend, 0); float v;
    const auto has = [&](uint32_t t) { return c.value(ObdSignal::Egt4, t, v); };
    rx(c, 0x7E8, def, 100); CHECK(has(101) && std::fabs(v) < 0.01f);              // rpm not known: a value
    rx(c, 0x7E8, run, 200); CHECK(!c.zeroRpm(201) && has(201));            // running: a value
    rx(c, 0x7E8, stop, 300); CHECK(c.zeroRpm(301) && !has(301));           // received before the stop
    CHECK(c.reading(ObdSignal::Egt4, 301).state != ObdState::Value);
    rx(c, 0x7E8, def, 400); rx(c, 0x7E8, run, 500); CHECK(!has(501));            // received while stopped: not shown after the start
    rx(c, 0x7E8, def, 600); CHECK(has(601) && std::fabs(v) < 0.01f);             // a new one with the engine running
    rx(c, 0x7E8, stop, 700); rx(c, 0x7E8, close, 800); CHECK(has(801) && v > 0.05f); // only the exact default
    rx(c, 0x7E8, {0x05,0x62,0x11,0xB2,0x0A,0xAB}, 900); CHECK(c.value(ObdSignal::Egt3, 901, v)); // only 10F9
    rx(c, 0x7E8, def, 1000); CHECK(!has(1001)); rx(c, 0x7E8, {0x03,0x41,0x05,0x82}, 3900); CHECK(!has(3901) && !c.zeroRpm(3901)); // rpm too old
}
static void unadvertised_pids_are_never_asked() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf);
    e.data(0x0160, {0xFF,0xFF,0xFE,0x00});                              // without 78..80
    e.data(did(0x11B2), {0x16,0xC7}); e.data(did(0x10F9), {0x16,0xC7});
    e.run(c, 0, 10000);
    CHECK(countKey(0x0178) + countKey(0x017A) + countKey(0x017C) == 0);
    CHECK(stateOf(c, ObdSignal::Egt1, 10000) == ObdState::Unsupported); CHECK(stateOf(c, ObdSignal::DpfPressure, 10000) == ObdState::Unsupported);
    CHECK(shows(c, ObdSignal::Egt3, 10000, 310)); CHECK(shows(c, ObdSignal::Egt4, 10000, 310));
}
static void late_mask_still_enables_standard_sources() {
    // While mask 60 may still arrive, we do not move on to the DID and do not declare the PIDs as not offered.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.silent(0x0160); e.data(did(0x11B2), {0x16,0xC7});
    e.run(c, 0, 8000);
    CHECK(stateOf(c, ObdSignal::DpfPressure, 8000) == ObdState::Waiting); CHECK(countKey(did(0x11B2)) == 0);
    e.data(0x0160, {0xFF,0xFF,0xFF,0xFF}); e.run(c, 8000, 25000);
    CHECK(shows(c, ObdSignal::DpfPressure, 25000, 12.3)); CHECK(from(c, ObdSignal::Egt3, "01 7C"));
    // If the mask does not come, the DIDs are tried anyway; if it comes later, the PIDs become available.
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu f; d.setFocus(ObdFocus::Dpf); f.silent(0x0160); f.data(did(0x11B2), {0x16,0xC7});
    f.run(d, 0, 60000);
    CHECK(shows(d, ObdSignal::Egt3, 60000, 310)); CHECK(stateOf(d, ObdSignal::DpfPressure, 60000) == ObdState::NoReply);
    CHECK(countKey(0x0178) == 0);
    f.data(0x0160, {0xFF,0xFF,0xFF,0xFF}); f.run(d, 60000, 80000); CHECK(shows(d, ObdSignal::DpfPressure, 80000, 12.3));
}
static void refused_candidates_are_tried_in_order() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf);
    e.nrc(did(0x2609), 0x31); e.nrc(did(0x208B), 0x12); e.data(did(0x114F), {0x04,0xD2});
    e.nrc(did(0x1ABE), 0x13); e.data(did(0x208C), {0xFF,0xFF,0xFF}); e.data(did(0x114E), {0x80,0x00}); // format, then -327 g
    e.nrc(did(0x406C), 0x7F); e.nrc(did(0x178C), 0x31);
    e.silent(did(0x1ABA)); e.silent(did(0x208D)); e.silent(did(0x1156));
    e.nrc(did(0x1AC8), 0x33);
    e.run(c, 0, 20000);
    const uint32_t t = 20000;
    CHECK(shows(c, ObdSignal::SootCalculated, t, 12.34)); CHECK(from(c, ObdSignal::SootCalculated, "22 114F"));
    CHECK(countKey(did(0x2609)) == 1 && countKey(did(0x208B)) == 1);
    CHECK(stateOf(c, ObdSignal::SootMeasured, t) == ObdState::NoReply); // the last source replies, but with implausible values
    CHECK(countKey(did(0x1ABE)) == 1 && countKey(did(0x208C)) == 1 && countKey(did(0x114E)) >= 3);
    CHECK(stateOf(c, ObdSignal::AshMass, t) == ObdState::NeedsSession); CHECK(stateOf(c, ObdSignal::RegenLock, t) == ObdState::NeedsSession);
    CHECK(stateOf(c, ObdSignal::DpfDistance, t) == ObdState::NoReply);
    CHECK(countKey(did(0x1ABA)) == 2 && countKey(did(0x208D)) == 2 && countKey(did(0x1156)) == 2);
    // Nothing new before 10 minutes; after that, one more round.
    const size_t n = sent.size(); e.run(c, t, 590000);
    CHECK(countKey(did(0x1ABE), n) == 0 && countKey(did(0x406C), n) == 0 && countKey(did(0x1ABA), n) == 0);
    e.data(did(0x406C), {0x0B,0xB8}); e.run(c, 590000, 640000);
    CHECK(shows(c, ObdSignal::AshMass, 640000, 30)); CHECK(countKey(did(0x1ABE), n) == 1);
}
static void exhausted_sources_are_asked_again_after_ecu_returns() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.nrc(did(0x1AC8), 0x31);
    e.run(c, 0, 10000); CHECK(stateOf(c, ObdSignal::RegenLock, 10000) == ObdState::Unsupported);
    e.alive = false; e.run(c, 10000, 20000); CHECK(!c.isOnline(20000)); CHECK(stateOf(c, ObdSignal::RegenLock, 20000) == ObdState::Waiting);
    e.alive = true; e.data(did(0x1AC8), {0x03}); e.run(c, 20000, 30000);
    CHECK(shows(c, ObdSignal::RegenLock, 30000, 3)); CHECK(shows(c, ObdSignal::SootCalculated, 30000, 12.34));
}
static void busy_reply_is_retried_three_times() {
    for (uint8_t code : {0x21, 0x22}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf);
        e.nrc(did(0x2609), code); e.data(did(0x208B), {0x04,0xD2}); e.run(c, 0, 20000);
        CHECK(countKey(did(0x2609)) == 4); CHECK(from(c, ObdSignal::SootCalculated, "22 208B"));
    }
}
static void response_pending_waits_in_silence() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.nrc(did(0x2609), 0x78);
    uint32_t t = 0; for (; t < 10000 && countKey(did(0x2609)) == 0; ++t) e.run(c, t, t + 1);
    const size_t n = sent.size(); const uint32_t asked = t - 1;
    e.run(c, t, asked + 1400); CHECK(sent.size() == n);
    rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x03,0xE8}, asked + 1400);        // the final reply, after 1.4 s
    CHECK(shows(c, ObdSignal::SootCalculated, asked + 1400, 10)); e.run(c, asked + 1401, asked + 1500); CHECK(sent.size() > n);
    // An ECU that always replies 78 must not block the board endlessly.
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu f; d.setFocus(ObdFocus::Dpf);
    f.nrc(did(0x2609), 0x78); f.data(did(0x208B), {0x04,0xD2}); f.run(d, 0, 60000);
    CHECK(countKey(did(0x2609)) == 2); CHECK(shows(d, ObdSignal::SootCalculated, 60000, 12.34));
    for (size_t i = 0; i + 1 < sent.size(); ++i)
        if (keyOf(sent[i]) == did(0x2609)) CHECK(f.sentAt[i + 1] - f.sentAt[i] >= 1500 && f.sentAt[i + 1] - f.sentAt[i] < 1600);
}
static void answer_later_than_our_wait_keeps_the_source() {
    // The ECU asks for time and replies only after 2, 3 or 4.5 s, on every request. The
    // value stays on screen, the same source is requested rarely, and the other reads go on.
    for (uint32_t delay : {2000u, 3000u, 4500u}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.nrc(did(0x2609), 0x78); e.data(did(0x208B), {0x03,0xE8});
        int asked = 0, quick = 0, lost = 0, missing = 0; uint32_t last = 0, reply = 0; float v;
        for (uint32_t t = 0; t < 300000; ++t) {
            const size_t n = sent.size(); e.run(c, t, t + 1);
            if (sent.size() > n && keyOf(sent.back()) == did(0x2609)) {
                if (asked++ > 0 && t - last < 10000) ++quick;
                last = t; reply = t + delay;
            }
            if (reply != 0 && t == reply) { rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, t); reply = 0; }
            if (t < 10000) continue;
            lost += !c.isOnline(t) || !c.value(ObdSignal::Rpm, t, v) || !c.value(ObdSignal::Speed, t, v);
            missing += !c.value(ObdSignal::SootCalculated, t, v) || std::fabs(v - 12.34f) > 0.001f;
        }
        CHECK(asked >= 15); CHECK(quick == 0); CHECK(lost == 0); CHECK(missing == 0);
        CHECK(from(c, ObdSignal::SootCalculated, "22 2609"));
    }
}
static void long_answer_later_than_our_wait_gets_no_flow_control() {
    // The first frame of a long reply that arrives after 2-5 s no longer belongs to a pending request.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Egt); e.nrc(0x017C, 0x78); e.nrc(0x0178, 0x78);
    int lost = 0; uint32_t reply = 0; uint8_t pid = 0; float v;
    for (uint32_t t = 0; t < 120000; ++t) {
        const size_t n = sent.size(); e.run(c, t, t + 1);
        if (sent.size() > n && (keyOf(sent.back()) == 0x0178 || keyOf(sent.back()) == 0x017C)) { pid = sent.back().data[2]; reply = t + 3000; }
        if (reply != 0 && t == reply) { rx(c, 0x7E8, {0x10,0x0B,0x41,pid,0x03,0x0D,0x48,0x0C}, t); reply = 0; }
        if (t >= 10000) lost += !c.isOnline(t) || !c.value(ObdSignal::Rpm, t, v) || !c.value(ObdSignal::Speed, t, v);
    }
    CHECK(countKey(FC) == 0); CHECK(lost == 0); CHECK(countKey(0x0178) + countKey(0x017C) <= 6);
}
static void slow_parameter_never_hides_the_main_values() {
    // A single parameter postponed endlessly must not blank the engine or road
    // speed, nor make the screen switch to DEMO (3 s without the ECU), on any page.
    for (ObdFocus focus : {ObdFocus::None, ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car})
        for (uint32_t key : {uint32_t(0x0178), uint32_t(0x017A), uint32_t(0x017C), uint32_t(did(0x2609)), uint32_t(did(0x1AC8))})
            for (bool known : {false, true}) {
                reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(focus); c.setBackground(true);
                if (!known) e.nrc(key, 0x78);
                e.run(c, 0, 10000); e.nrc(key, 0x78); int lost = 0; float v;
                for (uint32_t t = 10000; t < 130000; t += 20) {
                    e.run(c, t, t + 20);
                    lost += !c.isOnline(t + 20) || !c.value(ObdSignal::Rpm, t + 20, v) || !c.value(ObdSignal::Speed, t + 20, v);
                }
                CHECK(lost == 0);
            }
}
static void negative_reply_belongs_to_pending_request_only() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf);
    e.silent(did(0x2609));                       // 7F 22 31 arrives while a Mode 01 request is pending
    bool done = false;
    for (uint32_t t = 0; t < 4000; ++t) {
        e.run(c, t, t + 1);
        if (!done && countKey(did(0x2609)) == 1 && keyOf(sent.back()) < 0x200) { rx(c, 0x7E8, {0x03,0x7F,0x22,0x31}, t); done = true; }
    }
    CHECK(done); CHECK(countKey(did(0x2609)) == 2);
}
static void accepted_source_is_kept_after_silence() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.data(did(0x208B), {0x00,0x64});
    e.run(c, 0, 5000); e.silent(did(0x2609)); e.silent(0x0178); e.run(c, 5000, 60000);
    CHECK(stateOf(c, ObdSignal::SootCalculated, 60000) == ObdState::Waiting); CHECK(from(c, ObdSignal::SootCalculated, "22 2609"));
    CHECK(countKey(did(0x208B)) == 0); CHECK(shows(c, ObdSignal::Egt3, 60000, 300));
    e.data(did(0x2609), {0x03,0xE8}); e.run(c, 60000, 70000); CHECK(shows(c, ObdSignal::SootCalculated, 70000, 10));
    e.data(did(0x2609), {0x7F,0xFF}); e.run(c, 70000, 73000);            // 327 g, briefly: not shown, but the source stays
    CHECK(from(c, ObdSignal::SootCalculated, "22 2609")); CHECK(countKey(did(0x208B)) == 0);
}
static void passive_choice_is_dropped_if_ecu_refuses_us() {
    // VCDS reads in an extended session; after it leaves, the ECU refuses us the same DID.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.run(c, 0, 400);
    for (uint32_t t = 400; t < 3000; t += 100) { rx(c, 0x7E0, {0x03,0x22,0x11,0x4F}, t); rx(c, 0x7E8, {0x05,0x62,0x11,0x4F,0x04,0xD3}, t + 10); }
    CHECK(shows(c, ObdSignal::SootCalculated, 2950, 12.35)); CHECK(from(c, ObdSignal::SootCalculated, "22 114F"));
    c.setFocus(ObdFocus::Dpf); e.run(c, 3000, 20000);
    CHECK(countKey(did(0x114F)) == 1); CHECK(shows(c, ObdSignal::SootCalculated, 20000, 12.34)); CHECK(from(c, ObdSignal::SootCalculated, "22 2609"));
}
static void foreign_long_reply_gets_no_flow_control() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.run(c, 0, 3000);
    const size_t n = sent.size(); float v;
    rx(c, 0x7E8, {0x10,0x0B,0x41,0x78,0x0D,0x0D,0x48,0x00}, 3000); rx(c, 0x7E8, {0x21,0x00,0x0C,0x1C,0x0B,0xB8}, 3001);
    rx(c, 0x7E8, {0x10,0x14,0x49,0x02,0x01,0x54,0x4D,0x42}, 3002); rx(c, 0x7E8, {0x10,0x10,0x62,0x26,0x09,0,0,0}, 3003);
    CHECK(sent.size() == n); CHECK(!c.value(ObdSignal::Egt1, 3003, v));
}
// Takes the client up to the first 78 request and returns the next moment; the test supplies the replies.
static uint32_t untilPid78(ObdClient &c, Ecu &e) {
    reset(); c.begin(fakeSend, 0); c.setFocus(ObdFocus::Egt); e.silent(0x0178); e.silent(0x017C);
    uint32_t t = 0; for (; t < 5000 && countKey(0x0178) == 0; ++t) e.run(c, t, t + 1);
    CHECK(countKey(0x0178) == 1); return t;
}
static void long_reply_is_aborted_cleanly() {
    const std::vector<uint8_t> first = {0x10,0x0B,0x41,0x78,0x0F,0x0D,0x48,0x0B}, next = {0x21,0xB8,0x0C,0x1C,0x0B,0xB8};
    float v;
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // correct sequence
      rx(c, 0x7E8, first, t); CHECK(countKey(FC) == 1); for (uint32_t k = 0; k < 240; ++k) c.poll(t + k);
      CHECK(!sent.empty() && keyOf(sent.back()) == FC);                     // no requests while receiving
      rx(c, 0x7E8, next, t + 240); CHECK(c.value(ObdSignal::Egt1, t + 240, v) && v == 300); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // wrong sequence
      rx(c, 0x7E8, first, t); auto bad = next; bad[0] = 0x22; rx(c, 0x7E8, bad, t + 1); rx(c, 0x7E8, next, t + 2);
      CHECK(!c.value(ObdSignal::Egt1, t + 2, v)); const size_t n = sent.size(); for (uint32_t k = 2; k < 100; ++k) c.poll(t + k); CHECK(sent.size() > n); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // a single frame in between
      rx(c, 0x7E8, first, t); rx(c, 0x7E8, {0x04,0x41,0x0C,0x10,0x00}, t + 1); CHECK(c.value(ObdSignal::Rpm, t + 1, v) && v == 1024);
      rx(c, 0x7E8, next, t + 2); CHECK(!c.value(ObdSignal::Egt1, t + 2, v)); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // a second First Frame
      rx(c, 0x7E8, first, t); rx(c, 0x7E8, first, t + 1); CHECK(countKey(FC) == 1); rx(c, 0x7E8, next, t + 2); CHECK(!c.value(ObdSignal::Egt1, t + 2, v)); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // VCDS appears in the middle
      rx(c, 0x7E8, first, t); rx(c, 0x7E0, {0x02,0x10,0x03}, t + 1); rx(c, 0x7E8, next, t + 2); CHECK(!c.value(ObdSignal::Egt1, t + 2, v));
      const size_t n = sent.size(); rx(c, 0x7E8, first, t + 3); for (uint32_t k = 3; k < 5000; ++k) c.poll(t + k); CHECK(sent.size() == n); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // 250 ms pause
      rx(c, 0x7E8, first, t); for (uint32_t k = 0; k <= 250; ++k) c.poll(t + k); CHECK(!sent.empty() && keyOf(sent.back()) != FC);
      rx(c, 0x7E8, next, t + 251); CHECK(!c.value(ObdSignal::Egt1, t + 251, v)); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // another PID, short frame, more than 20 bytes
      rx(c, 0x7E8, {0x10,0x0B,0x41,0x7C,0,0,0,0}, t); c.onFrame(0x7E8, false, first.data(), 7, t);
      rx(c, 0x7E8, {0x10,0x15,0x41,0x78,0,0,0,0}, t); CHECK(countKey(FC) == 0); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);              // the confirmation cannot be transmitted
      sendOk = false; rx(c, 0x7E8, first, t); sendOk = true; rx(c, 0x7E8, next, t + 1); CHECK(!c.value(ObdSignal::Egt1, t + 1, v)); }
}
static void short_frames_are_not_read_past_the_end() {
#ifdef _WIN32
    // Every length 0..8, at the boundary of an inaccessible page, with and without VCDS.
    uint8_t *page = static_cast<uint8_t *>(VirtualAlloc(nullptr, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    DWORD old; VirtualProtect(page + 4096, 4096, PAGE_NOACCESS, &old);
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS *) -> LONG {
        printf("FAIL short_frames_are_not_read_past_the_end: read past the end of the frame\n"); fflush(stdout); ExitProcess(1);
    });
    const uint8_t frames[][8] = {
        {0x10,0x0B,0x22,0x11,0x4F,0x11,0x4E,0x20}, {0x10,0x0B,0x62,0x11,0x4F,0x04,0xD2,0x11}, {0x10,0x0B,0x41,0x78,0x0F,0x0D,0x48,0x0B},
        {0x21,0xB8,0x0C,0x1C,0x0B,0xB8,0x55,0x55}, {0x03,0x22,0x26,0x09,0x55,0x55,0x55,0x55}, {0x07,0x22,0x26,0x09,0x11,0x4F,0x11,0x4E},
        {0x05,0x62,0x26,0x09,0x04,0xD2,0x55,0x55}, {0x07,0x62,0x11,0x56,0x00,0x03,0xD0,0x90}, {0x03,0x7F,0x22,0x31,0x55,0x55,0x55,0x55}, {0x03,0x62,0xF4,0x0C,0,0,0,0},
        {0x02,0x10,0x03,0x55,0x55,0x55,0x55,0x55}, {0x06,0x50,0x03,0x00,0x32,0x01,0xF4,0x55}, {0x03,0x7F,0x10,0x12,0x55,0x55,0x55,0x55}, {0x02,0x3E,0x80,0x55,0x55,0x55,0x55,0x55},
        {0x06,0x67,0x01,1,2,3,4,5}, {0x02,0x27,0x01,0x55,0x55,0x55,0x55,0x55}, {0x10,0x0C,0x2C,0x01,0xF2,0x00,0x11,0x4F}, {0x07,0x6C,0x01,0xF2,0x00,1,2,3},
    };
    for (uint32_t first : {0x7E8u, 0x7E0u}) for (auto &before : frames) for (auto &f : frames) for (uint8_t n = 0; n <= 8; ++n) for (uint32_t id : {0x7E0u, 0x7E8u}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); c.setLog(fakeLog); c.onFrame(first, false, before, 8, 1);
        memcpy(page + 4096 - n, f, n); c.onFrame(id, false, page + 4096 - n, n, 2);
    }
    SetUnhandledExceptionFilter(nullptr); VirtualFree(page, 0, MEM_RELEASE);
#endif
}
static ObdClient *nestedClient = nullptr;
static std::vector<uint8_t> nestedTail;
static bool nestedReply(uint32_t id, const uint8_t *data, uint8_t length) {
    fakeSend(id, data, length); const Sent s = sent.back();
    Ecu e; e.latency = 0; e.tail = nestedTail; e.request(s, clockMs); nestedTail = e.tail;
    for (auto &d : e.due) rx(*nestedClient, 0x7E8, d.frame, clockMs);
    return true;
}
static void long_reply_delivered_inside_send_is_accepted() {
    reset(); nestedTail.clear(); ObdClient c; nestedClient = &c; c.begin(nestedReply, 0); c.setFocus(ObdFocus::Dpf);
    for (clockMs = 0; clockMs < 6000; ++clockMs) c.poll(clockMs);
    CHECK(shows(c, ObdSignal::Egt1, 6000, 300)); CHECK(shows(c, ObdSignal::DpfPressure, 6000, 12.3)); CHECK(shows(c, ObdSignal::SootCalculated, 6000, 12.34));
    CHECK(sent.size() > 100);
}
static void focus_shares_the_slots() {
    for (ObdFocus f : {ObdFocus::Dpf, ObdFocus::Egt}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(f); e.run(c, 0, 20000);
        int gap = 0, worst = 0, page = 0, all = 0; bool started = false; uint32_t last = 0;
        for (size_t i = 0; i < sent.size(); ++i) {
            const uint32_t k = keyOf(sent[i]); if (k == FC) continue;
            if (all > 0) CHECK(e.sentAt[i] - last >= 50);
            last = e.sentAt[i]; ++all;
            page += k >= 0x10000u || k == 0x0178 || k == 0x017A || k == 0x017C;
            if (k == 0x010C) { if (started && gap > worst) worst = gap; started = true; gap = 0; } else ++gap;
        }
        CHECK(worst <= 3); CHECK(page * 100 > all * 43 && page * 100 < all * 55);
    }
}
// Car page: the same parameters as the DPF page and the turbo pressure, at a fixed interval.
static void car_page_reads_the_band_and_keeps_rpm_fast() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Car); e.run(c, 0, 20000);
    const size_t from = sent.size(); e.run(c, 20000, 40000);
    int all = 0, rpm = 0, speed = 0, page = 0, boost = countKey(0x010B, from);
    for (size_t i = from; i < sent.size(); ++i) {
        const uint32_t k = keyOf(sent[i]); if (k == FC) continue;
        ++all; rpm += k == 0x010C; speed += k == 0x010D; page += k >= 0x10000u || k == 0x0178 || k == 0x017A || k == 0x017C;
    }
    CHECK(rpm * 100 > all * 34); CHECK(speed * 100 > all * 15); CHECK(page <= 20 * 3); // at most once every 200 ms, half each
    CHECK(page >= 20 * 2); CHECK(boost >= 20 * 2);                                     // turbo at least 2 times/s
    for (uint32_t k : {did(0x2609), did(0x1ABE), did(0x406C), did(0x1ABA), did(0x1AC8), 0x017Au}) CHECK(countKey(k, from) >= 3);
    float v;
    for (ObdSignal s : {ObdSignal::SootCalculated, ObdSignal::SootMeasured, ObdSignal::AshMass, ObdSignal::DpfPressure,
                        ObdSignal::DpfDistance, ObdSignal::RegenLock, ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4,
                        ObdSignal::ManifoldPressure, ObdSignal::AmbientPressure, ObdSignal::CoolantTemp, ObdSignal::OilTemp})
        CHECK(c.value(s, 40000, v));
}
static void car_page_reads_boost_even_without_dpf_sources() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Car);
    for (uint16_t d : {0x2609, 0x208B, 0x114F, 0x1ABE, 0x208C, 0x114E, 0x406C, 0x178C, 0x1ABA, 0x208D, 0x1156, 0x1AC8, 0x11B2, 0x10F9, 0x14F5}) e.nrc(did(d), 0x31);
    for (uint32_t k : {0x0178u, 0x017Au, 0x017Cu}) e.nrc(k, 0x12);
    e.run(c, 0, 30000); const size_t from = sent.size(); e.run(c, 30000, 40000);
    CHECK(countKey(0x010B, from) >= 20); float v; CHECK(c.value(ObdSignal::ManifoldPressure, 40000, v));
}
// With the log on, when a page is opened a background value older than 15 s
// appears as "--" (the V12 rule), but only until the page reads it again.
static void page_values_come_back_quickly_after_switching() {
    for (uint32_t step : {1u, 130u}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.step = step; e.latency = step == 1 ? 10 : 60; c.setBackground(true);
        const ObdSignal all[] = {ObdSignal::SootCalculated, ObdSignal::DpfDistance, ObdSignal::DpfPressure, ObdSignal::RegenLock,
                                 ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4, ObdSignal::CoolantTemp, ObdSignal::OilTemp,
                                 ObdSignal::ManifoldPressure, ObdSignal::AmbientPressure};
        uint32_t t = 60000; e.run(c, 0, t); int lost = 0;  // one complete background round first
        uint32_t since = 0, slowest = 0;
        auto check = [&](uint32_t now) {
            float v;
            for (ObdSignal s : all) {
                if (c.value(s, now, v)) continue;
                if (s >= ObdSignal::SootCalculated) slowest = now - since > slowest ? now - since : slowest;
                else ++lost; // the engine signals do not depend on the page
            }
        };
        const ObdFocus order[] = {ObdFocus::None, ObdFocus::Car, ObdFocus::Dpf, ObdFocus::Car, ObdFocus::None, ObdFocus::Egt,
                                  ObdFocus::Car, ObdFocus::None, ObdFocus::Dpf, ObdFocus::None, ObdFocus::Car};
        for (int round = 0; round < 3; ++round)
            for (ObdFocus f : order) {
                c.setFocus(f); since = t; check(t);
                const uint32_t stay = step * (step == 1 ? 7000 + 9000 * round : 100 + 150 * round);
                e.run(c, t, t + stay, check); t += stay;
            }
        printf("  recovery after a page change, step %u ms: at most %u ms\n", step, slowest);
        CHECK(lost == 0); CHECK(slowest < (step == 1 ? 3500u : 6000u));
    }
}
static void old_values_do_not_flicker_on_the_new_pages() {
    // The slowest case: one poll every 130 ms, all PIDs supported, the page's sources reply or go silent.
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car}) for (int mute = 0; mute < 2; ++mute) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.step = 130; e.latency = 60; c.setFocus(f);
        e.run(c, 0, 130 * 155);
        if (mute) for (uint32_t k : {0x0178u, 0x017Au, 0x017Cu, did(0x2609), did(0x1ABE), did(0x406C), did(0x1ABA), did(0x1AC8)}) e.silent(k);
        int lost = 0;
        e.run(c, 130 * 155, 130 * 1500, [&](uint32_t t) {
            float v; for (int i = 0; i < static_cast<int>(ObdSignal::SootCalculated); ++i) lost += !c.value(static_cast<ObdSignal>(i), t, v);
        });
        if (lost) printf("  focus %d mute %d: %d gaps\n", static_cast<int>(f), mute, lost);
        CHECK(lost == 0);
    }
}
static void lost_slow_reply_is_asked_again_before_it_expires() {
    // On the new pages one round of slow signals takes ~9 s: a lost reply must be retried quickly.
    for (ObdFocus f : {ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.step = 130; e.latency = 60; c.setFocus(f); e.run(c, 0, 130 * 155);
        int lost = 0; uint32_t t = 130 * 155;
        for (int round = 0; round < 20; ++round) {
            const int n = countKey(0x0105); e.silent(0x0105);          // exactly one reply is lost
            for (; countKey(0x0105) == n; t += 130) { e.run(c, t, t + 130); float v; lost += !c.value(ObdSignal::CoolantTemp, t, v); }
            e.replies.erase(0x0105);
            e.run(c, t, t + 130 * 77, [&](uint32_t now) { float v; lost += !c.value(ObdSignal::CoolantTemp, now, v); }); t += 130 * 77;
        }
        CHECK(lost == 0);
    }
}
static void log_describes_candidates_and_masks() {
    reset(); logLines.clear(); ObdClient c; c.begin(fakeSend, 0); c.setLog(fakeLog); Ecu e; c.setFocus(ObdFocus::Dpf);
    e.nrc(did(0x1ABE), 0x31); e.silent(did(0x406C)); e.data(did(0x1ABA), {1,2,3});
    e.run(c, 0, 20000);
    CHECK(countLogged("UDS: 22 2609 -> 62 2609 04 D2 = 12.34 g") == 1); CHECK(countLogged("UDS: 22 1ABE -> NRC 31") == 1);
    CHECK(countLogged("UDS: 22 406C -> fara raspuns") == 1); CHECK(countLogged("UDS: 22 14F5 -> 62 14F5 00 1A") == 1);
    CHECK(countLogged("UDS: 22 1ABA -> 62 1ABA 01 02 03") == 1);
    CHECK(countLogged("01 78 -> 41 78 0F 0D 48 0B B8 0C 1C 0B B8") == 1); CHECK(countLogged("78=da 7A=da 7C=da") == 1);
    CHECK(countLogged("VCDS") == 0);
    for (auto &l : logLines) CHECK(l.size() < 128 && l.find('\n') == std::string::npos);
}
static void learning_mode_logs_what_vcds_reads() {
    reset(); logLines.clear(); ObdClient c; c.begin(fakeSend, 0); c.setLog(fakeLog); uint32_t t = 0;
    const auto ask = [&](uint8_t b) { rx(c, 0x7E0, {0x03,0x22,0x12,0x34}, t); rx(c, 0x7E8, {0x05,0x62,0x12,0x34,0x0A,b}, t + 5); };
    for (; t < 10000; t += 50) ask(0x0B);
    CHECK(countLogged("VCDS: 22 1234 -> 62 1234 0A 0B") == 1);
    for (; t < 20000; t += 50) ask(static_cast<uint8_t>(t / 50));        // keeps changing: at most every 500 ms
    const int n = countLogged("VCDS: 22 1234 -> 62 1234"); CHECK(n >= 18 && n <= 22);
    rx(c, 0x7E0, {0x03,0x22,0x56,0x78}, t); rx(c, 0x7E8, {0x03,0x7F,0x22,0x31}, t + 5); CHECK(countLogged("VCDS: 22 5678 -> NRC 31") == 1);
    logLines.clear(); t += 1000;                                         // several DIDs in one request: raw frames
    rx(c, 0x7E0, {0x05,0x22,0x11,0x4F,0x11,0x4E}, t); rx(c, 0x7E8, {0x10,0x0B,0x62,0x11,0x4F,0x04,0xD2,0x11}, t + 1); rx(c, 0x7E8, {0x21,0x4E,0xFE,0x0C}, t + 2);
    CHECK(countLogged("VCDS multi 7E0: 05 22 11 4F 11 4E") == 1); CHECK(countLogged("VCDS multi 7E8: 10 0B 62 11 4F 04 D2 11") == 1);
    CHECK(countLogged("VCDS multi 7E8: 21 4E FE 0C") == 1);
    float v; CHECK(!c.value(ObdSignal::SootCalculated, t + 2, v)); CHECK(sent.empty());
    // 32 different, constant DIDs: each only once.
    logLines.clear(); t += 5000;
    for (int round = 0; round < 10; ++round) for (int i = 0; i < 32; ++i, t += 100) {
        rx(c, 0x7E0, {0x03,0x22,0x30,static_cast<uint8_t>(i)}, t); rx(c, 0x7E8, {0x05,0x62,0x30,static_cast<uint8_t>(i),1,2}, t + 5);
    }
    CHECK(countLogged("VCDS: 22 30") == 32);
    // Very busy bus, everything changes: the serial port is not flooded.
    logLines.clear(); const uint32_t start = t;
    for (int i = 0; i < 20000; ++i, ++t) {
        const uint8_t a = static_cast<uint8_t>(i * 7), b = static_cast<uint8_t>(i);
        rx(c, 0x7E0, {0x03,0x22,a,b}, t); rx(c, 0x7E8, {0x05,0x62,a,b,b,a}, t); rx(c, 0x7E8, {0x10,0x20,0x62,a,b,b,a,b}, t); rx(c, 0x7E8, {0x21,a,b}, t);
    }
    CHECK(!logLines.empty() && logLines.size() <= (t - start) / 1000 * 30);
}
// ---------------------------------------------------------------- Waiting after NRC 78
static double offlineShare(ObdClient &c, Ecu &e, uint32_t from, uint32_t to) {
    uint32_t off = 0; e.run(c, from, to, [&](uint32_t t) { off += !c.isOnline(t); }); return 100.0 * off / (to - from);
}
static void stuck_long_pid_does_not_block_forever() {
    // The ECU always replies "wait" to a long PID: two attempts, then the source is dropped.
    for (uint32_t key : {0x0178u, 0x017Au, 0x017Cu}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.nrc(key, 0x78);
        const double off = offlineShare(c, e, 0, 300000);
        CHECK(countKey(key) == 2); CHECK(off < 3); CHECK(shows(c, ObdSignal::SootCalculated, 300000, 12.34));
    }
    // A confirmed source that gets stuck later: it stays chosen but is asked at most once a minute.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.run(c, 0, 10000);
    CHECK(from(c, ObdSignal::DpfPressure, "01 7A")); e.nrc(0x017A, 0x78); const size_t n = sent.size();
    offlineShare(c, e, 10000, 310000);
    CHECK(countKey(0x017A, n) >= 4 && countKey(0x017A, n) <= 6); CHECK(from(c, ObdSignal::DpfPressure, "01 7A"));
}
static void late_answer_after_pending_keeps_the_masks() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.run(c, 0, 5000); e.nrc(0x017A, 0x78);
    uint32_t t = 5000; const int asked = countKey(0x017A); for (; t < 20000 && countKey(0x017A) == asked; ++t) e.run(c, t, t + 1);
    const size_t n = sent.size(); e.run(c, t, t + 1400); t += 1400;
    CHECK(sent.size() == n); CHECK(c.isOnline(t));
    rx(c, 0x7E8, {0x10,0x09,0x41,0x7A,0x01,0x01,0xF4,0}, t); CHECK(sent.size() == n + 1 && keyOf(sent.back()) == FC);
    rx(c, 0x7E8, {0x21,0,0,0}, t + 1); CHECK(shows(c, ObdSignal::DpfPressure, t + 1, 50));
    e.seen = sent.size(); e.sentAt.resize(sent.size()); e.run(c, t + 2, t + 2000);
    CHECK(countKey(0x0100, n) == 0); CHECK(countKey(0x010C, n) > 2);                  // without a new discovery
}
static void ecu_lost_while_pending_is_a_real_absence() {
    // The ECU asks for time, then disappears: the old refusals are forgotten, as on any disappearance.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.nrc(did(0x1AC8), 0x31); e.run(c, 0, 10000);
    e.nrc(did(0x2609), 0x78); uint32_t t = 10000; const int asked = countKey(did(0x2609));
    for (; t < 20000 && countKey(did(0x2609)) == asked; ++t) e.run(c, t, t + 1);
    e.run(c, t, t + 50); e.alive = false; e.run(c, t + 50, t + 20000); t += 20000;
    CHECK(stateOf(c, ObdSignal::RegenLock, t) == ObdState::Waiting);
    e.alive = true; e.data(did(0x1AC8), {0x05}); e.run(c, t, t + 10000); CHECK(shows(c, ObdSignal::RegenLock, t + 10000, 5));
}
static void pending_reply_to_ordinary_pid_behaves_like_v11() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.nrc(0x010D, 0x78); e.run(c, 0, 20000);
    for (size_t i = 1; i < sent.size(); ++i) CHECK(e.sentAt[i] - e.sentAt[i - 1] <= 60);
    CHECK(c.isOnline(20000));
}
// ---------------------------------------------------------------- Background reading, for the log
static bool isPageKey(uint32_t k) { return k >= 0x10000u || k == 0x0178 || k == 0x017A || k == 0x017C; }
static void background_reads_everything_slowly() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setBackground(true); e.run(c, 0, 120000);
    std::map<uint32_t, uint32_t> last; uint32_t previous = 0; int page = 0;
    for (size_t i = 0; i < sent.size(); ++i) {
        const uint32_t k = keyOf(sent[i]); if (!isPageKey(k)) continue;
        if (page++) CHECK(e.sentAt[i] - previous >= 2000 && e.sentAt[i] - previous < 2300);
        previous = e.sentAt[i];
        if (k != did(0x14F5) && last.count(k)) CHECK(e.sentAt[i] - last[k] <= 20000);
        last[k] = e.sentAt[i];
    }
    CHECK(page >= 55 && page <= 61); CHECK(countKey(did(0x14F5)) == 1);
    const uint32_t t = 120000;
    CHECK(shows(c, ObdSignal::SootCalculated, t, 12.34)); CHECK(shows(c, ObdSignal::SootMeasured, t, -5)); CHECK(shows(c, ObdSignal::AshMass, t, 30));
    CHECK(shows(c, ObdSignal::DpfPressure, t, 12.3)); CHECK(shows(c, ObdSignal::DpfDistance, t, 250)); CHECK(shows(c, ObdSignal::RegenLock, t, 0));
    CHECK(shows(c, ObdSignal::Egt1, t, 300)); CHECK(shows(c, ObdSignal::Egt3, t, 300)); CHECK(shows(c, ObdSignal::Egt4, t, 270));
}
static void background_only_inserts_requests() {
    // Without the background requests the sequence is exactly that of V11; with a page open, the background changes nothing.
    std::vector<uint32_t> keys[2];
    for (int on = 0; on < 2; ++on) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setBackground(on != 0); e.run(c, 0, 60000);
        for (auto &s : sent) if (!isPageKey(keyOf(s)) && keyOf(s) != FC) keys[on].push_back(keyOf(s));
    }
    CHECK(keys[1].size() > 1000 && keys[1].size() < keys[0].size());
    keys[0].resize(keys[1].size()); CHECK(keys[0] == keys[1]);
    std::vector<std::pair<uint32_t, uint32_t>> all[2];          // the DPF page already requests everything
    for (int on = 0; on < 2; ++on) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); c.setBackground(on != 0); e.run(c, 0, 30000);
        for (size_t i = 0; i < sent.size(); ++i) all[on].push_back({e.sentAt[i], keyOf(sent[i])});
    }
    CHECK(all[0] == all[1]);
}
static void background_can_be_stopped_and_needs_the_ecu() {
    reset(); ObdClient c; c.begin(fakeSend, 0); c.setBackground(true);
    for (uint32_t t = 0; t < 30000; ++t) c.poll(t);
    CHECK(!sent.empty()); for (auto &s : sent) CHECK(keyOf(s) == 0x0100u);               // ECU absent: only the search
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu e; d.setBackground(true); e.run(d, 0, 20000); CHECK(countService22() > 0);
    d.setBackground(false); e.run(d, 20000, 20300); const size_t n = sent.size(); e.run(d, 20300, 60000);
    for (size_t i = n; i < sent.size(); ++i) CHECK(!isPageKey(keyOf(sent[i])) && keyOf(sent[i]) != FC);
}
static void background_values_expire_by_mode() {
    const auto idle = [](ObdClient &c, uint32_t from, uint32_t to) { for (uint32_t t = from; t <= to; t += 1000) rx(c, 0x7E8, {0x03,0x41,0x05,0x82}, t); };
    reset(); ObdClient c; c.begin(fakeSend, 0); float v;
    rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, 0); rx(c, 0x7E8, {0x03,0x41,0x04,0x80}, 0); idle(c, 1000, 15000);
    CHECK(c.value(ObdSignal::SootCalculated, 14999, v)); CHECK(!c.value(ObdSignal::SootCalculated, 15000, v));
    c.setBackground(true);
    CHECK(c.value(ObdSignal::SootCalculated, 15000, v) && std::fabs(v - 12.34f) < 0.001f);
    CHECK(!c.value(ObdSignal::EngineLoad, 15000, v));                                    // the old signals stay at 15 s
    c.setFocus(ObdFocus::Dpf);                                                           // page open: nothing older than 15 s
    CHECK(c.value(ObdSignal::SootCalculated, 14999, v)); CHECK(!c.value(ObdSignal::SootCalculated, 15000, v));
    CHECK(stateOf(c, ObdSignal::SootCalculated, 15000) == ObdState::Waiting);
    c.setFocus(ObdFocus::Egt); CHECK(c.value(ObdSignal::SootCalculated, 15000, v));      // not on the EGT page: log only
    c.setBackground(false); CHECK(!c.value(ObdSignal::SootCalculated, 15000, v)); c.setBackground(true);
    c.setFocus(ObdFocus::None); idle(c, 16000, 60000);
    CHECK(c.value(ObdSignal::SootCalculated, 59999, v)); CHECK(!c.value(ObdSignal::SootCalculated, 60000, v));
    CHECK(c.value(ObdSignal::CoolantTemp, 60000, v));
    rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, 60000); CHECK(!c.value(ObdSignal::SootCalculated, 63000, v));  // ECU absent
    for (uint32_t at : {0xFFFFF000u, 0x7FFFFFF0u}) {                                      // millis() passing through zero
        reset(); ObdClient d; d.begin(fakeSend, at); d.setBackground(true); rx(d, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, at);
        rx(d, 0x7E8, {0x03,0x41,0x05,0x82}, at + 59000); rx(d, 0x7E8, {0x03,0x41,0x0C,0x10}, at + 59000);
        CHECK(d.value(ObdSignal::SootCalculated, at + 59999, v)); CHECK(!d.value(ObdSignal::SootCalculated, at + 60000, v));
    }
}
static void old_values_survive_background_reading() {
    // One poll every 130 ms and a slow ECU: the main screen loses nothing, the log has no gaps.
    for (int mute = 0; mute < 2; ++mute) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.step = 130; e.latency = 60; c.setBackground(true); e.run(c, 0, 130 * 400);
        if (mute) for (uint32_t k : {0x0178u, 0x017Au, 0x017Cu, did(0x2609), did(0x1ABE), did(0x406C), did(0x1ABA), did(0x1AC8)}) e.silent(k);
        int lost = 0, gaps = 0;
        e.run(c, 130 * 400, 130 * 4000, [&](uint32_t t) {
            float v; for (int i = 0; i < static_cast<int>(ObdSignal::SootCalculated); ++i) lost += !c.value(static_cast<ObdSignal>(i), t, v);
            for (ObdSignal s : {ObdSignal::SootCalculated, ObdSignal::SootMeasured, ObdSignal::AshMass, ObdSignal::DpfPressure, ObdSignal::DpfDistance,
                                ObdSignal::RegenLock, ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4}) gaps += !c.value(s, t, v);
        });
        CHECK(lost == 0); if (!mute) CHECK(gaps == 0);
    }
}
static void background_yields_to_overdue_speed() {
    // The road speed does not reply for two seconds: the background turn waits, the road speed is requested first.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.step = 130; e.latency = 240; c.setBackground(true); e.run(c, 0, 130 * 300);
    int lost = 0; float v;
    for (int round = 0; round < 40; ++round) {
        const uint32_t t = 130u * (300u + static_cast<uint32_t>(round) * 40u);
        const int n = countKey(0x010D); e.silent(0x010D); uint32_t k = t;
        for (; countKey(0x010D) == n; k += 130) { e.run(c, k, k + 130); lost += !c.value(ObdSignal::Speed, k, v); }
        e.replies.erase(0x010D); for (; k < t + 130 * 40; k += 130) { e.run(c, k, k + 130); lost += !c.value(ObdSignal::Speed, k, v); }
    }
    CHECK(lost == 0);
}
static void pending_source_in_background_keeps_the_main_screen() {
    // Nobody is looking at the page: the short wait must not blank the engine speed, the road speed or CAN mode.
    for (uint32_t key : {did(0x2609), 0x0178u, 0x017Au}) for (int confirmed = 0; confirmed < 2; ++confirmed) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.step = 10; e.latency = 60; c.setBackground(true);
        if (!confirmed) e.nrc(key, 0x78);
        e.run(c, 0, 30000); e.nrc(key, 0x78); int lost = 0; const size_t n = sent.size();
        e.run(c, 30000, 400000, [&](uint32_t t) { float v; lost += !c.isOnline(t) || !c.value(ObdSignal::Rpm, t, v) || !c.value(ObdSignal::Speed, t, v); });
        CHECK(lost == 0); CHECK(countKey(key) >= 2 && countKey(key, n) <= 8);
    }
    // A reply that comes after we gave up waiting is still used.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setBackground(true); e.nrc(did(0x2609), 0x78);
    uint32_t t = 0; for (; t < 10000 && countKey(did(0x2609)) == 0; ++t) e.run(c, t, t + 1);
    e.run(c, t, t + 2000); rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x03,0xE8}, t + 2000); CHECK(shows(c, ObdSignal::SootCalculated, t + 2000, 10));
}
static void background_round_survives_page_visits() {
    // Short visits to the EGT page: the background round goes on from where it was, it does not keep restarting.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setBackground(true); uint32_t t = 0;
    for (int i = 0; i < 30; ++i) { c.setFocus(ObdFocus::None); e.run(c, t, t + 5000); t += 5000; c.setFocus(ObdFocus::Egt); e.run(c, t, t + 1000); t += 1000; }
    for (uint32_t k : {did(0x2609), did(0x1ABE), did(0x406C), did(0x1ABA), did(0x1AC8), 0x017Au}) CHECK(countKey(k) >= 4);
}
static void background_rests_refused_sources() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setBackground(true);
    for (uint16_t d : {0x2609, 0x208B, 0x114F}) e.nrc(did(d), 0x31);
    e.run(c, 0, 600000);
    CHECK(countKey(did(0x2609)) == 1 && countKey(did(0x208B)) == 1 && countKey(did(0x114F)) == 1);
    CHECK(stateOf(c, ObdSignal::SootCalculated, 600000) == ObdState::Unsupported);
    e.run(c, 600000, 700000); CHECK(countKey(did(0x2609)) == 2);
}
// ---------------------------------------------------------------- Rules without a test until now
static void dropping_one_candidate_keeps_the_retries_of_another() {
    // A foreign, wrong reply to 208B must not restart the attempt count of 2609.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.silent(did(0x2609)); e.data(did(0x114F), {0x04,0xD2});
    uint32_t t = 0; for (; t < 10000 && countKey(did(0x2609)) == 0; ++t) e.run(c, t, t + 1);
    e.run(c, t, t + 400); rx(c, 0x7E8, {0x06,0x62,0x20,0x8B,0,0,0}, t + 400); e.run(c, t + 400, t + 10000);
    CHECK(countKey(did(0x2609)) == 2); CHECK(from(c, ObdSignal::SootCalculated, "22 114F"));
}
static void accepted_pid_waits_for_the_mask_after_return() {
    // Source 01 78 is known, but the returned ECU no longer sends mask 60: we do not request an unannounced PID.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Egt); e.run(c, 0, 5000); CHECK(from(c, ObdSignal::Egt1, "01 78"));
    e.alive = false; e.run(c, 5000, 10000); e.alive = true; e.silent(0x0160); const size_t n = sent.size(); e.run(c, 10000, 60000);
    CHECK(c.isOnline(60000)); CHECK(countKey(0x0178, n) == 0 && countKey(0x017C, n) == 0); CHECK(from(c, ObdSignal::Egt1, "01 78"));
    e.data(0x0160, {0xFF,0xFF,0xFF,0xFF}); e.run(c, 60000, 75000); CHECK(shows(c, ObdSignal::Egt1, 75000, 300));
}
static void negative_reply_for_another_service_is_ignored() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.silent(did(0x2609));
    uint32_t t = 0; for (; t < 10000 && countKey(did(0x2609)) == 0; ++t) e.run(c, t, t + 1);
    rx(c, 0x7E8, {0x03,0x7F,0x01,0x12}, t); const size_t n = sent.size(); e.run(c, t, t + 150); CHECK(sent.size() == n); // still pending
    rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, t + 150); CHECK(shows(c, ObdSignal::SootCalculated, t + 150, 12.34));
}
static void rpm_comes_at_least_every_fourth_request() {
    // Also when the road speed guard, the slow signal guard and the lost masks add up on a very slow ECU.
    for (ObdFocus f : {ObdFocus::Dpf, ObdFocus::Egt}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; e.latency = 240; e.step = 7; c.setFocus(f); e.silent(0x0160); e.data(did(0x11B2), {0x16,0xC7}); e.run(c, 0, 120000);
        int gap = 0, worst = 0; for (auto &s : sent) { if (keyOf(s) == FC) continue; if (keyOf(s) == 0x010C) gap = 0; else if (++gap > worst && c.isOnline(120000)) worst = gap; }
        CHECK(worst <= 3);
    }
}
static void found_source_is_not_replaced_by_another() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.run(c, 0, 5000);
    rx(c, 0x7E8, {0x05,0x62,0x11,0x4F,0x03,0xE8}, 5000); rx(c, 0x7E8, {0x05,0x62,0x10,0xF9,0x16,0xC7}, 5000);
    CHECK(shows(c, ObdSignal::SootCalculated, 5000, 12.34)); CHECK(from(c, ObdSignal::SootCalculated, "22 2609"));
    CHECK(shows(c, ObdSignal::Egt4, 5000, 270)); CHECK(from(c, ObdSignal::Egt4, "01 7C"));
}
static void no_flow_control_for_long_did_or_after_a_tester() {
    { reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.silent(did(0x2609));       // long reply to 22: we do not request it
      uint32_t t = 0; for (; t < 10000 && countKey(did(0x2609)) == 0; ++t) e.run(c, t, t + 1);
      const int before = countKey(FC); rx(c, 0x7E8, {0x10,0x0A,0x62,0x26,0x09,0x04,0xD2,0x00}, t); CHECK(countKey(FC) == before);
      e.run(c, t, t + 5000); CHECK(countKey(did(0x2609)) == 1); }
    { ObdClient c; Ecu e; const uint32_t t = untilPid78(c, e);                                                   // VCDS speaks before the first frame
      rx(c, 0x714, {0x02,0x3E,0x80}, t); rx(c, 0x7E8, {0x10,0x0B,0x41,0x78,0x0F,0x0D,0x48,0x0B}, t + 1); CHECK(countKey(FC) == 0); }
}
static void ecu_that_refuses_everything_is_not_online() {
    // Only negative replies: mask 00 no longer blocks the turn, but 22 stays forbidden.
    for (int mode = 0; mode < 3; ++mode) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setBackground(mode == 0); if (mode) c.setFocus(static_cast<ObdFocus>(mode));
        for (uint32_t p = 0; p < 0x80; ++p) e.nrc(0x0100u | p, 0x12);
        e.run(c, 0, 60000);
        CHECK(!c.isOnline(60000)); CHECK(countKey(0x010C) > 5);
        for (auto &s : sent) CHECK(!isPageKey(keyOf(s)));
    }
}
static void refusal_is_not_lost_when_the_source_changes_meanwhile() {
    // While we wait for 2609, a late reply to 208B arrives; the refusal of 2609 stays valid.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.silent(did(0x2609)); e.data(did(0x114F), {0x04,0xD2});
    uint32_t t = 0; for (; t < 10000 && countKey(did(0x2609)) == 0; ++t) e.run(c, t, t + 1);
    rx(c, 0x7E8, {0x05,0x62,0x20,0x8B,0x04,0xD2}, t); rx(c, 0x7E8, {0x03,0x7F,0x22,0x7F}, t + 1); CHECK(from(c, ObdSignal::SootCalculated, "22 208B"));
    e.run(c, t + 2, t + 10000);                                           // 208B refuses us too (31)
    CHECK(countKey(did(0x2609)) == 1 && countKey(did(0x208B)) == 1); CHECK(from(c, ObdSignal::SootCalculated, "22 114F"));
}
static void background_repeats_a_lost_reply_at_the_next_turn() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setBackground(true); e.run(c, 0, 40000);
    for (uint32_t key : {did(0x2609), 0x017Au}) {
        const uint32_t start = key == 0x017Au ? 100000 : 40000; uint32_t t = start; if (start > 40000) e.run(c, 70000, start);
        const Ecu::Reply good = e.replies[key]; e.silent(key); const int n = countKey(key);
        for (; countKey(key) == n; ++t) e.run(c, t, t + 1);
        const uint32_t lostAt = t; e.replies[key] = good; for (; countKey(key) == n + 1; ++t) e.run(c, t, t + 1);
        CHECK(t - lostAt >= 1999 && t - lostAt < 2400);
        for (size_t i = 1, last = 0; i < sent.size(); ++i) if (isPageKey(keyOf(sent[i]))) { if (last) CHECK(e.sentAt[i] - e.sentAt[last] >= 2000); last = i; }
        e.run(c, t, start + 30000);
    }
    // A source that no longer replies at all is repeated only once per round; it does not take all the turns.
    const size_t from = sent.size(); e.silent(did(0x2609)); e.run(c, 130000, 290000);
    CHECK(countKey(did(0x2609), from) <= 12); CHECK(countKey(did(0x1AC8), from) >= 8);
}
// ---------------------------------------------------------------- The log with the EGT page open
static bool isEgtKey(uint32_t k) { return k == 0x0178 || k == 0x017C || k == did(0x11B2) || k == did(0x10F9); }
static void background_covers_what_the_open_page_does_not_ask() {
    const std::vector<ObdSignal> outside = {ObdSignal::SootCalculated, ObdSignal::SootMeasured, ObdSignal::AshMass, ObdSignal::DpfPressure,
                                            ObdSignal::DpfDistance, ObdSignal::RegenLock};
    int egt[2] = {}, rpm[2] = {};
    for (int on = 0; on < 2; ++on) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Egt); c.setBackground(on != 0); e.run(c, 0, 20000); const size_t n = sent.size();
        int gaps = 0, stale = 0;
        e.run(c, 20000, 140000, [&](uint32_t t) { float v; for (ObdSignal s : outside) gaps += !c.value(s, t, v);
            for (ObdSignal s : {ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4, ObdSignal::Rpm, ObdSignal::Speed}) stale += !c.value(s, t, v); });
        uint32_t last = 0; int rare = 0;
        for (size_t i = n; i < sent.size(); ++i) {
            const uint32_t k = keyOf(sent[i]); egt[on] += k == 0x0178; rpm[on] += k == 0x010C; if (!isPageKey(k) || isEgtKey(k)) continue;
            if (rare++) CHECK(e.sentAt[i] - last >= 2000 && e.sentAt[i] - last < 2500);
            last = e.sentAt[i];
        }
        CHECK(stale == 0);
        if (on) { CHECK(gaps == 0); CHECK(rare >= 50 && rare <= 60); } else CHECK(rare == 0);
    }
    CHECK(egt[1] * 100 >= egt[0] * 88); CHECK(rpm[1] * 100 >= rpm[0] * 97);      // the EGT page stays fast
}
static void newly_focused_page_never_shows_an_old_value() {
    // From the EGT page to the DPF page: the soot read in the background, more than 15 s old, is not shown as current.
    reset(); ObdClient c; c.begin(fakeSend, 0); c.setBackground(true); c.setFocus(ObdFocus::Egt); float v;
    rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, 0); rx(c, 0x7E8, {0x05,0x62,0x11,0xB2,0x16,0xC7}, 0);
    for (uint32_t t = 1000; t <= 20000; t += 1000) rx(c, 0x7E8, {0x03,0x41,0x05,0x82}, t);
    CHECK(c.value(ObdSignal::SootCalculated, 20000, v)); CHECK(!c.value(ObdSignal::Egt3, 20000, v));
    c.setFocus(ObdFocus::Dpf); CHECK(!c.value(ObdSignal::SootCalculated, 20000, v)); CHECK(!c.value(ObdSignal::Egt3, 20000, v));
    c.setFocus(ObdFocus::None); CHECK(c.value(ObdSignal::SootCalculated, 20000, v)); CHECK(c.value(ObdSignal::Egt3, 20000, v));
    c.setFocus(ObdFocus::Egt); CHECK(c.value(ObdSignal::SootCalculated, 20000, v)); CHECK(!c.value(ObdSignal::Egt3, 20000, v));
}

// ---------------------------------------------------------------- V12.8
// The car from the captures: no 7A and no 7C, masks as received on 2026-12-15.
static void useCarMasks(Ecu &e) {
    e.data(0x0100, {0x98,0x3B,0xA0,0x13}); e.data(0x0120, {0xA0,0x01,0xB8,0x01}); e.data(0x0140, {0xCC,0xD2,0x00,0x01});
    e.data(0x0160, {0x02,0x80,0x03,0x01}); e.data(0x0180, {0x00,0x20,0x00,0x00}); // 8B
    e.data(0x0110, {0x04,0xD2}); e.data(0x0123, {0x75,0x30}); e.data(0x0146, {0x32}); e.data(0x0149, {0x33});
    e.data(0x0169, {0x07,0x80,0x66,0x80,0,0,0}); e.data(0x0177, {0x01,0x46,0,0,0}); e.data(0x018B, {0x73,0x01,0x40,0x01,0x68,0x01,0x2C});
    e.data(0x0178, {0x0F,0x0D,0x48,0x0B,0xB8,0x0C,0x1C,0x0B,0xB8});
    e.data(0x0134, {0x80,0x00,0x80,0x00}); e.data(0x014F, {0x02,0x00,0x00,0x00}); // V12.9; values not seen on the car yet
}
static const ObdExtra ALL_EXTRAS[] = {ObdExtra::AirFlow, ObdExtra::RailPressure, ObdExtra::AmbientTemp, ObdExtra::Pedal,
                                      ObdExtra::Egr, ObdExtra::ChargeAir, ObdExtra::Aftertreatment, ObdExtra::Lambda, ObdExtra::LambdaScale};
static const uint32_t EXTRA_KEYS[] = {0x0110, 0x0123, 0x0146, 0x0149, 0x0169, 0x0177, 0x018B, 0x0134, 0x014F};
static int countExtras(size_t from = 0) { int n = 0; for (uint32_t k : EXTRA_KEYS) n += countKey(k, from); return n; }
static void extras_are_read_slowly_with_every_byte() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setFocus(f); c.setBackground(true); c.setExtras(true); c.setStudy(true);
        e.run(c, 0, 30000); const size_t n = sent.size(); int gaps = 0, stale = 0;
        e.run(c, 30000, 90000, [&](uint32_t t) { float v; ObdExtraData d; for (ObdExtra x : ALL_EXTRAS) gaps += !c.extra(x, t, d);
            for (ObdSignal s : {ObdSignal::Rpm, ObdSignal::Speed, ObdSignal::CoolantTemp, ObdSignal::SootCalculated, ObdSignal::Egt1}) stale += s != ObdSignal::SootCalculated && !c.value(s, t, v); });
        CHECK(gaps == 0); CHECK(stale == 0);
        const int study = countKey(0x0123, n) + countKey(0x0149, n), own = countExtras(n) - study; CHECK(own >= 50 && own <= 60); CHECK(study <= 60); // one each second
        CHECK(countKey(0x018B, n) >= 13);                                          // regeneration
        for (uint32_t k : {0x0110u, 0x0134u}) CHECK(countKey(k, n) >= 13);         // consumption, V13.5
        for (uint32_t k : {0x0123u, 0x0149u, 0x0169u, 0x0177u}) CHECK(countKey(k, n) >= 4); // as often as in V12.8, or almost
        for (uint32_t k : EXTRA_KEYS) CHECK(countKey(k, n) >= 2);
        uint32_t last = 0; int gap = 0, worst = 0;
        for (size_t i = n; i < sent.size(); ++i) {
            const uint32_t k = keyOf(sent[i]); if (k == 0x018B) { if (last) CHECK(e.sentAt[i] - last < 5000); last = e.sentAt[i]; }
            if (k == FC) continue;
            if (k == 0x010C) gap = 0; else if (++gap > worst) worst = gap;
        }
        CHECK(worst <= 3);
        ObdExtraData d; CHECK(c.extra(ObdExtra::Aftertreatment, 90000, d) && d.length == 7);
        const uint8_t want[7] = {0x73,0x01,0x40,0x01,0x68,0x01,0x2C}; CHECK(!memcmp(d.data, want, 7));
        CHECK(c.extra(ObdExtra::AirFlow, 90000, d) && d.length == 2 && d.data[0] == 0x04 && d.data[1] == 0xD2);
        CHECK(c.extra(ObdExtra::ChargeAir, 90000, d) && d.length == 5 && d.data[1] == 0x46);
    }
}
// V13.7: the 1.6 TDI with an automatic gearbox, masks and answers as received on 2026-12-17.
static void useAutomaticCar(Ecu &e) {
    e.data(0x0100, {0x98,0x3B,0xA0,0x13}); e.data(0x0120, {0xB8,0x01,0xA0,0x01}); e.data(0x0140, {0xCC,0xD2,0x00,0x01});
    e.data(0x0160, {0x02,0x00,0x03,0x01}); e.data(0x0180, {0x00,0x20,0x00,0x00});
    e.data(0x0110, {0x04,0xD2}); e.data(0x0124, {0x10,0x00,0x80,0x00}); e.data(0x014F, {0x20,0,0,0}); e.data(0x018B, {0x01,0,0,0,0,0,0});
}
static void the_other_lambda_and_the_gearbox() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useAutomaticCar(e); c.setBackground(true); c.setExtras(true);
    e.run(c, 0, 60000); ObdExtraData d; CHECK(countKey(0x0134) == 0 && countKey(0x0124) >= 13 && countKey(0x0110) >= 13);
    CHECK(c.extra(ObdExtra::LambdaVoltage, 60000, d) && d.length == 4 && d.data[0] == 0x10 && !c.extra(ObdExtra::Lambda, 60000, d));
    c.setWishes(OBD_WISH_CONSUMPTION); const size_t n = sent.size(); e.run(c, 60000, 90000); CHECK(countKey(0x0124, n) > 2 * 7 && countKey(0x0134) == 0); // on the screen: more often
    // Where both are offered only 01 34 is asked, as before.
    reset(); ObdClient both; both.begin(fakeSend, 0); Ecu g; useCarMasks(g); g.data(0x0120, {0xB0,0x01,0xB8,0x01}); both.setExtras(true); both.setWishes(OBD_WISH_CONSUMPTION); g.run(both, 0, 60000);
    CHECK(countKey(0x0124) == 0 && countKey(0x0134) >= 13);
    // The gearbox: any Mode 01 answer from 7E9, and it changes nothing else.
    CHECK(!c.gearboxAnswers()); float v; rx(c, 0x7E9, {0x03,0x7F,0x01,0x12}, 90001); rx(c, 0x7EA, {0x06,0x41,0x00,0x98,0x18,0x00,0x01}, 90001); rx(c, 0x7E9, {0x06,0x41,0x00,0x98,0x18,0x00,0x01}, 90001, true); CHECK(!c.gearboxAnswers());
    rx(c, 0x7E8, {0x04,0x41,0x0C,0x10,0x00}, 90002); rx(c, 0x7E9, {0x04,0x41,0x0C,0x0B,0xD4}, 90003); CHECK(c.gearboxAnswers() && c.value(ObdSignal::Rpm, 90003, v) && v == 1024);
}
static void extras_do_not_slow_the_main_values_of_a_slow_ecu() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car}) for (int broken = 0; broken < 2; ++broken) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); e.step = 130; e.latency = 60; c.setFocus(f); c.setBackground(true); c.setExtras(true);
        if (broken) for (uint32_t k : EXTRA_KEYS) e.silent(k);
        e.run(c, 0, 130 * 400); int lost = 0, gap = 0, worst = 0; const size_t n = sent.size();
        e.run(c, 130 * 400, 130 * 3000, [&](uint32_t t) { float v; for (ObdSignal s : {ObdSignal::Rpm, ObdSignal::Speed, ObdSignal::EngineLoad, ObdSignal::CoolantTemp,
            ObdSignal::ManifoldPressure, ObdSignal::EcuVoltage}) lost += !c.value(s, t, v); });
        for (size_t i = n; i < sent.size(); ++i) { const uint32_t k = keyOf(sent[i]); if (k == FC) continue;
            if (k == 0x010C) gap = 0; else if (++gap > worst) worst = gap; }
        CHECK(lost == 0); CHECK(worst <= 3);
    }
}
static void extras_are_off_by_default_and_need_the_masks() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setBackground(true); e.run(c, 0, 30000); CHECK(countExtras() == 0);
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu g; useCarMasks(g); g.data(0x0160, {0x02,0x80,0x03,0x00}); d.setExtras(true); g.run(d, 0, 30000);
    CHECK(countKey(0x0180) == 0); CHECK(countKey(0x018B) == 0); CHECK(countKey(0x0110) > 1); // mask 80 not offered
    reset(); ObdClient h; h.begin(fakeSend, 0); h.setExtras(true); for (uint32_t t = 0; t < 30000; ++t) h.poll(t);
    for (auto &s : sent) CHECK(keyOf(s) == 0x0100u);                                          // no ECU
}
// V13.3: values only for the CAN file on the card and for the PC. They use turns of their own.
static void useStudyAnswers(Ecu &e) {
    e.data(0x014C, {0x80}); e.data(0x0111, {0x7F}); e.data(0x0135, {0x10,0x00,0x80,0x00}); e.data(0x011F, {0x03,0x84});
    e.data(0x0131, {0x01,0x00}); e.data(0x0130, {0x07}); e.data(0x0121, {0,0}); e.data(0x0167, {0x03,0x78,0x50});
}
static const uint32_t STUDY_KEYS[] = {0x014C, 0x0111, 0x0135, 0x011F, 0x0131, 0x0130, 0x0121, 0x0167};
static void study_values_are_read_and_the_main_ones_keep_their_rhythm() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car}) {
        uint32_t rpm[2], speed[2], regen[2], longest[2];
        for (int on = 0; on < 2; ++on) {
            reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); useStudyAnswers(e);
            c.setFocus(f); c.setBackground(true); c.setExtras(true); c.setStudy(on); c.setWishes(0xFF);
            e.run(c, 0, 30000); const size_t n = sent.size(); int lost = 0;
            e.run(c, 30000, 150000, [&](uint32_t t) { float v; for (ObdSignal s : {ObdSignal::Rpm, ObdSignal::Speed, ObdSignal::EngineLoad,
                ObdSignal::CoolantTemp, ObdSignal::ManifoldPressure, ObdSignal::EcuVoltage, ObdSignal::DtcCount}) lost += !c.value(s, t, v); });
            CHECK(lost == 0);
            rpm[on] = countKey(0x010C, n); speed[on] = countKey(0x010D, n); regen[on] = countKey(0x018B, n);
            uint32_t last = 0; longest[on] = 0;
            for (size_t i = n; i < sent.size(); ++i) if (keyOf(sent[i]) == 0x010C) { if (last) longest[on] = std::max(longest[on], e.sentAt[i] - last); last = e.sentAt[i]; }
            for (uint32_t k : STUDY_KEYS) CHECK(on ? countKey(k, n) >= 2 : countKey(k, n) == 0);
            if (on) { CHECK(countKey(0x0149, n) >= 40); CHECK(countKey(0x0123, n) >= 40); } // pedal and rail: each 3 s or more often
            for (auto &s : sent) CHECK(s.id == 0x7DF ? s.data[1] == 0x01 : s.id == 0x7E0);
        }
        printf("  study, page %d: rpm %u -> %u, speed %u -> %u, 8B %u -> %u, longest rpm gap %u -> %u ms\n", static_cast<int>(f), rpm[0], rpm[1], speed[0], speed[1], regen[0], regen[1], longest[0], longest[1]);
        CHECK(rpm[1] * 100 >= rpm[0] * 93); CHECK(speed[1] * 100 >= speed[0] * 93); CHECK(regen[1] + 2 >= regen[0]); CHECK(longest[1] <= longest[0] + 50);
    }
}
static void study_stops_by_itself_when_the_ecu_is_slow_or_refuses() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); useStudyAnswers(e); e.step = 130; e.latency = 60;
    c.setBackground(true); c.setExtras(true); c.setStudy(true); e.run(c, 0, 130 * 1000); int n = 0; for (uint32_t k : STUDY_KEYS) n += countKey(k);
    CHECK(n == 0); CHECK(countKey(0x0110) > 0); for (uint32_t k : {0x0123u, 0x0149u}) { printf("  slow ECU: %02X %d times in 130 s\n", k & 0xFF, countKey(k)); CHECK(countKey(k) >= 10 && countKey(k) <= 17); } // slower than 10 requests/s: only what V13.2 read
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu g; useCarMasks(g); useStudyAnswers(g); g.nrc(0x014C, 0x12); g.silent(0x0135);
    d.setExtras(true); d.setStudy(true); g.run(d, 0, 300000); CHECK(countKey(0x014C) == 1); printf("  silent study value: %d times in 300 s\n", countKey(0x0135)); CHECK(countKey(0x0135) >= 5 && countKey(0x0135) <= 7); // its turn comes each 48 s CHECK(countKey(0x0111) > 5);
}
// V13.5: the rail and the pedal come with the study values, so their old turns went to the air flow and lambda.
static void air_and_lambda_come_every_four_seconds_one_after_the_other() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); useStudyAnswers(e); c.setFocus(f); c.setBackground(true); c.setExtras(true); c.setStudy(true);
        e.run(c, 0, 30000); const size_t n = sent.size(); e.run(c, 30000, 150000); uint32_t air = 0, longest = 0, apart = 0;
        for (size_t i = n; i < sent.size(); ++i) {
            if (keyOf(sent[i]) == 0x0110) { if (air) longest = std::max(longest, e.sentAt[i] - air); air = e.sentAt[i]; }
            if (keyOf(sent[i]) == 0x0134 && air) apart = std::max(apart, e.sentAt[i] - air);
        }
        printf("  page %d: air flow at most each %u ms, its lambda after at most %u ms\n", static_cast<int>(f), longest, apart);
        CHECK(countKey(0x0110, n) >= 27); CHECK(longest <= 4800); CHECK(apart <= 1350); // FuelPair accepts 1500 between the answers
        CHECK(countKey(0x018B, n) >= 27); CHECK(countKey(0x0169, n) >= 8); CHECK(countKey(0x0177, n) >= 8); CHECK(countKey(0x0146, n) >= 4); CHECK(countKey(0x014F, n) >= 4);
    }
}
// V13.5: with the engine stopped the pressure is asked each second, for the offset; with it running as before.
static void the_pressure_is_read_often_with_the_engine_stopped() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Egt, ObdFocus::Car, ObdFocus::Dpf}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setFocus(f); c.setBackground(true); c.setExtras(true);
        e.data(0x010C, {0x1F,0x40}); e.run(c, 0, 60000); size_t n = sent.size(); e.run(c, 60000, 120000); const int running = countKey(did(0x14F5), n), rpmBefore = countKey(0x010C, n);
        e.data(0x010C, {0,0}); e.run(c, 120000, 125000); n = sent.size(); e.run(c, 125000, 185000); const int stopped = countKey(did(0x14F5), n);
        printf("  page %d: pressure in a minute %d, engine stopped %d; rpm %d, %d\n", static_cast<int>(f), running, stopped, rpmBefore, countKey(0x010C, n));
        CHECK(stopped >= 50 && stopped <= 62 + running); CHECK(countKey(0x010C, n) * 100 >= rpmBefore * 90); CHECK(countKey(0x0178, n) > 0); // the others still come
        e.data(0x010C, {0x1F,0x40}); e.run(c, 185000, 190000); n = sent.size(); e.run(c, 190000, 250000); CHECK(std::abs(static_cast<int>(countKey(did(0x14F5), n)) - running) <= 1);
    }
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setBackground(true); e.data(0x010C, {0,0}); e.nrc(did(0x14F5), 0x31); e.run(c, 0, 120000); CHECK(countKey(did(0x14F5)) <= 2); // refused: not insisted
    for (int mode = 0; mode < 3; ++mode) { // answered once, then refused, busy or silent: one line in the log, not one each two seconds
        reset(); logLines.clear(); ObdClient s; s.begin(fakeSend, 0); s.setLog(fakeLog); Ecu g; useCarMasks(g); g.data(did(0x14F5), {0,42}); s.setBackground(true); g.data(0x010C, {0,0}); g.run(s, 0, 60000);
        if (mode == 0) g.nrc(did(0x14F5), 0x31); else if (mode == 1) g.nrc(did(0x14F5), 0x21); else g.silent(did(0x14F5));
        g.run(s, 60000, 660000); int lines = 0; for (const auto &l : logLines) lines += std::string(l).find("22 14F5 -> ") != std::string::npos && std::string(l).find("brut") == std::string::npos;
        printf("  pressure %s: %d lines in 10 minutes\n", mode == 0 ? "refused" : mode == 1 ? "busy" : "silent", lines); CHECK(lines == 1);
    }
}
static void extras_of_unknown_length_are_kept_raw_and_expire() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setExtras(true);
    e.data(0x018B, {1,2,3,4,5,6,7,8,9,10}); e.data(0x0177, {1,2}); e.run(c, 0, 26000); ObdExtraData d;
    CHECK(c.extra(ObdExtra::Aftertreatment, 26000, d) && d.length == 10 && d.data[9] == 10);
    CHECK(c.extra(ObdExtra::ChargeAir, 26000, d) && d.length == 2);
    e.silent(0x018B); e.run(c, 26000, 26000 + ObdClient::EXTRA_TIMEOUT_MS + 100); CHECK(!c.extra(ObdExtra::Aftertreatment, 26000 + ObdClient::EXTRA_TIMEOUT_MS + 100, d));
    CHECK(c.isOnline(26000 + ObdClient::EXTRA_TIMEOUT_MS + 100));
}
static void refused_extras_rest_for_ten_minutes_and_lost_ones_shortly() {
    for (int mode = 0; mode < 3; ++mode) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setExtras(true); c.setBackground(true);
        if (mode == 0) e.nrc(0x018B, 0x12); else if (mode == 1) e.silent(0x018B); else e.nrc(0x018B, 0x21);
        e.run(c, 0, 120000); const int asked = countKey(0x018B);
        if (mode == 0) CHECK(asked == 1);
        else CHECK(asked >= 6 && asked <= 10); // three, then one after each rest
        CHECK(countKey(0x0110) > 8);
        const size_t n = sent.size(); e.data(0x018B, {1,1,1,1,1,1,1}); ObdExtraData d;
        if (mode != 0) { e.run(c, 120000, 145000); CHECK(c.extra(ObdExtra::Aftertreatment, 145000, d)); continue; }
        e.run(c, 120000, 590000); CHECK(countKey(0x018B, n) == 0);
        e.run(c, 590000, 640000); CHECK(c.extra(ObdExtra::Aftertreatment, 640000, d));
    }
}
// 7F 01 78: the ECU needs more time. The answer that follows is used; without one the value rests.
static void an_extra_that_asks_for_time_is_waited_for() {
    for (bool answers : {true, false}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setExtras(true); c.setBackground(true); e.nrc(0x018B, 0x78);
        uint32_t t = 0; while (countKey(0x018B) == 0 && t < 60000) { e.run(c, t, t + 1); ++t; }
        e.run(c, t, t + 100); t += 100; const size_t n = sent.size(); e.run(c, t, t + 100); t += 100; CHECK(sent.size() == n); // nothing else meanwhile
        ObdExtraData d;
        if (answers) { e.data(0x018B, {1,1,1,1,1,1,1}); rx(c, 0x7E8, {0x10,0x09,0x41,0x8B,1,1,1,1}, t); rx(c, 0x7E8, {0x21,1,1,1}, t + 5); CHECK(c.extra(ObdExtra::Aftertreatment, t + 5, d)); }
        else { e.run(c, t, t + 55000); CHECK(countKey(0x018B) == 1); e.run(c, t + 55000, t + 300000); CHECK(countKey(0x018B) >= 3 && countKey(0x018B) <= 6); CHECK(c.isOnline(t + 300000)); }
    }
}
static void extras_do_not_disturb_the_session() {
    // 7F to an extra must not reopen the session; another tester silences the extras too.
    sessionAllowed = true; reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setExtras(true); c.setBackground(true); c.setExtendedSession(true);
    e.nrc(0x018B, 0x7F); e.nrc(0x0169, 0x7E); e.run(c, 0, 60000);
    CHECK(countKey(OPEN) == 1); CHECK(c.session(60000) == ObdSession::Open);
    rx(c, 0x714, {0x02,0x3E,0x80}, 60000); const size_t n = sent.size(); for (uint32_t t = 60001; t < 64900; ++t) c.poll(t); CHECK(sent.size() == n);
    sessionAllowed = false;
}
// 22 14F5 is the only pressure on this car, so it is read with the other DPF values on
// every page, with the rpm at which it was read.
static void raw_pressure_is_read_like_the_other_dpf_values() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Egt, ObdFocus::Car, ObdFocus::Dpf}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setFocus(f); c.setBackground(true);
        e.run(c, 0, 30000); int gaps = 0; int16_t raw; uint32_t at;
        e.run(c, 30000, 150000, [&](uint32_t t) { gaps += !c.rawPressure(t, raw, at); });
        CHECK(gaps == 0);
    }
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setBackground(true); e.data(0x010C, {0x1F,0x40}); e.run(c, 0, 30000);
    float rpm = 0; CHECK(c.rawPressureRpm(rpm) && rpm == 2000);
    e.data(0x010C, {0x0C,0x80}); e.silent(did(0x14F5)); e.run(c, 30000, 40000);              // at idle now, the pressure is still the old one
    CHECK(c.rawPressureRpm(rpm) && rpm == 2000);
    ObdClient fresh; fresh.begin(fakeSend, 0); rx(fresh, 0x7E8, {0x05,0x62,0x14,0xF5,0x00,0x1A}, 1); CHECK(!fresh.rawPressureRpm(rpm));
}
static void raw_pressure_expires_by_mode() {
    const auto idle = [](ObdClient &c, uint32_t from, uint32_t to) { for (uint32_t t = from; t <= to; t += 1000) rx(c, 0x7E8, {0x03,0x41,0x05,0x82}, t); };
    reset(); ObdClient c; c.begin(fakeSend, 0); int16_t raw; uint32_t at; rx(c, 0x7E8, {0x05,0x62,0x14,0xF5,0x00,0x1A}, 0); idle(c, 1000, 15000);
    CHECK(c.rawPressure(14999, raw, at)); CHECK(!c.rawPressure(15000, raw, at));
    c.setBackground(true); CHECK(c.rawPressure(15000, raw, at)); c.setFocus(ObdFocus::Egt); CHECK(c.rawPressure(15000, raw, at));
    c.setFocus(ObdFocus::Dpf); CHECK(!c.rawPressure(15000, raw, at)); c.setFocus(ObdFocus::Car); CHECK(!c.rawPressure(15000, raw, at));
    c.setFocus(ObdFocus::None); idle(c, 16000, 60000); CHECK(c.rawPressure(59999, raw, at)); CHECK(!c.rawPressure(60000, raw, at));
}
// ---------------------------------------------------------------- Repeated implausible values
static void repeated_implausible_values_end_the_source() {
    // The source worked, then the ECU announces the sensor but sends FFFF.
    for (int on = 0; on < 2; ++on) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Egt); c.setBackground(on != 0); if (on) e.run(c, 0, 5000);
        e.data(0x017C, {0x03,0xFF,0xFF,0x0C,0x1C,0,0,0,0}); e.data(0x0178, {0x0D,0xFF,0xFF,0,0,0xFF,0xFF,0x0B,0xB8}); // 7C: only EGT 4 good; 78: only EGT 4 good
        e.run(c, on ? 5000 : 0, 30000);
        CHECK(stateOf(c, ObdSignal::Egt1, 30000) == ObdState::NoReply); CHECK(stateOf(c, ObdSignal::Egt3, 30000) == ObdState::NoReply);
        CHECK(shows(c, ObdSignal::Egt4, 30000, 270));
        CHECK(countKey(did(0x11B2)) == 1);                                        // the next source was tried
        // 78 and 7C are still requested for the other signals; a good value brings the signal back.
        e.data(0x017C, {0x03,0x0D,0x48,0x0C,0x1C,0,0,0,0}); e.run(c, 30000, 32000); CHECK(shows(c, ObdSignal::Egt3, 32000, 300));
    }
    // The next good source is used.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(ObdFocus::Dpf); e.run(c, 0, 5000);
    e.data(did(0x2609), {0x7F,0xFF}); e.data(did(0x208B), {0x00,0x64}); e.data(did(0x1ABE), {0x7F,0xFF}); e.data(0x017A, {0x01,0x7F,0xFF,0,0,0,0});
    e.data(did(0x406C), {0xFF,0xFF}); e.data(did(0x1ABA), {0xFF,0xFF}); e.run(c, 5000, 30000);
    CHECK(shows(c, ObdSignal::SootCalculated, 30000, 1)); CHECK(from(c, ObdSignal::SootCalculated, "22 208B"));
    for (ObdSignal s : {ObdSignal::SootMeasured, ObdSignal::DpfPressure, ObdSignal::AshMass, ObdSignal::DpfDistance}) CHECK(stateOf(c, s, 30000) == ObdState::NoReply);
    const size_t n = sent.size(); e.data(0x017A, {0x01,0x00,0x7B,0,0,0,0}); e.run(c, 30000, 600000);
    CHECK(countKey(0x017A, n) == 0);                                             // rest, as after a refusal
    e.run(c, 600000, 640000); CHECK(shows(c, ObdSignal::DpfPressure, 640000, 12.3));
    // Or immediately, if the good value is heard in another way.
    rx(c, 0x7E8, {0x05,0x62,0x1A,0xBE,0x01,0xF4}, 640000); CHECK(shows(c, ObdSignal::SootMeasured, 640000, 5));
}
static void briefly_implausible_values_do_no_harm() {
    // At ignition-on: 3.5 s of implausible values, however often they are requested, then good values.
    for (ObdFocus f : {ObdFocus::Dpf, ObdFocus::Egt}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; c.setFocus(f); const auto good = e.replies;
        e.data(0x0178, {0x0F,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}); e.data(0x017C, {0x03,0xFF,0xFF,0xFF,0xFF,0,0,0,0}); e.data(0x017A, {0x01,0x7F,0xFF,0,0,0,0});
        e.data(did(0x2609), {0x7F,0xFF}); e.data(did(0x1ABE), {0x7F,0xFF}); e.data(did(0x406C), {0xFF,0xFF}); e.data(did(0x1ABA), {0xFF,0xFF});
        e.run(c, 0, 3500); e.replies = good; e.run(c, 3500, 8000);
        CHECK(from(c, ObdSignal::Egt1, "01 78")); CHECK(from(c, ObdSignal::Egt3, "01 7C")); CHECK(shows(c, ObdSignal::Egt1, 8000, 300));
        if (f == ObdFocus::Dpf) {
            CHECK(from(c, ObdSignal::SootCalculated, "22 2609")); CHECK(from(c, ObdSignal::DpfPressure, "01 7A")); CHECK(from(c, ObdSignal::AshMass, "22 406C"));
            CHECK(from(c, ObdSignal::SootMeasured, "22 1ABE")); CHECK(from(c, ObdSignal::DpfDistance, "22 1ABA")); CHECK(shows(c, ObdSignal::DpfPressure, 8000, 12.3));
        }
    }
    // Only consecutive values count: one good value in between restarts the count.
    reset(); ObdClient c; c.begin(fakeSend, 0); rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, 0);
    for (uint32_t t = 3000; t < 60000; t += 9000) {
        rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x7F,0xFF}, t); rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x7F,0xFF}, t + 3000);
        CHECK(from(c, ObdSignal::SootCalculated, "22 2609"));
        rx(c, 0x7E8, {0x05,0x62,0x26,0x09,0x04,0xD2}, t + 6000); CHECK(shows(c, ObdSignal::SootCalculated, t + 6000, 12.34));
    }
}
// ---------------------------------------------------------------- The extended session
static std::vector<uint32_t> timesOf(const Ecu &e, uint32_t key) {
    std::vector<uint32_t> t; for (size_t i = 0; i < sent.size(); ++i) if (keyOf(sent[i]) == key) t.push_back(e.sentAt[i]); return t;
}
static int sessionFrames(size_t from = 0) { return countKey(OPEN, from) + countKey(KEEP, from) + countKey(CLOSE, from); }
struct Bench { // a client with the session on and an ECU
    ObdClient c; Ecu e;
    explicit Bench(bool on = true) {
        reset(); logLines.clear(); sessionAllowed = on; c.begin(fakeSend, 0); c.setLog(fakeLog); c.setBackground(true); c.setExtendedSession(on);
    }
    ~Bench() { sessionAllowed = false; }
    void engine(bool on) { if (on) e.data(0x010C, {0x0C,0x0A}); else e.data(0x010C, {0,0}); }
    ObdSession state(uint32_t t) const { return c.session(t); }
};
static void session_opens_and_is_kept_alive() {
    Bench b; b.e.run(b.c, 0, 60000);
    CHECK(b.state(60000) == ObdSession::Open); CHECK(countKey(OPEN) == 1); CHECK(countKey(CLOSE) == 0); CHECK(b.e.extended);
    CHECK(countLogged("Sesiune: deschisa") == 1);
    const auto keep = timesOf(b.e, KEEP); CHECK(keep.size() >= 27 && keep.size() <= 30);
    const auto open = timesOf(b.e, OPEN); CHECK(open[0] > 1000 && open[0] < 4000);
    for (size_t i = 0; i < keep.size(); ++i) { const uint32_t gap = keep[i] - (i ? keep[i - 1] : open[0]); CHECK(gap >= 1900 && gap <= 2400); }
    for (size_t i = 1; i < sent.size(); ++i) { // after 3E 80 another request is sent only after a short pause
        if (keyOf(sent[i - 1]) == KEEP) CHECK(b.e.sentAt[i] - b.e.sentAt[i - 1] >= 20);
    }
}
static void keep_alive_does_not_slow_the_requests() {
    for (ObdFocus focus : {ObdFocus::None, ObdFocus::Car, ObdFocus::Dpf, ObdFocus::Egt}) for (uint32_t latency : {10u, 30u, 45u, 60u}) {
        int rpm[2], all[2];
        for (int on = 0; on < 2; ++on) {
            Bench b(on != 0); b.c.setFocus(focus); b.e.latency = latency; b.e.run(b.c, 0, 120000);
            rpm[on] = countKey(0x010C); all[on] = static_cast<int>(sent.size()) - sessionFrames();
        }
        CHECK(rpm[1] >= rpm[0] * 98 / 100); CHECK(all[1] >= all[0] * 98 / 100);
    }
}
static void session_off_sends_none_of_its_frames() {
    Bench b(false); b.e.needs[did(0x2609)] = 0x7F; b.e.run(b.c, 0, 120000);
    CHECK(sessionFrames() == 0); CHECK(b.state(120000) == ObdSession::Off); CHECK(countLogged("Sesiune") == 0);
    ObdClient fresh; CHECK(fresh.session(0) == ObdSession::Off);       // off by default in the client
}
static void session_needs_a_running_engine() {
    Bench b; b.engine(false); b.e.run(b.c, 0, 30000); CHECK(sessionFrames() == 0); CHECK(b.state(30000) == ObdSession::Waiting);
    b.e.silent(0x010C); b.e.run(b.c, 30000, 60000); CHECK(sessionFrames() == 0);
    b.engine(true); b.e.run(b.c, 60000, 65000); CHECK(countKey(OPEN) == 1 && b.state(65000) == ObdSession::Open);
    Bench none; none.e.alive = false; none.e.run(none.c, 0, 120000); CHECK(sessionFrames() == 0);
}
static void refusal_is_shown_and_retried_rarely() {
    for (uint8_t nrc : {0x12, 0x22, 0x7F}) {
        Bench b; b.e.nrc(OPEN, nrc); b.e.run(b.c, 0, 300000);
        const auto open = timesOf(b.e, OPEN); CHECK(open.size() >= 6 && open.size() <= 8);
        CHECK(open[1] - open[0] >= 1900 && open[1] - open[0] <= 4000);
        for (size_t i = 3; i < open.size(); ++i) CHECK(open[i] - open[i - 1] >= 60000 && open[i] - open[i - 1] < 61000);
        CHECK(b.state(300000) == ObdSession::Refused); CHECK(b.c.sessionNrc() == nrc); CHECK(countKey(KEEP) == 0 && countKey(CLOSE) == 0);
        CHECK(countLogged("Sesiune: refuzata, NRC") == 1);
        CHECK(shows(b.c, ObdSignal::SootCalculated, 300000, 12.34)); CHECK(countKey(0x010C) > 2500);
        b.e.replies.erase(OPEN); b.e.run(b.c, 300000, 365000); CHECK(b.state(365000) == ObdSession::Open && b.c.sessionNrc() == 0);
    }
    Bench b; b.e.silent(OPEN); b.e.run(b.c, 0, 300000);                 // without a reply: just as rarely
    CHECK(countKey(OPEN) >= 6 && countKey(OPEN) <= 8); CHECK(b.state(300000) == ObdSession::Waiting); CHECK(countKey(0x010C) > 2500);
}
static void pending_78_on_open_is_waited_for() {
    Bench b; b.e.nrc(OPEN, 0x78); uint32_t t = 0; for (; countKey(OPEN) == 0; ++t) b.e.run(b.c, t, t + 1);
    b.e.run(b.c, t, t + 900); t += 900; const size_t n = sent.size(); CHECK(n > 0 && keyOf(sent[n - 1]) == OPEN); // nothing else meanwhile
    rx(b.c, 0x7E8, {0x06,0x50,0x03,0x00,0x32,0x01,0xF4}, t); CHECK(b.state(t) == ObdSession::Open);
    Bench s; s.e.nrc(OPEN, 0x78); bool offline = false; s.e.run(s.c, 0, 60000, [&](uint32_t u) { offline |= u > 3000 && !s.c.isOnline(u); });
    CHECK(!offline); CHECK(s.state(60000) != ObdSession::Open); CHECK(countKey(0x010C) > 450);
}
static void sources_refused_without_session_are_retried() {
    for (uint8_t nrc : {0x7F, 0x7E, 0x31}) {
        Bench b; b.c.setFocus(ObdFocus::Dpf);
        b.engine(false); for (uint16_t d : {0x2609,0x208B,0x114F}) { b.e.needs[did(d)] = nrc; b.e.data(did(d), {0x04,0xD2}); }
        b.e.run(b.c, 0, 20000); CHECK(stateOf(b.c, ObdSignal::SootCalculated, 20000) == (nrc == 0x31 ? ObdState::Unsupported : ObdState::NeedsSession));
        b.engine(true); b.e.run(b.c, 20000, 26000);
        CHECK(shows(b.c, ObdSignal::SootCalculated, 26000, 12.34)); CHECK(from(b.c, ObdSignal::SootCalculated, "22 2609"));
        CHECK(countKey(OPEN) == 1);
    }
}
static void lost_session_is_reopened_after_7f() {
    for (uint8_t nrc : {0x7F, 0x7E}) {
        Bench b; b.c.setFocus(ObdFocus::Dpf); b.e.needs[did(0x2609)] = nrc; b.e.run(b.c, 0, 10000); CHECK(shows(b.c, ObdSignal::SootCalculated, 10000, 12.34));
        for (uint32_t t = 10000; t < 100000; t += 30000) { // the ECU leaves the session by itself, three times
            b.e.extended = false; const int n = countKey(OPEN); b.e.run(b.c, t, t + 30000); CHECK(countKey(OPEN) == n + 1);
            CHECK(b.state(t + 30000) == ObdSession::Open); CHECK(shows(b.c, ObdSignal::SootCalculated, t + 30000, 12.34));
        }
    }
}
static void did_that_always_wants_another_session_does_not_loop() {
    Bench b; b.c.setFocus(ObdFocus::Dpf);
    for (uint16_t d : {0x2609,0x208B,0x114F,0x1ABE,0x208C,0x114E}) b.e.nrc(did(d), 0x7F);
    b.e.nrc(did(0x1ABA), 0x33);                                          // security access: unrelated to the session
    b.e.run(b.c, 0, 1800000);
    CHECK(countKey(OPEN) <= 8); CHECK(countKey(did(0x1ABA)) <= 5); CHECK(stateOf(b.c, ObdSignal::SootCalculated, 1800000) == ObdState::NeedsSession);
    const size_t n = sent.size(); b.e.run(b.c, 1800000, 2300000); CHECK(countKey(OPEN, n) == 0); CHECK(b.state(2300000) == ObdSession::Open);
}
static void ecu_lost_and_returned_is_reopened() {
    Bench b; b.e.run(b.c, 0, 10000); CHECK(b.state(10000) == ObdSession::Open);
    b.e.alive = false; b.e.run(b.c, 10000, 30000); b.e.extended = false; const size_t n = sent.size();
    CHECK(b.state(30000) == ObdSession::Waiting); b.e.run(b.c, 30000, 40000); CHECK(sessionFrames(n) == 0);
    b.e.alive = true; b.e.run(b.c, 40000, 50000); CHECK(countKey(OPEN, n) == 1); CHECK(b.state(50000) == ObdSession::Open); CHECK(countKey(CLOSE) == 0);
}
static void another_tester_silences_the_session() {
    for (uint32_t id : {0x7E0u, 0x700u, 0x7DFu, 0x710u}) for (int off = 0; off < 2; ++off) {
        Bench b; b.e.run(b.c, 0, 10000); CHECK(b.state(10000) == ObdSession::Open);
        size_t n = sent.size(); rx(b.c, id, {0x02,0x10,0x03}, 10000); b.e.due.clear(); CHECK(b.state(10000) == ObdSession::OtherTester);
        if (off) b.c.setExtendedSession(false);                          // the closing request is not sent either
        for (uint32_t t = 10000; t < 40000; t += 1000) { rx(b.c, id, {0x02,0x3E,0x80}, t); b.e.run(b.c, t, t + 1000); }
        CHECK(sent.size() == n);
        b.e.run(b.c, 40000, 43990); CHECK(sent.size() == n); b.e.run(b.c, 43990, 60000);
        if (off) CHECK(sessionFrames(n) == 0 && b.state(60000) == ObdSession::Off);
        else CHECK(countKey(OPEN, n) == 1 && countKey(CLOSE) == 0 && b.state(60000) == ObdSession::Open);
    }
}
static void tester_between_our_10_03_and_the_reply() {
    Bench b; uint32_t t = 0; for (; countKey(OPEN) == 0; ++t) b.e.run(b.c, t, t + 1);
    const size_t n = sent.size(); b.e.due.clear();
    rx(b.c, 0x7E0, {0x02,0x10,0x03}, t + 2);                             // VCDS requests the session too
    rx(b.c, 0x7E8, {0x06,0x50,0x03,0x00,0x32,0x01,0xF4}, t + 5);         // the reply to our request
    rx(b.c, 0x7E8, {0x06,0x50,0x03,0x00,0x32,0x01,0xF4}, t + 9);         // the reply to its own
    CHECK(b.state(t + 9) == ObdSession::OtherTester);
    b.e.run(b.c, t + 10, t + 4990); CHECK(sent.size() == n); CHECK(countLogged("Sesiune: deschisa") == 0);
    b.e.run(b.c, t + 4990, t + 15000); CHECK(countKey(OPEN, n) == 1 && countKey(CLOSE) == 0); CHECK(b.state(t + 15000) == ObdSession::Open);
}
static void switching_off_closes_once() {
    Bench b; b.e.run(b.c, 0, 10000); b.c.setExtendedSession(false); const size_t n = sent.size(); b.e.run(b.c, 10000, 60000);
    CHECK(countKey(CLOSE, n) == 1); CHECK(countKey(OPEN, n) == 0 && countKey(KEEP, n) == 0); CHECK(!b.e.extended); CHECK(b.state(60000) == ObdSession::Off);
    CHECK(countLogged("Sesiune: inchisa") == 1); CHECK(countKey(0x010C, n) > 400);
    b.c.setExtendedSession(true); b.e.run(b.c, 60000, 62000); CHECK(countKey(OPEN, n) == 1 && b.state(62000) == ObdSession::Open);
    // The reply to 10 01 is lost: otherwise our requests would keep the session open.
    b.e.silent(CLOSE); b.c.setExtendedSession(false); const size_t m = sent.size(); b.e.run(b.c, 62000, 120000); CHECK(countKey(CLOSE, m) == 3);
    // The reply to 10 03 was lost, so the session may be open: turning it off closes it.
    Bench u; u.e.silent(OPEN); u.e.run(u.c, 0, 5000); u.c.setExtendedSession(false); const size_t k = sent.size(); u.e.run(u.c, 5000, 20000);
    CHECK(countKey(CLOSE, k) == 1 && countKey(OPEN, k) == 0 && !u.e.extended);
    // After a clear refusal there is nothing to close.
    Bench r; r.e.nrc(OPEN, 0x12); r.e.run(r.c, 0, 5000); r.c.setExtendedSession(false); r.e.run(r.c, 5000, 20000); CHECK(countKey(CLOSE) == 0);
}
static void engine_off_closes_after_ten_seconds() {
    Bench b; b.e.run(b.c, 0, 10000); b.engine(false); b.e.run(b.c, 10000, 19500); CHECK(countKey(CLOSE) == 0 && b.state(19500) == ObdSession::Open);
    b.e.run(b.c, 19500, 21500); CHECK(countKey(CLOSE) == 1 && !b.e.extended); const size_t n = sent.size();
    b.e.run(b.c, 21500, 60000); CHECK(sessionFrames(n) == 0); CHECK(b.state(60000) == ObdSession::Waiting); CHECK(countKey(0x010C, n) > 300);
    b.engine(true); b.e.run(b.c, 60000, 63000); CHECK(countKey(OPEN, n) == 1 && b.state(63000) == ObdSession::Open);
    // Short stop (start-stop) and missing engine speed: it stays open.
    b.engine(false); b.e.run(b.c, 63000, 70000); b.engine(true); b.e.run(b.c, 70000, 75000);
    b.e.silent(0x010C); b.e.run(b.c, 75000, 120000); CHECK(countKey(CLOSE) == 1); CHECK(b.state(120000) == ObdSession::Open);
    b.engine(false); b.e.run(b.c, 120000, 125000); b.e.silent(0x010C); b.e.run(b.c, 125000, 140000); CHECK(countKey(CLOSE) == 1); // 0 unconfirmed
}
static void session_that_stops_the_normal_values_is_abandoned() {
    for (int kind : {0, 2}) for (ObdFocus focus : {ObdFocus::None, ObdFocus::Car, ObdFocus::Dpf}) {
        Bench b; b.c.setFocus(focus); b.e.mode01InSession = kind; float v; uint32_t missing = 0, longest = 0;
        b.e.run(b.c, 0, 600000, [&](uint32_t t) { if (t > 3000 && !b.c.value(ObdSignal::Rpm, t, v)) { if (++missing > longest) longest = missing; } else missing = 0; });
        CHECK(longest < 500); CHECK(countKey(OPEN) <= 5); CHECK(countKey(CLOSE) >= 2); CHECK(!b.e.extended);
        CHECK(b.state(600000) == ObdSession::Refused && b.c.sessionNrc() == 0);
    }
    // The ordinary requests take the ECU out of the session: no endless retries.
    Bench b; b.c.setFocus(ObdFocus::Dpf); b.e.mode01EndsSession = true; b.e.needs[did(0x2609)] = 0x7F; b.e.run(b.c, 0, 600000);
    CHECK(countKey(OPEN) <= 12); CHECK(countKey(0x010C) > 1500);
}
static void session_survives_refused_sends_and_millis_wrap() {
    reset(); attempts.clear(); sessionAllowed = true; ObdClient c; Ecu e; c.begin(refuseEverySecond, 0); c.setBackground(true); c.setExtendedSession(true);
    e.run(c, 0, 60000, [](uint32_t t) { clockMs = t; }); CHECK(c.session(60000) == ObdSession::Open); CHECK(countKey(OPEN) == 1); CHECK(countKey(KEEP) >= 20);
    reset(); const uint32_t start = 0xFFFFE000u; ObdClient w; Ecu x; x.requestMs = start; w.begin(fakeSend, start); w.setExtendedSession(true);
    for (uint32_t i = 0; i < 30000; ++i) x.run(w, start + i, start + i + 1);
    CHECK(w.session(start + 30000) == ObdSession::Open && countKey(OPEN) == 1 && countKey(KEEP) >= 11 && countKey(CLOSE) == 0); sessionAllowed = false;
}
static void learning_mode_logs_sessions_without_secrets() {
    reset(); logLines.clear(); ObdClient c; c.begin(fakeSend, 0); c.setLog(fakeLog); uint32_t t = 100;
    const auto next = [&]() { t += 1500; return t; };
    rx(c, 0x7E0, {0x02,0x10,0x03}, next()); rx(c, 0x7E8, {0x03,0x7F,0x10,0x78}, t + 1); rx(c, 0x7E8, {0x06,0x50,0x03,0x00,0x32,0x01,0xF4}, t + 2);
    CHECK(countLogged("VCDS: 10 03 -> 50 03 00 32 01 F4") == 1);
    rx(c, 0x7E0, {0x02,0x10,0x4F}, next()); rx(c, 0x7E8, {0x03,0x7F,0x10,0x12}, t + 2); CHECK(countLogged("VCDS: 10 4F -> NRC 12") == 1);
    for (int i = 0; i < 20; ++i) rx(c, 0x7E0, {0x02,0x3E,0x80}, next());
    CHECK(countLogged("VCDS: 3E 80") == 1);
    // Short, then long seed and key, after a read with several DIDs that was left open.
    rx(c, 0x7E0, {0x02,0x27,0x03}, next()); rx(c, 0x7E8, {0x06,0x67,0x03,0xDE,0xAD,0xBE,0xEF}, t + 2);
    rx(c, 0x7E0, {0x06,0x27,0x04,0xCA,0xFE,0xBA,0xBE}, next()); rx(c, 0x7E8, {0x03,0x7F,0x27,0x35}, t + 2);
    CHECK(countLogged("VCDS: 27 03 -> 67 03") == 1); CHECK(countLogged("VCDS: 27 04 -> NRC 35") == 1);
    rx(c, 0x7E0, {0x05,0x22,0x11,0x4F,0x11,0x4E}, next()); rx(c, 0x7E8, {0x10,0x0B,0x62,0x11,0x4F,0x04,0xD2,0x11}, t + 1); rx(c, 0x7E8, {0x21,0x4E,0xFE,0x0C}, t + 2);
    rx(c, 0x7E0, {0x02,0x27,0x11}, t + 20); rx(c, 0x7E8, {0x10,0x12,0x67,0x11,0xDE,0xAD,0xBE,0xEF}, t + 22); rx(c, 0x7E8, {0x21,0xDE,0xAD,0xBE,0xEF}, t + 23);
    rx(c, 0x7E0, {0x10,0x12,0x27,0x12,0xCA,0xFE,0xBA,0xBE}, t + 30); rx(c, 0x7E0, {0x21,0xCA,0xFE,0xBA,0xBE}, t + 31); rx(c, 0x7E8, {0x02,0x67,0x12}, t + 40);
    CHECK(countLogged("VCDS: 27 11 -> 67 11") == 1); CHECK(countLogged("VCDS: 27 12 -> 67 12") == 1);
    for (const char *secret : {"DE AD", "CA FE", "BA BE", "BE EF", "DE", "CA", "FE BA"}) {
        const std::string spaced = std::string(" ") + secret; int n = 0;
        for (auto &l : logLines) n += l.find(spaced) != std::string::npos && l.find("Sesiune") == std::string::npos;
        CHECK(n == 0);
    }
    // The first frame of the 27 request was lost: the continuations are not attached to the earlier read.
    rx(c, 0x7E0, {0x05,0x22,0x11,0x4F,0x11,0x4D}, next()); rx(c, 0x7E8, {0x10,0x0B,0x62,0x11,0x4F,0x04,0xD2,0x11}, t + 1); rx(c, 0x7E8, {0x21,0x4D,0xFE,0x0C}, t + 2);
    logLines.clear(); rx(c, 0x7E8, {0x10,0x12,0x67,0x11,1,2,3,4}, t + 3); rx(c, 0x7E8, {0x21,1,2,3,4}, t + 4); rx(c, 0x7E0, {0x21,1,2,3,4}, t + 5); CHECK(logLines.empty());
    // Dynamic definitions, short and long, one after another; then reading them.
    logLines.clear(); next();
    rx(c, 0x7E0, {0x04,0x2C,0x03,0xF2,0x00}, t); rx(c, 0x7E8, {0x04,0x6C,0x03,0xF2,0x00}, t + 2);
    rx(c, 0x7E0, {0x10,0x0C,0x2C,0x01,0xF2,0x00,0x11,0x4F}, t + 10); rx(c, 0x7E0, {0x21,0x01,0x02,0x11,0x4E,0x01,0x02}, t + 12); rx(c, 0x7E8, {0x04,0x6C,0x01,0xF2,0x00}, t + 20);
    rx(c, 0x7E0, {0x03,0x22,0xF2,0x00}, t + 30); rx(c, 0x7E8, {0x07,0x62,0xF2,0x00,1,2,3,4}, t + 35);
    CHECK(countLogged("7E0: 04 2C 03 F2 00") == 1); CHECK(countLogged("7E0: 10 0C 2C 01 F2 00 11 4F") == 1); CHECK(countLogged("7E0: 21 01 02 11 4E 01 02") == 1);
    CHECK(countLogged("7E8: 04 6C 01 F2 00") == 1); CHECK(countLogged("VCDS: 22 F200 -> 62 F200 01 02 03 04") == 1);
    // Other services (writing, routines) are not written and do not start the raw log.
    logLines.clear(); rx(c, 0x7E0, {0x10,0x20,0x2E,0xF1,0x99,1,2,3}, next()); rx(c, 0x7E0, {0x21,4,5,6}, t + 1); rx(c, 0x7E0, {0x04,0x31,0x01,0x02,0x03}, t + 5); CHECK(logLines.empty());
    // Repeated endlessly: the serial port is not flooded, short frames are not read past the end.
    const uint32_t from = t; for (int i = 0; i < 20000; ++i, ++t) {
        const uint8_t b = static_cast<uint8_t>(i); rx(c, 0x7E0, {0x02,0x10,b}, t); rx(c, 0x7E8, {0x02,0x50,b}, t); rx(c, 0x7E0, {0x02,0x27,b}, t); rx(c, 0x7E0, {0x04,0x2C,0x03,b,b}, t);
    }
    CHECK(logLines.size() <= (t - from) / 1000 * 30); CHECK(sent.empty());
}
// ---------------------------------------------------------------- V13: oil and consumption
static void oil_is_read_rarely_only_without_01_5c() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Dpf, ObdFocus::Egt, ObdFocus::Car}) {
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); e.data(did(0x11BE), {0x0E,0x0F}); // 3599 -> 86.8 C
        c.setFocus(f); c.setBackground(true); c.setExtras(true); e.run(c, 0, 30000); int lost = 0; const size_t n = sent.size();
        e.run(c, 30000, 90000, [&](uint32_t t) { float v; lost += !c.value(ObdSignal::OilTempUds, t, v); });
        CHECK(lost == 0); CHECK(shows(c, ObdSignal::OilTempUds, 90000, 86.8)); CHECK(from(c, ObdSignal::OilTempUds, "22 11BE"));
        CHECK(countKey(did(0x11BE), n) >= 2 && countKey(did(0x11BE), n) <= 6); CHECK(countKey(0x015C) == 0);
    }
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu g; g.data(did(0x11BE), {0x0E,0x0F}); d.setBackground(true); g.run(d, 0, 60000); // 01 5C is offered
    CHECK(countKey(did(0x11BE)) == 0); CHECK(countKey(0x015C) > 0);
}
static void refused_oil_rests_and_slow_oil_keeps_the_rpm() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setBackground(true); e.run(c, 0, 120000);
    CHECK(countKey(did(0x11BE)) == 1); CHECK(stateOf(c, ObdSignal::OilTempUds, 120000) == ObdState::Unsupported);
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu g; useCarMasks(g); g.nrc(did(0x11BE), 0x78); d.setBackground(true); int lost = 0; g.run(d, 0, 5000);
    g.run(d, 5000, 120000, [&](uint32_t t) { float v; lost += !d.value(ObdSignal::Rpm, t, v); }); CHECK(lost == 0);
    reset(); ObdClient h; h.begin(fakeSend, 0); Ecu k; useCarMasks(k); k.data(did(0x11BE), {0xFF,0xFF}); h.setBackground(true); k.run(h, 0, 90000);
    float v; CHECK(!h.value(ObdSignal::OilTempUds, 90000, v)); CHECK(stateOf(h, ObdSignal::OilTempUds, 90000) == ObdState::NoReply); // 6280 C
}
// What is on the screen comes more often, from the turns of the slow values: never from the rpm.
static void values_on_the_screen_come_often_without_slowing_the_rpm() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Car}) {
        uint32_t oldestShown = 0; int rpm[3] = {}, speed[3] = {}, others[3] = {}; const uint8_t wishes[3] = {0, OBD_WISH_CONSUMPTION | OBD_WISH_BOOST, OBD_WISH_CONSUMPTION | OBD_WISH_BOOST | OBD_WISH_EGT4};
        for (int w = 0; w < 3; ++w) {
            reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); e.data(0x0178, {0x07,0x0D,0x48,0x0B,0xB8,0x0C,0x1C,0,0}); e.data(did(0x10F9), {0x16,0xC7});
            c.setFocus(f); c.setBackground(true); c.setExtras(true); c.setWishes(wishes[w]);
            e.run(c, 0, 30000); const size_t n = sent.size(); int stale = 0; uint32_t oldest = 0;
            e.run(c, 30000, 90000, [&](uint32_t t) { float v; uint32_t at = 0;
                for (ObdSignal s : {ObdSignal::Rpm, ObdSignal::Speed, ObdSignal::CoolantTemp, ObdSignal::EngineLoad, ObdSignal::EcuVoltage, ObdSignal::AmbientPressure}) stale += !c.value(s, t, v);
                if (w == 0) return;
                for (ObdExtra x : {ObdExtra::AirFlow, ObdExtra::Lambda}) if (t - c.extraAtMs(x) > oldest) oldest = t - c.extraAtMs(x);
                for (ObdSignal s : {ObdSignal::EngineLoad, ObdSignal::ManifoldPressure}) { c.sample(s, t, v, at); if (t - at > oldest) oldest = t - at; }
                if (w == 2) { c.sample(ObdSignal::Egt4, t, v, at); if (t - at > oldest) oldest = t - at; } });
            CHECK(stale == 0); CHECK(oldest < (f == ObdFocus::None ? 2100u : 3300u)); if (oldest > oldestShown) oldestShown = oldest; rpm[w] = countKey(0x010C, n); speed[w] = countKey(0x010D, n); others[w] = countKey(0x018B, n) + countKey(0x0123, n) + countKey(0x0169, n);
            int gap = 0, worst = 0; for (size_t i = n; i < sent.size(); ++i) { const uint32_t k = keyOf(sent[i]); if (k == FC) continue; if (k == 0x010C) gap = 0; else if (++gap > worst) worst = gap; }
            CHECK(worst <= 3);
        }
        printf("  oldest value on the screen: %lu ms\n", static_cast<unsigned long>(oldestShown)); printf("  page %d, requests per minute: rpm %d, with wishes %d and %d; speed %d, %d, %d\n", static_cast<int>(f), rpm[0], rpm[1], rpm[2], speed[0], speed[1], speed[2]);
        for (int w = 1; w < 3; ++w) { CHECK(rpm[w] * 100 >= rpm[0] * 99); CHECK(speed[w] * 100 >= speed[0] * 99); CHECK(others[w] * 10 >= others[0] * 9); }
    }
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Car}) { // everything that can be chosen, on one page
        reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); e.data(0x0178, {0x07,0x0D,0x48,0x0B,0xB8,0x0C,0x1C,0,0}); e.data(did(0x10F9), {0x16,0xC7}); e.data(did(0x14F5), {0x00,0x0C});
        c.setFocus(f); c.setBackground(true); c.setExtras(true); c.setWishes(0xFF); e.run(c, 0, 60000); const size_t n = sent.size(); uint32_t oldest = 0; int lost = 0;
        e.run(c, 60000, 120000, [&](uint32_t t) { float v; uint32_t at = 0; for (ObdSignal s : {ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4, ObdSignal::EngineLoad, ObdSignal::ManifoldPressure, ObdSignal::CoolantTemp}) {
            if (!c.sample(s, t, v, at)) { ++lost; continue; } if (s != ObdSignal::CoolantTemp && t - at > oldest) oldest = t - at; } });
        printf("  everything chosen, page %d: oldest value %lu ms, rpm %d\n", static_cast<int>(f), static_cast<unsigned long>(oldest), countKey(0x010C, n));
        CHECK(lost == 0); CHECK(oldest < 5000); CHECK(countKey(0x010C, n) >= (f == ObdFocus::None ? 549 : 415));
    }
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu g; useCarMasks(g); g.silent(0x0134); d.setExtras(true); d.setWishes(OBD_WISH_CONSUMPTION); int lost = 0; g.run(d, 0, 5000);
    g.run(d, 5000, 120000, [&](uint32_t t) { float v; lost += !d.value(ObdSignal::CoolantTemp, t, v) || !d.value(ObdSignal::EcuVoltage, t, v); });
    CHECK(lost == 0); CHECK(countKey(0x0134) <= 3 + 120 / 15); CHECK(countKey(0x0110) > 40);
    reset(); ObdClient k; k.begin(fakeSend, 0); Ecu m; m.data(0x0140, {0,0,0,0}); m.data(0x0120, {0,0,0,0}); m.data(0x0100, {0x18,0x18,0x00,0x00}); // almost nothing offered
    k.setWishes(0xFF); m.run(k, 0, 20000); CHECK(countKey(0x0134) == 0); CHECK(countKey(0x010B) == 0); CHECK(countKey(0x010C) > 100);
}
// The warning lights of the water and of the battery must not wait for the fuel consumption.
static void warnings_are_not_delayed_by_the_screen() {
    for (ObdFocus f : {ObdFocus::None, ObdFocus::Car}) {
        uint32_t oldest[3] = {}; const uint8_t wishes[3] = {0, OBD_WISH_CONSUMPTION | OBD_WISH_BOOST, 0xFF};
        for (int w = 0; w < 3; ++w) {
            reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setFocus(f); c.setBackground(true); c.setExtras(true); c.setWishes(wishes[w]); e.run(c, 0, 30000);
            e.run(c, 30000, 120000, [&](uint32_t t) { float v; uint32_t at = 0; for (ObdSignal s : {ObdSignal::CoolantTemp, ObdSignal::EcuVoltage}) { CHECK(c.sample(s, t, v, at)); if (t - at > oldest[w]) oldest[w] = t - at; } });
        }
        printf("  page %d, oldest water or battery: %lu ms, with wishes %lu and %lu\n", static_cast<int>(f), static_cast<unsigned long>(oldest[0]), static_cast<unsigned long>(oldest[1]), static_cast<unsigned long>(oldest[2]));
        CHECK(oldest[1] < (f == ObdFocus::None ? 2600u : 3200u)); CHECK(oldest[2] < (f == ObdFocus::None ? 2600u : 3200u)); // 4.6 and 6 s without their own turn
    }
}
// A slow ECU: what was already on the screen does not disappear.
static void wishes_do_not_starve_a_slow_ecu() {
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); e.step = 130; e.latency = 60; c.setBackground(true); c.setExtras(true); c.setWishes(0xFF); e.run(c, 0, 130 * 400); int lost = 0;
    e.run(c, 130 * 400, 130 * 3000, [&](uint32_t t) { float v; for (ObdSignal s : {ObdSignal::Rpm, ObdSignal::Speed, ObdSignal::EngineLoad, ObdSignal::CoolantTemp, ObdSignal::ManifoldPressure, ObdSignal::EcuVoltage}) lost += !c.value(s, t, v); });
    CHECK(lost == 0);
}

// ---------------------------------------------------------------- V13.9: who the car is, and the other computers
static const char INVENTED_VIN[] = "TMBZZZNEZG0000000"; // no car has it
static std::vector<uint8_t> bytesOf(const char *text) { return std::vector<uint8_t>(text, text + strlen(text)); }
static std::string moduleText(const ObdClient &c, ObdModule m, uint32_t t) {
    ObdModuleData d; if (!c.module(m, t, 0, d)) return ""; return std::string(reinterpret_cast<const char *>(d.data), d.length);
}
struct Modules { Modules() { modulesAllowed = true; } ~Modules() { modulesAllowed = false; } };
static void the_car_says_who_it_is_once_and_nothing_else_changes() {
    Modules on; reset(); ObdClient plain; plain.begin(fakeSend, 0); Ecu p; useCarMasks(p); p.data(did(0x11BE), {0x0E,0x0F});
    plain.setBackground(true); plain.setExtras(true); p.run(plain, 0, 60000); const int rpmBefore = countKey(0x010C), all = static_cast<int>(sent.size()) - countKey(FC);
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); e.data(did(0x11BE), {0x0E,0x0F});
    e.data(did(0xF1AD), bytesOf("CRMB")); e.data(VIN, bytesOf(INVENTED_VIN));
    c.setBackground(true); c.setExtras(true); c.setModuleReads(true); uint8_t m20[4], m60[4]; CHECK(!c.masks(m20, m60));
    CHECK(c.moduleState(ObdModule::EngineCode) == ObdState::Waiting); int silent = 0;
    e.run(c, 0, 60000, [&](uint32_t t) { silent += c.otherTesterActive(t); });
    CHECK(countKey(did(0xF1AD)) == 1 && countKey(VIN) == 1 && silent == 0);
    CHECK(countTo(0x714) == 0 && countTo(0x7E1) == 0);          // this car gives the oil through the engine and has no gearbox computer
    CHECK(moduleText(c, ObdModule::EngineCode, 60000) == "CRMB" && moduleText(c, ObdModule::Vin, 60000) == INVENTED_VIN);
    CHECK(c.moduleState(ObdModule::Vin) == ObdState::Value);
    const uint8_t want20[4] = {0xA0,0x01,0xB8,0x01}, want60[4] = {0x02,0x80,0x03,0x01};
    CHECK(c.masks(m20, m60) && !memcmp(m20, want20, 4) && !memcmp(m60, want60, 4));
    // Two requests more in a minute, and the rest as before.
    CHECK(static_cast<int>(sent.size()) - countKey(FC) >= all - 2 && static_cast<int>(sent.size()) - countKey(FC) <= all + 2 && rpmBefore - countKey(0x010C) <= 2);
    for (size_t i = 0; i < sent.size(); ++i) if (keyOf(sent[i]) == VIN) CHECK(sent[i].id == 0x7DF);
    // Off, as it is by default: not one of them.
    reset(); ObdClient off; off.begin(fakeSend, 0); Ecu o; useAutomaticCar(o); o.gearbox = true; off.setBackground(true); o.run(off, 0, 120000);
    CHECK(countKey(did(0xF1AD)) == 0 && countKey(VIN) == 0 && countTo(0x714) == 0 && countTo(0x7E1) == 0 && off.gearboxAnswers());
}
static void a_refusal_is_not_asked_again_and_silence_only_a_few_times() {
    Modules on; reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useCarMasks(e); c.setBackground(true); c.setModuleReads(true);
    logLines.clear(); c.setLog(fakeLog); int lostRpm = 0;
    e.run(c, 0, 180000, [&](uint32_t t) { float v; lostRpm += t > 5000 && !c.value(ObdSignal::Rpm, t, v); });   // F1AD: NRC 31; the VIN: no answer
    CHECK(countKey(did(0xF1AD)) == 1 && c.moduleState(ObdModule::EngineCode) == ObdState::Unsupported);
    // Who the car is gets asked three times and then left alone until the next start: no trickle of requests.
    CHECK(countKey(VIN) == 3 && c.moduleState(ObdModule::Vin) == ObdState::NoReply && lostRpm == 0);
    CHECK(countLogged("MODUL: 7E0 22 F1AD -> NRC 31") == 1 && countLogged("MODUL: 7DF 09 02 -> fara raspuns") == 1);
    uint32_t first = 0, second = 0;
    for (size_t i = 0; i < sent.size(); ++i) if (keyOf(sent[i]) == VIN) { if (!first) first = e.sentAt[i]; else if (!second) second = e.sentAt[i]; }
    CHECK(second - first >= 5000 && second - first < 6000);
    // The ignition was off: asked once more.
    e.alive = false; e.run(c, 180000, 200000); e.alive = true; e.due.clear(); e.run(c, 200000, 260000);
    CHECK(countKey(did(0xF1AD)) == 2);
    // A code or a VIN of another length is not taken, and the request is not repeated.
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu g; useCarMasks(g); g.data(did(0xF1AD), bytesOf("CRM")); g.data(VIN, bytesOf("TMBZZZNEZG00000")); d.setModuleReads(true);
    g.run(d, 0, 60000); CHECK(countKey(did(0xF1AD)) == 1 && countKey(VIN) == 1 && moduleText(d, ObdModule::EngineCode, 60000).empty() && moduleText(d, ObdModule::Vin, 60000).empty());
    CHECK(d.moduleState(ObdModule::Vin) == ObdState::Unsupported);
    // A long answer for the engine code gets no flow control; a VIN longer than 17 neither.
    reset(); ObdClient l; l.begin(fakeSend, 0); Ecu h; useCarMasks(h); h.data(did(0xF1AD), bytesOf("CRMBX")); h.data(VIN, bytesOf("TMBZZZNEZG00000000")); l.setModuleReads(true);
    h.data(0x0178, {0x01,0x0D,0x48,0,0}); h.run(l, 0, 60000); CHECK(countKey(FC) == 0 && countKey(did(0xF1AD)) == 1 && countKey(VIN) == 1);
}
static void the_cluster_gives_the_oil_only_where_the_engine_has_none() {
    Modules on; reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useAutomaticCar(e); e.data(at(0x714, 0x202F), {0x90});
    c.setBackground(true); c.setExtras(true); c.setModuleReads(true); logLines.clear(); c.setLog(fakeLog); int silent = 0, lostRpm = 0;
    e.run(c, 0, 180000, [&](uint32_t t) { float v; silent += c.otherTesterActive(t); lostRpm += t > 5000 && !c.value(ObdSignal::Rpm, t, v); });
    ObdModuleData d; CHECK(c.module(ObdModule::ClusterOil, 180000, 15000, d) && d.length == 1 && d.data[0] == 0x90);
    CHECK(silent == 0 && lostRpm == 0 && countTo(0x714) >= 12 && countTo(0x714) <= 18 && countTo(0x7E1) == 0); // every 10 s, once 22 11BE was refused
    CHECK(countLogged("MODUL: 714 22 202F -> 62 202F 90") == 1);
    uint32_t last = 0; for (size_t i = 0; i < sent.size(); ++i) if (sent[i].id == 0x714) { if (last) CHECK(e.sentAt[i] - last >= 10000); last = e.sentAt[i]; }
    CHECK(!c.module(ObdModule::ClusterOil, 180000 + 20000, 15000, d)); // old
    // The engine gives it (22 11BE or 01 5C): the cluster is never asked.
    reset(); ObdClient own; own.begin(fakeSend, 0); Ecu g; useCarMasks(g); g.data(did(0x11BE), {0x0E,0x0F}); g.data(at(0x714, 0x202F), {0x90});
    own.setBackground(true); own.setModuleReads(true); g.run(own, 0, 120000); CHECK(countTo(0x714) == 0);
    reset(); ObdClient std5c; std5c.begin(fakeSend, 0); Ecu s; s.data(at(0x714, 0x202F), {0x90}); std5c.setBackground(true); std5c.setModuleReads(true);
    s.run(std5c, 0, 120000); CHECK(countTo(0x714) == 0);
}
static void the_gearbox_gives_the_gear_and_the_clutch_temperatures() {
    Modules on; reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useAutomaticCar(e); e.gearbox = true;
    e.data(at(0x7E1, 0x3816), {0x04}); e.data(at(0x7E1, 0x102B), {0x55}); e.data(at(0x7E1, 0x102C), {0x58});
    c.setBackground(true); c.setExtras(true); c.setModuleReads(true); e.run(c, 0, 10000); const size_t n = sent.size(); int old = 0, lostRpm = 0;
    e.run(c, 10000, 70000, [&](uint32_t t) { ObdModuleData d; float v; old += !c.module(ObdModule::Gear, t, 1500, d); lostRpm += !c.value(ObdSignal::Rpm, t, v); });
    ObdModuleData d; CHECK(c.gearboxAnswers() && old == 0 && lostRpm == 0);
    CHECK(c.module(ObdModule::Gear, 70000, 1500, d) && d.data[0] == 0x04 && c.module(ObdModule::Clutch1, 70000, 15000, d) && d.data[0] == 0x55);
    CHECK(c.module(ObdModule::Clutch2, 70000, 15000, d) && d.data[0] == 0x58);
    CHECK(countKey(at(0x7E1, 0x3816), n) >= 100 && countKey(at(0x7E1, 0x3816), n) <= 120);              // twice a second
    for (uint16_t id : {0x102B, 0x102C}) CHECK(countKey(at(0x7E1, id), n) >= 5 && countKey(at(0x7E1, id), n) <= 6);
    CHECK(countKey(0x010C, n) >= 250); // the rpm still comes at least four times a second
    // The same car without a gearbox computer on the bus: nothing is sent to 7E1.
    reset(); ObdClient manual; manual.begin(fakeSend, 0); Ecu g; useAutomaticCar(g); g.data(at(0x7E1, 0x3816), {0x04}); manual.setModuleReads(true); g.run(manual, 0, 60000);
    CHECK(countTo(0x7E1) == 0);
    // On the DPF page, which fills every free turn, the gear still comes.
    reset(); ObdClient page; page.begin(fakeSend, 0); Ecu h; useAutomaticCar(h); h.gearbox = true; h.data(at(0x7E1, 0x3816), {0x04});
    page.setFocus(ObdFocus::Dpf); page.setBackground(true); page.setModuleReads(true); h.run(page, 0, 60000); CHECK(countKey(at(0x7E1, 0x3816)) >= 90);
}
static void a_slow_or_strange_computer_never_silences_the_board() {
    Modules on;
    // Late by more than our wait: the answer is still taken and is not somebody else's tester.
    reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useAutomaticCar(e); e.gearbox = true; e.otherLatency = 400; e.data(at(0x7E1, 0x3816), {0x05}); e.data(at(0x714, 0x202F), {0x80});
    c.setBackground(true); c.setModuleReads(true); int silent = 0, lostRpm = 0;
    e.run(c, 0, 120000, [&](uint32_t t) { float v; silent += c.otherTesterActive(t); lostRpm += t > 5000 && !c.value(ObdSignal::Rpm, t, v); });
    ObdModuleData d; CHECK(silent == 0 && lostRpm == 0 && c.module(ObdModule::Gear, 120000, 0, d) && d.data[0] == 0x05 && c.module(ObdModule::ClusterOil, 120000, 0, d) && d.data[0] == 0x80);
    CHECK(countKey(at(0x7E1, 0x3816)) <= 30); // it never answered in time: three tries, then once a minute
    // A refusal ends it; "wait" followed by the value is a value.
    reset(); ObdClient r; r.begin(fakeSend, 0); Ecu g; useAutomaticCar(g); g.gearbox = true; g.nrc(at(0x7E1, 0x3816), 0x31); g.nrc(at(0x7E1, 0x102B), 0x78); g.nrc(at(0x714, 0x202F), 0x11);
    r.setBackground(true); r.setModuleReads(true); logLines.clear(); r.setLog(fakeLog); silent = 0;
    g.run(r, 0, 120000, [&](uint32_t t) { silent += r.otherTesterActive(t);
        if (t == 60000) g.data(at(0x7E1, 0x102B), {0x40}); });
    CHECK(silent == 0 && countKey(at(0x7E1, 0x3816)) == 1 && countTo(0x714) == 1 && r.moduleState(ObdModule::Gear) == ObdState::Unsupported);
    CHECK(countLogged("MODUL: 7E1 22 3816 -> NRC 31") == 1 && countLogged("MODUL: 714 22 202F -> NRC 11") == 1);
    CHECK(r.module(ObdModule::Clutch1, 120000, 0, d) && d.data[0] == 0x40);
    // An answer of another size, or a long one: unknown format, never asked again, and no flow control for it.
    reset(); ObdClient s; s.begin(fakeSend, 0); Ecu h; useAutomaticCar(h); h.gearbox = true; h.data(at(0x7E1, 0x3816), {0x05,0x06}); h.data(at(0x714, 0x202F), {1,2,3,4,5,6});
    s.setBackground(true); s.setModuleReads(true); silent = 0; h.run(s, 0, 120000, [&](uint32_t t) { silent += s.otherTesterActive(t); });
    CHECK(silent == 0 && countKey(at(0x7E1, 0x3816)) == 1 && countTo(0x714) == 1 && !s.module(ObdModule::Gear, 120000, 0, d) && !s.module(ObdModule::ClusterOil, 120000, 0, d));
    for (size_t i = 0; i < sent.size(); ++i) CHECK(sent[i].data[0] != 0x30 || sent[i].id == 0x7E0);
    // A refusal from the engine while the cluster is asked is not the cluster's answer.
    reset(); ObdClient n; n.begin(fakeSend, 0); Ecu k; useAutomaticCar(k); k.silent(at(0x714, 0x202F)); n.setBackground(true); n.setModuleReads(true);
    bool tried = false; k.run(n, 0, 120000, [&](uint32_t t) { if (!sent.empty() && sent.back().id == 0x714 && k.sentAt.back() == t && !tried) { tried = true; rx(n, 0x7E8, {0x03,0x7F,0x22,0x31}, t); } });
    CHECK(tried && countTo(0x714) >= 3 && n.moduleState(ObdModule::ClusterOil) != ObdState::Unsupported);
}
static void a_real_tester_on_those_computers_still_silences_the_board() {
    Modules on; reset(); ObdClient c; c.begin(fakeSend, 0); Ecu e; useAutomaticCar(e); e.gearbox = true; e.data(at(0x7E1, 0x3816), {0x05}); e.data(at(0x714, 0x202F), {0x80});
    c.setBackground(true); c.setModuleReads(true); e.run(c, 0, 60000); CHECK(!c.otherTesterActive(60000));
    // Its request to the cluster, then the cluster's answer about something we never asked.
    for (uint32_t id : {0x714u, 0x7E1u}) {
        const size_t n = sent.size(); const uint32_t t = e.sentAt.back() + 2000;
        rx(c, id, {0x03,0x22,0xF1,0x9E}, t); CHECK(c.otherTesterActive(t + 1)); e.due.clear();
        for (uint32_t i = t; i < t + 4000; ++i) c.poll(i);
        CHECK(sent.size() == n); e.seen = sent.size(); e.run(c, t + 4000, t + 12000); CHECK(sent.size() > n);
    }
    const uint32_t t = e.sentAt.back() + 9000; rx(c, 0x77E, {0x05,0x62,0xF1,0x9E,0x41,0x42}, t); CHECK(c.otherTesterActive(t + 1));
    // The cluster's answer with our identifier, but long after we asked: also a tester's.
    reset(); ObdClient d; d.begin(fakeSend, 0); Ecu g; useAutomaticCar(g); g.data(at(0x714, 0x202F), {0x80}); d.setBackground(true); d.setModuleReads(true); g.run(d, 0, 60000);
    uint32_t asked = 0; for (size_t i = 0; i < sent.size(); ++i) if (sent[i].id == 0x714) asked = g.sentAt[i];
    CHECK(asked != 0); rx(d, 0x77E, {0x04,0x62,0x20,0x2F,0x81}, asked + 5000); CHECK(d.otherTesterActive(asked + 5001));
    // While a tester works, nothing of ours goes to any computer.
    const size_t n = sent.size(); for (uint32_t i = asked + 5001; i < asked + 9000; ++i) { if (i % 500 == 0) rx(d, 0x700, {0x02,0x3E,0x80}, i); d.poll(i); }
    CHECK(sent.size() == n);
}
int main() {
    oil_is_read_rarely_only_without_01_5c(); refused_oil_rests_and_slow_oil_keeps_the_rpm(); values_on_the_screen_come_often_without_slowing_the_rpm(); warnings_are_not_delayed_by_the_screen(); wishes_do_not_starve_a_slow_ecu();
    first_request_matches_vcds_frame(); decodes_vcds_uds_rpm_passively(); discovery_then_polls_only_supported();
    background_traffic_is_not_ecu_signal(); silent_bus_probes_slowly(); yields_to_other_tester();
    yields_to_tester_on_other_modules(); slow_values_do_not_flicker(); stale_rpm_disappears_quickly();
    loss_of_signal_goes_offline_and_restarts_discovery(); optional_mask_timeout_does_not_block();
    rejects_malformed_and_foreign(); survives_millis_wrap_and_send_failure();
    missing_mask_is_retried_slowly_until_answered(); missing_mask_is_dropped_if_no_longer_offered();
    negative_mask_reply_does_not_block(); reader_clock_slightly_behind_is_fresh();
    refused_send_keeps_the_turn(); reply_delivered_inside_send_is_accepted();
    reading_of_mode01_signals(); decodes_every_did_passively();
    rejects_wrong_layout_and_implausible_passively(); pid78_example_from_documentation();
    dpf_page_uses_first_candidates(); egt_page_asks_only_temperatures();
    no_focus_means_v11_requests_only(); no_uds_while_offline();
    egt4_default_is_no_value_with_the_engine_stopped();
    pressure_is_signed_and_support_bits_matter(); unadvertised_pids_are_never_asked();
    late_mask_still_enables_standard_sources(); refused_candidates_are_tried_in_order();
    exhausted_sources_are_asked_again_after_ecu_returns(); busy_reply_is_retried_three_times();
    response_pending_waits_in_silence();
    slow_parameter_never_hides_the_main_values(); answer_later_than_our_wait_keeps_the_source();
    long_answer_later_than_our_wait_gets_no_flow_control(); negative_reply_belongs_to_pending_request_only();
    accepted_source_is_kept_after_silence(); passive_choice_is_dropped_if_ecu_refuses_us();
    foreign_long_reply_gets_no_flow_control(); long_reply_is_aborted_cleanly();
    long_reply_delivered_inside_send_is_accepted(); focus_shares_the_slots();
    car_page_reads_the_band_and_keeps_rpm_fast(); car_page_reads_boost_even_without_dpf_sources();
    page_values_come_back_quickly_after_switching();
    old_values_do_not_flicker_on_the_new_pages(); lost_slow_reply_is_asked_again_before_it_expires();
    log_describes_candidates_and_masks(); learning_mode_logs_what_vcds_reads();
    stuck_long_pid_does_not_block_forever(); late_answer_after_pending_keeps_the_masks();
    ecu_lost_while_pending_is_a_real_absence(); pending_reply_to_ordinary_pid_behaves_like_v11();
    background_reads_everything_slowly(); background_only_inserts_requests();
    background_can_be_stopped_and_needs_the_ecu(); background_values_expire_by_mode();
    old_values_survive_background_reading(); background_yields_to_overdue_speed();
    pending_source_in_background_keeps_the_main_screen(); background_round_survives_page_visits();
    background_rests_refused_sources(); dropping_one_candidate_keeps_the_retries_of_another();
    accepted_pid_waits_for_the_mask_after_return(); negative_reply_for_another_service_is_ignored();
    rpm_comes_at_least_every_fourth_request(); found_source_is_not_replaced_by_another();
    no_flow_control_for_long_did_or_after_a_tester(); ecu_that_refuses_everything_is_not_online();
    refusal_is_not_lost_when_the_source_changes_meanwhile(); background_repeats_a_lost_reply_at_the_next_turn();
    background_covers_what_the_open_page_does_not_ask(); newly_focused_page_never_shows_an_old_value();
    repeated_implausible_values_end_the_source(); briefly_implausible_values_do_no_harm();
    session_opens_and_is_kept_alive(); keep_alive_does_not_slow_the_requests(); session_off_sends_none_of_its_frames();
    session_needs_a_running_engine(); refusal_is_shown_and_retried_rarely(); pending_78_on_open_is_waited_for();
    sources_refused_without_session_are_retried(); lost_session_is_reopened_after_7f();
    did_that_always_wants_another_session_does_not_loop(); ecu_lost_and_returned_is_reopened();
    another_tester_silences_the_session(); tester_between_our_10_03_and_the_reply(); switching_off_closes_once();
    engine_off_closes_after_ten_seconds(); session_that_stops_the_normal_values_is_abandoned();
    session_survives_refused_sends_and_millis_wrap(); learning_mode_logs_sessions_without_secrets();
    extras_are_read_slowly_with_every_byte(); the_other_lambda_and_the_gearbox(); extras_do_not_slow_the_main_values_of_a_slow_ecu(); extras_are_off_by_default_and_need_the_masks();
    extras_of_unknown_length_are_kept_raw_and_expire(); refused_extras_rest_for_ten_minutes_and_lost_ones_shortly(); an_extra_that_asks_for_time_is_waited_for();
    air_and_lambda_come_every_four_seconds_one_after_the_other(); the_pressure_is_read_often_with_the_engine_stopped();
    study_values_are_read_and_the_main_ones_keep_their_rhythm(); study_stops_by_itself_when_the_ecu_is_slow_or_refuses();
    extras_do_not_disturb_the_session(); raw_pressure_is_read_like_the_other_dpf_values(); raw_pressure_expires_by_mode();
    short_frames_are_not_read_past_the_end();
    the_car_says_who_it_is_once_and_nothing_else_changes(); a_refusal_is_not_asked_again_and_silence_only_a_few_times();
    the_cluster_gives_the_oil_only_where_the_engine_has_none(); the_gearbox_gives_the_gear_and_the_clutch_temperatures();
    a_slow_or_strange_computer_never_silences_the_board(); a_real_tester_on_those_computers_still_silences_the_board();
    one_byte_pids_do_not_read_past_the_frame(); // last: with the faulty code it stops the program
    printf(failures ? "%d FAILED\n" : "ALL PASSED\n", failures); return failures != 0;
}
