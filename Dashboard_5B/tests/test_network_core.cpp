// PC test: g++ -std=c++17 -Wall -Wextra tests/test_network_core.cpp src/net/network_core.cpp src/net/api.cpp src/net/access.cpp src/net/firmware_update.cpp src/net/sha256.cpp src/net/wifi_link.cpp src/net/net_store.cpp src/log_format.cpp src/can_capture.cpp src/screen_shot.cpp src/obd_extra.cpp -o test_network_core
// Not compiled by Arduino. The network as a whole: the wishes of the interface, the server, the time, the paired PC
// and what may never be written anywhere.
#include "fakes/fake_net.h"
#include "fakes/memory_http.h"
#include <cstdio>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static uint32_t at(int y, int mo, int d, int h, int mi) { CalendarTime c; c.year = static_cast<uint16_t>(y); c.month = static_cast<uint8_t>(mo); c.day = static_cast<uint8_t>(d); c.hour = static_cast<uint8_t>(h); c.minute = static_cast<uint8_t>(mi); return secondsSince2000(c); }
static int64_t zeroUs() { return 0; }

struct Rig {
    uint32_t t = 0xFFFFF000u; FakeNet f; sdlog::LogReader reader; CanCapture capture; std::vector<CaptureCell> usb = std::vector<CaptureCell>(64), sd = usb, live = usb; std::vector<char> text = std::vector<char>(4096), blocks = std::vector<char>(sdlog::LogReader::MEMORY_BYTES);
    NetworkCore n{f, reader, capture, "V13.6"}; NetView v;
    explicit Rig(FakeNetMemory m = {}, bool trial = false) {
        f.m = m; f.clock = [this]() { return t; }; f.utc = at(2026, 12, 16, 16, 20); f.r.around = {{"SentinelNet", {"sentinel-pass", -50}}, {"Cafe", {"", -80}}};
        reader.begin(blocks.data()); capture.begin(usb.data(), sd.data(), 64, text.data(), 4096, zeroUs); capture.beginLive(live.data(), 64); n.begin(0xAB, at(2026, 12, 16, 0, 0), 2, true, trial); n.view(v);
    }
    void run(uint32_t ms) { for (uint32_t i = 0; i < ms; i += 100) { t += 100; n.poll(); } n.view(v); }
    MemoryHttp ask(const char *method, const std::string &target, const std::string &body = "") { MemoryHttp h(method, target, body); n.api().run(n.api().handle(h), h); return h; }
};
static void off_means_off() { Rig r; r.run(600000); CHECK(r.f.r.starts == 0 && !r.f.server && r.f.timeAsks == 0 && r.f.m.writes == 0 && r.f.events.empty() && !r.v.on && r.v.link == WifiState::Off); }
static void the_first_time() {
    Rig r; r.n.turn(true); r.n.view(r.v); CHECK(r.v.on); r.run(1000); CHECK(r.v.on && r.v.seenCount == 2 && std::string(r.v.seen[0].name) == "SentinelNet" && !r.v.known[0] && !r.f.server);
    r.n.join("SentinelNet", "sentinel-wrong"); r.run(3000); CHECK(r.v.trouble == WifiTrouble::WrongPassword && !r.f.server);
    r.n.join("SentinelNet", "sentinel-pass"); r.run(500); CHECK(r.v.link == WifiState::Joined && std::string(r.v.name) == "SentinelNet" && std::string(r.v.address) == "192.168.1.50" && r.v.rssi == -55 && r.f.server && r.v.rememberedCount == 1);
    uint32_t local = 0; CHECK(r.v.time == NetTime::Done && r.v.timeLocal == at(2026, 12, 16, 18, 20)); r.t += 3000; CHECK(r.n.takeClock(local) && local >= at(2026, 12, 16, 18, 20) + 3 && local <= at(2026, 12, 16, 18, 20) + 4 && !r.n.takeClock(local));
    r.n.search(); r.run(1000); CHECK(r.v.known[0] && !r.v.known[1] && !r.v.searching);
    r.n.turn(false); r.run(200); CHECK(!r.v.on && !r.f.server && !r.f.r.on && !r.v.stopping); r.run(600000); CHECK(r.f.r.starts == 1);
    Rig again(r.f.m); again.run(1000); CHECK(!again.v.on && again.f.r.starts == 0); again.n.turn(true); again.run(1000); CHECK(again.v.link == WifiState::Joined); Rig third(again.f.m); CHECK(third.v.on); third.run(1000); CHECK(third.v.link == WifiState::Joined); // by itself after a restart
    third.n.forget("SentinelNet"); third.run(500); CHECK(third.v.link != WifiState::Joined && third.v.rememberedCount == 0 && !third.f.m.has("Sentinel") && !third.f.m.has("sentinel"));
    CHECK(!r.f.misuse && !again.f.misuse && !third.f.misuse && !r.f.r.misuse);
}
// V13.7: a remembered network that is not here is on the list too, after the others, so it can be forgotten.
static void a_remembered_network_that_is_not_here() {
    Rig r; r.n.turn(true); r.n.join("SentinelNet", "sentinel-pass"); r.run(1000); r.n.join("Cafe", ""); r.run(1000); CHECK(r.v.rememberedCount == 2);
    r.f.r.around.erase("SentinelNet"); r.n.search(); r.run(1000);
    CHECK(r.v.seenCount == 2 && std::string(r.v.seen[0].name) == "Cafe" && r.v.seen[0].rssi == -80 && r.v.known[0] && std::string(r.v.seen[1].name) == "SentinelNet" && r.v.seen[1].rssi == 0 && r.v.known[1]);
    r.n.forget("SentinelNet"); r.run(300); CHECK(r.v.seenCount == 1 && r.v.rememberedCount == 1 && r.v.link == WifiState::Joined && !r.f.m.has("Sentinel") && !r.f.m.has("sentinel"));
    // Nothing around at all, and as many as the list can hold.
    r.f.r.around.clear(); r.n.search(); r.run(1000); CHECK(r.v.seenCount == 1 && std::string(r.v.seen[0].name) == "Cafe" && r.v.seen[0].rssi == 0 && r.v.known[0]);
    for (int i = 0; i < 30; ++i) r.f.r.around["net" + std::to_string(i)] = {"x", -40 - i};
    r.n.search(); r.run(1000); CHECK(r.v.seenCount == WifiLink::SEEN + 1 && std::string(r.v.seen[WifiLink::SEEN].name) == "Cafe" && r.v.known[WifiLink::SEEN]);
    r.n.forget("Cafe"); r.run(300); CHECK(r.v.seenCount == WifiLink::SEEN && r.v.rememberedCount == 0);
}
static void the_network_breaks() {
    Rig r; r.n.turn(true); r.n.join("SentinelNet", "sentinel-pass"); r.run(1000); const auto around = r.f.r.around; for (int i = 0; i < 5; ++i) { r.f.r.around.clear(); r.run(5000); CHECK(r.v.link != WifiState::Joined && std::string(r.v.address).empty()); r.f.r.around = around; r.run(61000); CHECK(r.v.link == WifiState::Joined); } CHECK(r.f.server && !r.f.misuse); // the server is started once
}
static void the_time() {
    Rig r; r.f.timeWorks = false; r.n.turn(true); r.n.join("SentinelNet", "sentinel-pass"); r.run(5000); CHECK(r.v.time == NetTime::Asking); r.run(20000); CHECK(r.v.time == NetTime::NoAnswer); const int asks = r.f.timeAsks; r.run(150000); CHECK(r.f.timeAsks == asks + 2);
    r.f.timeWorks = true; r.run(80000); CHECK(r.v.time == NetTime::Done); const int done = r.f.timeAsks; r.run(3600000); CHECK(r.f.timeAsks == done); r.run(5 * 3600000); CHECK(r.f.timeAsks == done + 1);
    uint32_t local; r.n.takeClock(local); r.n.askTime(); r.f.utc = at(2020, 1, 1, 0, 0); r.run(500); CHECK(r.v.time == NetTime::NoAnswer && !r.n.takeClock(local)); // older than the program
    r.f.utc = at(2026, 12, 16, 17, 0); r.n.askTime(); r.n.view(r.v); CHECK(r.v.time == NetTime::Asking); r.run(500); CHECK(r.v.time == NetTime::Done && r.n.takeClock(local)); BoardStatus s; r.n.status(s); CHECK(std::string(s.clock) == "net"); Rig fresh; fresh.n.status(s); CHECK(std::string(s.clock) == "set");
}
static void the_pc() {
    Rig r; r.n.turn(true); r.n.join("SentinelNet", "sentinel-pass"); r.run(1000); CHECK(!r.v.paired && !r.v.pairing); r.n.openPairing(); r.n.view(r.v); CHECK(r.v.pairing && strlen(r.v.code) == 6 && r.v.codeLeftMs == 120000);
    const MemoryHttp h = r.ask("POST", "/v1/pair", std::string("code=") + r.v.code); CHECK(h.code == 200); r.run(200); CHECK(r.v.paired && !r.v.pairing && r.f.m.data.count("key") == 1 && !r.v.pcHeard);
    Rig again(r.f.m); CHECK(again.v.paired); again.n.forgetPc(); again.run(200); CHECK(!again.v.paired && again.f.m.data.count("key") == 0); Rig third(again.f.m); CHECK(!third.v.paired);
    r.n.openPairing(); r.n.turn(false); r.run(200); CHECK(!r.v.pairing); r.n.allowLive(true); r.n.view(r.v); CHECK(r.v.liveAllowed); r.run(200); CHECK(r.n.liveAllowed()); Rig live(r.f.m); CHECK(live.v.liveAllowed);
}
static void a_new_version() { Rig r({}, true); CHECK(r.v.update.state == UpdateState::Trial); r.n.kept(); r.n.view(r.v); CHECK(r.v.update.state == UpdateState::None); r.n.restart(); r.run(5500); CHECK(r.f.restarts == 0); r.run(1500); CHECK(r.f.restarts == 1); r.run(9000); CHECK(r.f.restarts == 1); }
static void nothing_is_told() { // the name, the password, the code and the key stay here
    Rig r; std::string all; r.capture.setCard(true); r.n.turn(true); r.n.join("SentinelNet", "sentinel-wrong"); r.run(3000); r.n.join("SentinelNet", "sentinel-pass"); r.run(1000); r.n.openPairing(); r.n.view(r.v); const std::string code = r.v.code; const MemoryHttp pair = r.ask("POST", "/v1/pair", "code=" + code); const std::string key = pair.answer.substr(8, 64);
    r.run(500); r.f.r.around.clear(); r.run(5000); r.capture.stat(); for (const std::string &e : r.f.events) all += e + "\n"; char line[CAPTURE_LINE_SIZE]; while (const size_t n = r.capture.usb().peek(line)) { all.append(line, n); r.capture.usb().pop(); } while (const size_t n = r.capture.card().peek(line)) { all.append(line, n); r.capture.card().pop(); }
    for (const char *target : {"/v1/hello", "/v1/status", "/v1/logs", "/v1/update", "/v1/live"}) all += r.ask("GET", target).answer; CHECK(all.size() > 100 && key.size() == 64 && all.find("WIFI connected") != std::string::npos);
    for (const std::string &secret : {std::string("Sentinel"), std::string("sentinel"), code, key, std::string("192.168")}) CHECK(all.find(secret) == std::string::npos);
}
int main() {
    off_means_off(); the_first_time(); a_remembered_network_that_is_not_here(); the_network_breaks(); the_time(); the_pc(); a_new_version(); nothing_is_told();
    printf("network_core: %d checks, %d failures\n", checks, failures); return failures != 0;
}
