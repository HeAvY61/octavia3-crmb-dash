// PC test: g++ -std=c++17 -Wall -Wextra tests/test_firmware_update.cpp src/net/firmware_update.cpp src/net/sha256.cpp -o test_update
// Not compiled by Arduino. The update steps with a simulated memory, and "the engine is stopped".
#include "../src/engine_state.h"
#include "../src/net/firmware_update.h"
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include "fakes/memory_http.h"

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static bool is(const char *got, const char *want) { return want == nullptr ? got == nullptr : got != nullptr && strcmp(got, want) == 0; }

struct Memory final : FirmwareSlot {
    std::string data; bool held = false, starts = false, misuse = false, full = false, badProgram = false; int installs = 0; // installs: the flash was written
    std::function<void()> during = []() {};
    uint32_t room() override { return 0x300000; }
    char *hold(uint32_t bytes) override { if (held) misuse = true; starts = false; if (full) return nullptr; held = true; data.assign(bytes, 0); return &data[0]; }
    bool install(uint32_t bytes) override { if (!held || bytes != data.size()) misuse = true; ++installs; during(); return starts = !badProgram; }
    void letGo() override { if (!held) misuse = true; held = false; }
};
static std::string sha(const std::string &text) { Sha256 h; uint8_t o[32]; char x[SHA256_TEXT]; h.update(text.data(), text.size()); h.finish(o); hexText(o, 32, x); return x; }
static std::string program(const char *version = "V13.7", const char *board = "ws-s3-lcd-5b", size_t before = 5000) {
    return std::string(before, '\x11') + "OCTAVIA3-OCTAVIA3-DASH;board=" + board + ";version=" + version + ";" + std::string(70000, '\x22');
}
static int engineStopsAfter = 1 << 30;
static bool off(void *) { return engineStopsAfter-- > 0; }
struct Rig {
    Memory m; FirmwareUpdate u; std::string p = program();
    Rig() { u.begin(m, "V13.6", false); }
    const char *offer(const char *version = "V13.7", const char *board = "ws-s3-lcd-5b", bool engineOff = true, uint32_t now = 0) { return u.offer(version, board, static_cast<uint32_t>(p.size()), sha(p).c_str(), engineOff, now); }
    const char *send(const std::string &body, uint32_t now = 0) { MemoryHttp h("PUT", "/v1/update", body); return u.receive(h, off, nullptr, now); }
    UpdateState state(uint32_t now = 0) { return u.view(now).state; }
};

