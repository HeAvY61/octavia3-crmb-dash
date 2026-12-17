// PC test: g++ -std=c++17 -Wall -Wextra tests/test_listen_mode.cpp src/listen_mode.cpp src/obd/*.cpp -o test_listen
// The real ObdClient against a simulated ECU and a CAN driver that needs time to change its mode.
#include "../src/listen_mode.h"
#include <cstdio>
#include <cstring>
#include <deque>
#include <random>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Frame { uint32_t at, id; uint8_t d[8]; };
static uint32_t now, modeAt; static bool listenAsked, listenReal;
static std::deque<Frame> bus; static std::vector<Frame> sent;
static bool ecuAlive, ecuSession, answerClose; static uint32_t testerAt; static int illegal;

static void reply(std::initializer_list<uint8_t> d) { Frame f{now + 8, 0x7E8, {}}; size_t i = 0; for (uint8_t v : d) f.d[i++] = v; bus.push_back(f); }
static bool sendFrame(uint32_t id, const uint8_t *d, uint8_t) {
    // As CanManager::transmit(): refused from the request on. A call at all is a fault of the controller.
    if (listenAsked || listenReal) { ++illegal; return false; }
    Frame f{now, id, {}}; memcpy(f.d, d, 8); sent.push_back(f);
    if (!ecuAlive) return true;
    if (d[1] == 0x10) { if (d[2] == 1 && !answerClose) return true; ecuSession = d[2] == 3; reply({6, 0x50, d[2], 0, 0x32, 1, 0xF4}); }
    else if (d[1] == 1 && d[2] == 0) reply({6, 0x41, 0, 0x98, 0x3B, 0xA0, 0x13});
    else if (d[1] == 1 && d[2] == 0x0C) reply({4, 0x41, 0x0C, 0x0C, 0x0A});
    else if (d[1] == 1) reply({3, 0x41, d[2], 100});
    else if (d[1] == 0x22) reply({3, 0x7F, 0x22, 0x31});
    return true;
}
static void setListen(bool on) { listenAsked = on; modeAt = now + 15; }
static bool ready() { return listenAsked == listenReal; }

struct Rig {
    ObdClient client; ListenMode mode; bool wish = true;
    Rig() {
        now = 1000; listenAsked = listenReal = false; bus.clear(); sent.clear(); ecuAlive = true; ecuSession = false;
        answerClose = true; testerAt = 0; illegal = 0;
        client.begin(sendFrame, now); client.setExtendedSession(true); mode.begin(client, setListen, ready);
    }
    void step() {
        ++now;
        if (listenAsked != listenReal && now >= modeAt) listenReal = listenAsked;
        if (testerAt != 0 && now % 40 == 0) { Frame f{now, 0x7E0, {3, 0x22, 0xF4, 0x0C}}; bus.push_back(f); }
        while (!bus.empty() && bus.front().at <= now) { const Frame f = bus.front(); bus.pop_front(); client.onFrame(f.id, false, f.d, 8, now); }
        if (mode.poll(now, wish)) client.poll(now);
    }
    void run(uint32_t ms) { while (ms-- > 0) step(); }
    void until(ListenState s, uint32_t limit) { for (uint32_t i = 0; i < limit && mode.state() != s; ++i) step(); }
};
static int count(uint8_t type) { int n = 0; for (const Frame &f : sent) n += f.d[1] == 0x10 && f.d[2] == type; return n; }

static void closes_the_session_first() {
    Rig r; r.run(8000); CHECK(ecuSession && r.client.session(now) == ObdSession::Open);
    r.mode.request(true); CHECK(r.mode.active()); r.until(ListenState::Entering, 3000);
    CHECK(!ecuSession && count(1) == 1); CHECK(sent.back().d[1] == 0x10 && sent.back().d[2] == 1); // the last frame
    r.until(ListenState::Listening, 100); CHECK(listenReal);
    const size_t before = sent.size(); r.run(60000); CHECK(sent.size() == before && illegal == 0);
    r.mode.request(false); r.run(100); CHECK(r.mode.state() == ListenState::Normal && !r.mode.active() && !listenReal);
    r.run(8000); CHECK(r.client.isOnline(now) && ecuSession && r.client.session(now) == ObdSession::Open); CHECK(illegal == 0);
}
static void without_a_session() {
    Rig r; r.wish = false; r.client.setExtendedSession(false); r.run(5000); r.mode.request(true); r.until(ListenState::Listening, 700);
    CHECK(listenReal && count(1) == 0); r.mode.request(false); r.run(9000); CHECK(count(3) == 0 && r.client.isOnline(now));
}
static void silent_ecu_or_lost_answer() {
    { Rig r; ecuAlive = false; r.run(5000); r.mode.request(true); r.until(ListenState::Listening, 700); CHECK(listenReal && count(1) == 0); }
    { Rig r; r.run(8000); answerClose = false; r.mode.request(true); r.until(ListenState::Listening, ListenMode::CLOSE_TIMEOUT_MS + 50);
      CHECK(listenReal && count(1) >= 1 && count(1) <= 3); const size_t n = sent.size(); r.run(20000); CHECK(sent.size() == n && illegal == 0); }
    { Rig r; r.run(8000); ecuAlive = false; r.mode.request(true); r.until(ListenState::Listening, ListenMode::CLOSE_TIMEOUT_MS + 50); CHECK(listenReal); }
}
static void another_tester() {
    Rig r; r.run(8000); testerAt = now; r.run(200); const size_t n = sent.size();
    r.mode.request(true); r.until(ListenState::Listening, 50); CHECK(listenReal && sent.size() == n); // not even 10 01
    r.run(30000); r.mode.request(false); r.run(5000); CHECK(r.mode.state() == ListenState::Normal && sent.size() == n); // still silent after return
    testerAt = 0; r.run(4000); CHECK(sent.size() == n); r.run(9000); CHECK(sent.size() > n && r.client.session(now) == ObdSession::Open); CHECK(illegal == 0);
}
static void every_moment() { // the button pressed again at any time, with any ECU
    std::mt19937 rnd(7);
    for (int i = 0; i < 400; ++i) {
        Rig r; r.wish = rnd() % 4 != 0; r.client.setExtendedSession(r.wish); ecuAlive = rnd() % 5 != 0; r.run(rnd() % 9000); bool on = false;
        for (int k = 0; k < 12; ++k) {
            if (rnd() % 5 == 0) testerAt = testerAt != 0 ? 0 : now;
            if (rnd() % 8 == 0) ecuAlive = !ecuAlive;
            answerClose = rnd() % 6 != 0; on = !on; r.mode.request(on); r.run(rnd() % 3 == 0 ? rnd() % 4000 : rnd() % 60);
        }
        r.mode.request(true); r.run(2000); CHECK(r.mode.state() == ListenState::Listening && listenReal);
        const size_t n = sent.size(); r.run(3000); CHECK(sent.size() == n);
        testerAt = 0; ecuAlive = true; answerClose = true; r.mode.request(false); r.run(20000);
        CHECK(r.mode.state() == ListenState::Normal && r.client.isOnline(now) && (r.client.session(now) == ObdSession::Open) == r.wish); CHECK(illegal == 0);
    }
}

int main() {
    closes_the_session_first(); without_a_session(); silent_ecu_or_lost_answer(); another_tester(); every_moment();
    printf("listen_mode: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
