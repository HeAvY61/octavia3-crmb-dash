// PC tests: g++ -std=c++17 -Wall -Wextra tests/test_vcds_listener.cpp src/obd/vcds_listener.cpp -o test_vcds
// The tests/ folder is not compiled by Arduino. What the learning log writes about another tester.
#include "../src/obd/vcds_listener.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static std::vector<std::string> lines;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Bus {
    obd::VcdsListener listener;
    Bus() { lines.clear(); listener.setLog([](const char *line) { lines.push_back(line); }); }
    void ask(std::vector<uint8_t> d, uint32_t t) { d.resize(8, 0xAA); listener.request(d.data(), 8, t); }
    void answer(std::vector<uint8_t> d, uint32_t t) { d.resize(8, 0xAA); listener.reply(d.data(), 8, t); }
};
static bool wrote(const char *text) {
    for (const std::string &l : lines) if (l == text) return true;
    return false;
}

static void a_read_and_its_answer() {
    Bus b;
    b.ask({0x03, 0x22, 0x11, 0x4F}, 1000); b.answer({0x05, 0x62, 0x11, 0x4F, 0x04, 0xD2}, 1010);
    CHECK(lines.size() == 1 && wrote("VCDS: 22 114F -> 62 114F 04 D2"));
    b.ask({0x03, 0x22, 0x26, 0x09}, 1100); b.answer({0x03, 0x7F, 0x22, 0x78}, 1110); b.answer({0x03, 0x7F, 0x22, 0x31}, 1200);
    CHECK(lines.size() == 2 && wrote("VCDS: 22 2609 -> NRC 31")); // 78 only means "wait"
    b.ask({0x03, 0x22, 0x10, 0xF9}, 1300); b.ask({0x03, 0x22, 0x11, 0x4F}, 2000);
    CHECK(wrote("VCDS: 22 10F9 -> fara raspuns"));
}
static void the_same_answer_is_written_once() {
    Bus b;
    for (uint32_t t = 0; t < 60000; t += 100) { b.ask({0x03, 0x22, 0x11, 0x4F}, t); b.answer({0x05, 0x62, 0x11, 0x4F, 0x04, 0xD2}, t + 10); }
    CHECK(lines.size() == 1);
    for (uint32_t t = 60000; t < 70000; t += 100) { b.ask({0x03, 0x22, 0x11, 0x4F}, t); b.answer({0x05, 0x62, 0x11, 0x4F, 0x04, static_cast<uint8_t>(t / 100)}, t + 10); }
    CHECK(lines.size() > 10 && lines.size() <= 22); // a new value at most every 500 ms
}
// 27: only the function and the result. Every byte of the seed and of the key is different here.
static void seed_and_key_never_reach_the_log() {
    Bus b;
    b.ask({0x02, 0x27, 0x03}, 0); b.answer({0x06, 0x67, 0x03, 0xE1, 0xE2, 0xE3, 0xE4}, 10);       // short
    b.ask({0x06, 0x27, 0x04, 0xE5, 0xE6, 0xE7, 0xE8}, 20); b.answer({0x02, 0x67, 0x04}, 30);
    b.ask({0x02, 0x27, 0x11}, 40); b.answer({0x10, 0x12, 0x67, 0x11, 0xE1, 0xE2, 0xE3, 0xE4}, 50); // long
    b.answer({0x21, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB}, 52); b.answer({0x22, 0xEC, 0xED}, 54);
    b.ask({0x10, 0x12, 0x27, 0x12, 0xE1, 0xE2, 0xE3, 0xE4}, 60); b.ask({0x21, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB}, 62);
    b.answer({0x03, 0x7F, 0x27, 0x35}, 70);
    CHECK(wrote("VCDS: 27 03 -> 67 03") && wrote("VCDS: 27 04 -> 67 04") && wrote("VCDS: 27 11 -> 67 11") && wrote("VCDS: 27 12 -> NRC 35"));
    CHECK(lines.size() == 4);
    for (const std::string &l : lines) CHECK(l.find(" E") == std::string::npos);
}
static void other_services_are_not_written() {
    Bus b;
    for (uint8_t service : {0x2E, 0x2F, 0x31, 0x14, 0x11, 0x19}) { b.ask({0x04, service, 0x01, 0x02, 0x03}, 0); b.answer({0x03, static_cast<uint8_t>(service | 0x40), 0x01, 0x02}, 5); }
    CHECK(lines.empty());
    b.ask({0x02, 0x3E, 0x80}, 10); b.ask({0x02, 0x3E, 0x80}, 2000);
    CHECK(lines.size() == 1 && wrote("VCDS: 3E 80")); // only the first one
}
static void without_a_log_nothing_happens() {
    obd::VcdsListener silent;
    const uint8_t f[8] = {0x03, 0x22, 0x11, 0x4F, 0, 0, 0, 0};
    silent.request(f, 8, 0); silent.reply(f, 8, 1);
}

int main() {
    a_read_and_its_answer(); the_same_answer_is_written_once(); seed_and_key_never_reach_the_log(); other_services_are_not_written(); without_a_log_nothing_happens();
    printf(failures ? "%d FAILED\n" : "ALL PASSED\n", failures);
    return failures != 0;
}