static void the_good_way() {
    Rig r; CHECK(r.state() == UpdateState::None && is(r.send(r.p), "confirm") && r.m.data.empty());
    CHECK(is(r.offer(), nullptr) && r.state() == UpdateState::Offered && is(r.u.view(0).version, "V13.7") && is(r.send(r.p), "confirm"));
    char sum[SHA256_TEXT]; CHECK(!r.u.expected(sum, 0)); r.u.answer(true, 0); CHECK(r.state() == UpdateState::Accepted && r.u.expected(sum, 0) && sha(r.p) == sum);
    UpdateState seen = UpdateState::None; r.m.during = [&]() { seen = r.state(); }; // the screen must know before the flash is touched
    CHECK(is(r.send(r.p), nullptr) && r.m.starts && r.m.data == r.p && r.m.installs == 1 && !r.m.held && !r.m.misuse && seen == UpdateState::Writing);
    CHECK(r.state() == UpdateState::Writing && r.u.view(0).received == r.p.size()); // it waits for the restart
    CHECK(is(r.offer(), "taken")); r.u.cancel(); CHECK(r.state() == UpdateState::Writing && is(updateStateName(UpdateState::Writing), "writing"));
    FirmwareUpdate next; next.begin(r.m, "V13.7", true); CHECK(next.view(0).state == UpdateState::Trial && is(next.view(0).version, "V13.7"));
    CHECK(is(next.offer("V13.8", "ws-s3-lcd-5b", 5, sha("").c_str(), true, 0), "taken")); next.cancel(); CHECK(next.view(1 << 30).state == UpdateState::Trial);
    next.kept(); CHECK(next.view(0).state == UpdateState::None); CHECK(is(updateStateName(UpdateState::Trial), "trial") && is(updateStateName(UpdateState::None), "none"));
}
static void refusals() {
    Rig r; CHECK(is(r.offer("V13.7", "another-board"), "board") && is(r.offer("V13.7", "ws-s3-lcd-5b", false), "engine") && r.state() == UpdateState::None);
    for (const char *bad : {"", "13.7", "V", "Vx", "V13.7;x", "V13 7", "V1234567890123456", "V13.7\n"}) CHECK(is(r.offer(bad), "request"));
    CHECK(is(r.u.offer("V1", "ws-s3-lcd-5b", 0x300001, sha("").c_str(), true, 0), "large") && is(r.u.offer("V1", "ws-s3-lcd-5b", 0, sha("").c_str(), true, 0), "request") && is(r.u.offer("V1", "ws-s3-lcd-5b", 5, "abc", true, 0), "request"));
    CHECK(is(r.offer("V123456789012345"), nullptr)); r.u.answer(false, 0); CHECK(r.state() == UpdateState::Refused); r.u.answer(true, 0); CHECK(r.state() == UpdateState::Refused);
    r.offer(); r.u.cancel(); CHECK(r.state() == UpdateState::None); r.u.answer(true, 0); CHECK(r.state() == UpdateState::None);
    r.offer("V13.7", "ws-s3-lcd-5b", true, 0xFFFFFF00u); CHECK(r.state(0xFFFFFF00u + 299999) == UpdateState::Offered && r.state(0xFFFFFF00u + 300000) == UpdateState::None);
    r.offer(); r.u.answer(true, 1000); CHECK(r.state(60999) == UpdateState::Accepted && r.state(61000) == UpdateState::None && is(r.send(r.p, 61000), "confirm"));
    FirmwareUpdate none; CHECK(is(none.offer("V1", "ws-s3-lcd-5b", 5, sha("").c_str(), true, 0), "large"));
}
static void what_arrives_wrong() { // nothing of it is ever started, and the next one works
    Rig r; const auto again = [&]() { r.offer(); r.u.answer(true, 0); };
    again(); std::string bad = r.p; bad[40000] ^= 1; CHECK(is(r.send(bad), "damaged") && r.state() == UpdateState::Failed && !r.m.starts && !r.m.held);
    again(); CHECK(is(r.send(r.p.substr(1)), "request") && r.state() == UpdateState::Accepted && !r.m.starts);
    { MemoryHttp h("PUT", "/v1/update", r.p); h.cutAfter = 30000; CHECK(is(r.u.receive(h, off, nullptr, 0), "damaged") && !r.m.starts && !r.m.held); }
    again(); engineStopsAfter = 5; CHECK(is(r.send(r.p), "engine") && !r.m.starts && r.state() == UpdateState::Failed); engineStopsAfter = 1 << 30;
    { // the engine starts exactly when everything is here: still nothing is written
        int asked = 0; for (size_t left = r.p.size(); left > 0; ++asked) left -= std::min<size_t>(left, 1460);
        again(); engineStopsAfter = asked; CHECK(is(r.send(r.p), "engine")); engineStopsAfter = 1 << 30;
    }
    CHECK(r.m.installs == 0); // none of these has touched the flash
    again(); r.m.full = true; CHECK(is(r.send(r.p), "large") && !r.m.starts && r.state() == UpdateState::Failed); r.m.full = false;
    again(); r.m.badProgram = true; CHECK(is(r.send(r.p), "damaged") && !r.m.starts && !r.m.held && r.state() == UpdateState::Failed); r.m.badProgram = false;
    for (const std::string &other : {program("V13.8"), program("V13.7", "another-board"), std::string(9000, 'x')}) { // the announcement lies
        r.p = other; again(); CHECK(is(r.send(r.p), "board") && !r.m.starts && r.m.installs == 1);
    }
    r.p = program(); again(); CHECK(is(r.send(r.p), nullptr) && r.m.starts && !r.m.misuse);
}
static void the_text_is_found_wherever_it_is_cut() {
    for (size_t before = 4040; before < 4110; ++before) { Rig r; r.p = program("V13.7", "ws-s3-lcd-5b", before); r.offer(); r.u.answer(true, 0); CHECK(is(r.send(r.p), nullptr)); }
    TextFinder f; f.begin("aabaaab"); f.read("aabaab", 6); CHECK(!f.found()); f.read("aaab", 4); CHECK(f.found()); f.begin("ab"); CHECK(!f.found());
}
static void engine() {
    const auto after = [](EngineWatch w, uint32_t now, uint32_t silent, bool can = true) { w.update(now, false, 0, can, silent); return w.off(); };
    EngineWatch w; CHECK(!w.off() && !after(w, 60000, 60000, false) && after(w, 60000, 30000) && !after(w, 60000, 29999)); // the CAN does not work; a parked car, its bus asleep
    w.update(1000, true, 800, true, 10); CHECK(!w.off() && !after(w, 3000, 2000) && !after(w, 61000, 60000) && after(w, 700000, 600000)); // a broken wire on the road
    w.update(2000, true, 0, true, 10); CHECK(w.off() && after(w, 6999, 10) && !after(w, 7001, 10) && after(w, 7001, 5000)); // one reading missed; then Listening: others speak; then parked
    w.update(0xFFFFFF00u, true, 0, true, 0); CHECK(after(w, 0x00000100u, 0x200)); w.update(0x200, true, 780, true, 0); CHECK(!w.off());
}
int main() {
    the_good_way(); refusals(); what_arrives_wrong(); the_text_is_found_wherever_it_is_cut(); engine();
    printf("firmware_update: %d checks, %d failures\n", checks, failures); return failures != 0;
}
