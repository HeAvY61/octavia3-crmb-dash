// PC test: g++ -std=c++17 -Wall -Wextra tests/test_wifi_link.cpp src/net/wifi_link.cpp src/net/net_store.cpp src/net/net_memory.cpp -o test_wifi
// Not compiled by Arduino. The link with the network, what is remembered and the time, with a simulated radio.
#include "../src/net/net_clock.h"
#include "../src/net/net_memory.h"
#include "../src/net/wifi_link.h"
#include "fakes/fake_net.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

using Memory = FakeNetMemory;
using Radio = FakeRadio;
struct Rig {
    Memory m; Radio r; NetStore s; WifiLink w; uint32_t t = 0xFFFFF000u;
    Rig() { s.begin(m); w.begin(r, s); r.around = {{"Home", {"correct horse", -50}}, {"Phone", {"12345678", -70}}, {"Cafe", {"", -80}}}; }
    void run(uint32_t ms) { for (uint32_t i = 0; i < ms; i += 100) { t += 100; w.poll(t); } }
};
static KnownNetwork net(const char *n, const char *p) { KnownNetwork k; snprintf(k.name, sizeof(k.name), "%s", n); snprintf(k.password, sizeof(k.password), "%s", p); return k; }
static bool is(const char *a, const char *b) { return strcmp(a, b) == 0; }

static void off_means_off() { Rig g; g.run(100000); g.w.search(); g.w.join("Home", "x"); g.run(100000); CHECK(g.r.starts == 0 && g.r.searches == 0 && g.r.joins == 0 && g.w.state() == WifiState::Off && g.m.writes == 0); }
static void the_first_time() {
    Rig g; g.w.turn(true); g.run(1000); CHECK(g.r.on && g.w.seen() == 3 && is(g.w.network(0).name, "Home") && is(g.w.network(2).name, "Cafe") && !g.w.network(2).locked && g.w.network(0).locked);
    CHECK(g.w.trouble() == WifiTrouble::NothingKnown); g.run(600000); CHECK(g.r.searches == 1 && g.r.joins == 0); // nothing to look for
    g.w.join("Home", "wrong"); g.run(2000); CHECK(g.w.trouble() == WifiTrouble::WrongPassword && g.s.count() == 0 && !g.m.has("wrong") && g.r.joins == 2); g.run(600000); CHECK(g.r.joins == 2);
    g.w.join("Home", "correct horse"); g.run(500); CHECK(g.w.state() == WifiState::Joined && is(g.w.name(), "Home") && g.w.trouble() == WifiTrouble::None && g.s.count() == 1);
    const int writes = g.m.writes; g.w.search(); g.run(1000); CHECK(g.w.state() == WifiState::Joined && g.r.searches == 2 && g.w.seen() == 3 && g.m.writes == writes);
    g.w.turn(false); CHECK(!g.r.on && g.w.state() == WifiState::Off); g.w.turn(true); g.run(1000); CHECK(g.w.state() == WifiState::Joined && g.m.writes == writes); // by itself
    CHECK(!g.r.misuse);
}
static void the_network_goes_and_comes() {
    Rig g; g.s.remember(net("Home", "correct horse")); g.w.turn(true); g.run(1000); CHECK(g.w.state() == WifiState::Joined);
    const auto around = g.r.around; g.r.around.clear(); g.run(3600000); const int searches = g.r.searches; CHECK(g.w.state() != WifiState::Joined && searches > 50 && searches < 75); // about once a minute
    g.r.around = around; g.run(61000); CHECK(g.w.state() == WifiState::Joined);
    g.r.around.erase("Home"); g.run(4000); g.r.around = around; g.run(6000); CHECK(g.w.state() == WifiState::Joined); // a short break: quickly back
    g.r.silent = true; g.r.around.erase("Home"); g.run(1000); g.r.around = around; g.run(30000); CHECK(g.w.trouble() == WifiTrouble::NoAnswer); g.r.silent = false; g.run(61000); CHECK(g.w.state() == WifiState::Joined && !g.r.misuse);
}
static void which_one() {
    Rig g; g.s.remember(net("Phone", "12345678")); g.s.remember(net("Home", "correct horse")); g.s.remember(net("Phone", "12345678")); g.w.turn(true); g.run(1000);
    CHECK(is(g.w.name(), "Home") && is(g.s.network(0).name, "Home")); // the strongest, not the last one
    g.w.joinKnown("Phone"); g.run(1000); CHECK(g.w.state() == WifiState::Joined && is(g.w.name(), "Phone")); g.w.joinKnown("Nobody"); g.run(500); CHECK(is(g.w.name(), "Phone"));
    g.w.join("Home", "a mistake"); g.run(1000); CHECK(g.w.trouble() == WifiTrouble::WrongPassword && is(g.s.find("Home")->password, "correct horse")); g.run(5000); CHECK(g.w.state() == WifiState::Joined && is(g.w.name(), "Phone")); // back on the other one
    // The password of the router was changed: the other network is used, the wrong one is not tried for ever.
    Rig h; h.s.remember(net("Home", "old one")); h.w.turn(true); h.run(600000); CHECK(h.r.joins == 2 && h.w.trouble() == WifiTrouble::WrongPassword); h.s.remember(net("Phone", "12345678")); h.run(61000); CHECK(h.w.state() == WifiState::Joined && is(h.w.name(), "Phone"));
    Rig weak; weak.s.remember(net("Home", "correct horse")); weak.r.weak = 1; weak.w.turn(true); weak.run(2000); CHECK(weak.w.state() == WifiState::Joined && weak.r.joins == 2);
    Rig hidden; hidden.r.around["Secret"] = {"pass", -40, true}; hidden.w.turn(true); hidden.run(1000); CHECK(hidden.w.seen() == 3); hidden.w.join("Secret", "pass"); hidden.run(500); CHECK(hidden.w.state() == WifiState::Joined); hidden.w.turn(false); hidden.w.turn(true); hidden.run(1000); CHECK(is(hidden.w.name(), "Secret"));
    CHECK(!g.r.misuse && !h.r.misuse && !weak.r.misuse && !hidden.r.misuse);
}
static void forgotten() {
    Rig g; for (const char *n : {"Home", "Phone", "Cafe", "Work"}) g.s.remember(net(n, n[0] == 'H' ? "correct horse" : "12345678")); CHECK(g.s.count() == 3 && g.s.find("Home") == nullptr && !g.m.has("correct horse") && is(g.s.network(0).name, "Work"));
    g.s.remember(net("Home", "correct horse")); g.w.turn(true); g.run(1000); CHECK(is(g.w.name(), "Home")); g.w.forget("Home"); CHECK(g.w.state() != WifiState::Joined && !g.m.has("Home") && !g.m.has("correct horse")); g.run(3000); CHECK(!is(g.w.name(), "Home"));
    for (const char *n : {"Phone", "Cafe", "Work", "Nobody"}) g.w.forget(n); CHECK(g.s.count() == 0 && g.m.data.count("networks") == 0); CHECK(!g.r.misuse);
    uint8_t key[SHA256_BYTES]; memset(key, 7, sizeof(key)); g.s.saveKey(key); g.s.setLive(true); g.s.setWifi(true); g.s.setLive(true); const int writes = g.m.writes; g.s.setLive(true); CHECK(g.m.writes == writes);
    NetStore again; again.begin(g.m); CHECK(again.hasKey() && memcmp(again.key(), key, 32) == 0 && again.liveOn() && again.wifiOn()); again.forgetKey(); CHECK(again.key() == nullptr && !g.m.has(std::string(32, 7)));
    again.setWifi(false); NetStore third; third.begin(g.m); CHECK(!third.wifiOn() && third.liveOn() && !third.hasKey());
}
static void strange_memory() { Memory m; m.data["networks"] = std::string(3 * sizeof(KnownNetwork), 'x'); m.data["key"] = "short"; m.data["switches"] = "ab"; NetStore s; s.begin(m); CHECK(s.count() == 0 && !s.hasKey() && !s.wifiOn()); s.remember(net("", "x")); CHECK(s.count() == 0); }
// As the flash does: a write can only turn ones into zeros; misuse = something else was asked.
struct Sectors final : FlashSectors { // power: how many more writes and erases there is power for; one is cut in the middle
    std::string s[2] = {std::string(4096, '\xA7'), std::string(4096, '\xFF')}; int power = 1 << 30, erases = 0; bool misuse = false;
    bool read(uint8_t i, size_t at, void *out, size_t n) override { if (at + n > 4096) { misuse = true; return false; } memcpy(out, s[i].data() + at, n); return true; }
    bool write(uint8_t i, size_t at, const void *d, size_t n) override { if (at + n > 4096) { misuse = true; return false; } if (power <= 0) return false; const size_t part = --power == 0 ? n / 2 : n; const char *b = static_cast<const char *>(d); for (size_t k = 0; k < part; ++k) { char &c = s[i][at + k]; if ((c & b[k]) != b[k]) misuse = true; c = static_cast<char>(c & b[k]); } return part == n; }
    bool erase(uint8_t i) override { ++erases; if (power <= 0) return false; const size_t part = --power == 0 ? 600 : 4096; s[i].replace(0, part, part, '\xFF'); return part == 4096; }
    bool has(const std::string &t) const { return (s[0] + s[1]).find(t) != std::string::npos; }
};
static void what_is_forgotten_is_gone() {
    Sectors f; SectorMemory m; NetStore s; m.begin(&f); s.begin(m); CHECK(s.count() == 0); s.remember(net("First", "pass-one")); s.remember(net("Second", "pass-two")); s.setWifi(true); uint8_t key[SHA256_BYTES]; memset(key, 'K', sizeof(key)); s.saveKey(key); CHECK(f.has("pass-one") && f.has("pass-two") && f.has("KKKKKKKK"));
    { SectorMemory b; NetStore t; b.begin(&f); t.begin(b); CHECK(t.count() == 2 && is(t.network(0).name, "Second") && is(t.network(1).password, "pass-one") && t.wifiOn() && t.hasKey()); }
    s.forget("Second"); CHECK(!f.has("Second") && !f.has("pass-two") && f.has("pass-one")); s.forgetKey(); CHECK(!f.has("KKKK")); s.forget("First"); CHECK(!f.has("First") && !f.has("pass-") && !f.misuse);
    SectorMemory none; NetStore u; none.begin(nullptr); u.begin(none); u.remember(net("First", "pass-one")); CHECK(u.count() == 1);
    char big[400] = "", back[8]; CHECK(!m.write("big", big, sizeof(big)) && !m.write("a name too long", big, 4) && m.write("x", "12345", 5) && m.read("x", back, 4) == 0 && m.read("x", back, 5) == 5);
}
static void the_power_is_cut() { // at each step of a change: the old record or the new one, whole
    for (int cut = 1; cut <= 12; ++cut) {
        Sectors f; { SectorMemory m; NetStore s; m.begin(&f); s.begin(m); s.remember(net("First", "pass-one")); s.remember(net("Second", "pass-two")); f.power = cut; s.forget("Second"); } f.power = 1 << 30;
        SectorMemory m; NetStore s; m.begin(&f); s.begin(m); const bool old = s.count() == 2, now = s.count() == 1; CHECK((old || now) && is(s.network(s.count() - 1).password, "pass-one") && (cut >= 2) == now); CHECK(old || (!f.has("pass-two") && !f.has("Second"))); // what was cut is finished at the start
        s.forget("Second"); CHECK(s.count() == 1 && !f.has("pass-two") && !f.misuse); s.remember(net("Third", "pass-3")); SectorMemory b; NetStore t; b.begin(&f); t.begin(b); CHECK(t.count() == 2 && is(t.network(0).name, "Third"));
    }
}
static void a_switch_erases_nothing() { // an erase stops the screen for a moment, so the Wi-Fi switch must not need one
    Sectors f; SectorMemory m; NetStore s; m.begin(&f); s.begin(m); s.setWifi(true); s.remember(net("First", "pass-one")); s.setWifi(false);
    f.erases = 0; bool on = false, right = true; const auto stored = [&f] { SectorMemory b; NetStore t; b.begin(&f); t.begin(b); return t.count() == 1 && t.wifiOn() ? 1 : t.count() == 1 ? 0 : -1; };
    for (int i = 0; i < 300; ++i) { on = !on; s.setWifi(on); } CHECK(f.erases == 0 && !f.misuse); CHECK(stored() == (on ? 1 : 0));
    for (int i = 0; i < 2000; ++i) { on = !on; s.setWifi(on); right = right && stored() == (on ? 1 : 0); } CHECK(right && f.erases > 0 && f.erases <= 20 && !f.misuse); // full: the record is written again
    s.setWifi(true); f.power = 1; s.setWifi(false); f.power = 1 << 30; CHECK(stored() == 1 || stored() == 0); // the power is cut in the middle of it
    { SectorMemory b; NetStore t; b.begin(&f); t.begin(b); t.setWifi(false); CHECK(stored() == 0); t.setWifi(true); CHECK(stored() == 1 && !f.misuse); t.forget("First"); CHECK(!f.has("pass-one") && !f.has("First") && t.wifiOn()); SectorMemory c; NetStore u; c.begin(&f); u.begin(c); CHECK(u.wifiOn() && u.count() == 0); }
    Sectors g; g.s[0] = std::string(4096, '\xFF'); SectorMemory k; NetStore v; k.begin(&g); v.begin(k); v.setWifi(true); v.setWifi(false); v.setWifi(true); CHECK(g.erases == 0 && v.wifiOn()); // a new board
}
static void forgetting_erases_nothing() { // the screen must not jump: the old password is written over, and the sectors are erased at the start, before the picture
    Sectors f; { SectorMemory m; NetStore s; m.begin(&f); s.begin(m); s.remember(net("First", "pass-one")); s.remember(net("Second", "pass-two")); s.setWifi(true); s.setLive(true); }
    for (int day = 0; day < 20; ++day) { // each day the board starts, then a network is forgotten and added again
        SectorMemory m; NetStore s; m.begin(&f); s.begin(m); CHECK(s.count() == 2 && s.wifiOn() && s.liveOn()); f.erases = 0;
        s.forget("Second"); CHECK(f.erases == 0 && !f.has("pass-two") && !f.has("Second") && f.has("pass-one")); s.setLive(false); s.setLive(true);
        s.remember(net("Second", "pass-two")); CHECK(f.erases == 0 && f.has("pass-two") && !f.misuse);
    }
    SectorMemory m; NetStore s; m.begin(&f); s.begin(m); for (int i = 0; i < 50; ++i) { s.forget("Second"); CHECK(!f.has("pass-two")); s.remember(net("Second", "pass-two")); } CHECK(!f.misuse && s.count() == 2); // more in one day: an erase, but never a wrong write
    SectorMemory b; NetStore t; b.begin(&f); t.begin(b); CHECK(t.count() == 2 && is(t.network(0).name, "Second") && t.wifiOn() && t.liveOn());
}
// After every change: one slot holds the record, each other one is only ones or only zeros. Nothing piles up over the years.
static void nothing_is_left_and_nothing_piles_up() {
    Sectors f; uint32_t erases = 0; const auto left = [&f] { int records = 0, rest = 0; for (int i = 0; i < 4; ++i) { const std::string t = f.s[i / 2].substr(i % 2 * 2048, 2048); if (t.substr(0, 4) == "ONT1") ++records; else if (t != std::string(2048, '\xFF') && t != std::string(2048, '\0')) ++rest; } return records == 1 ? rest : 100 + records; };
    for (int start = 0; start < 300; ++start) {
        f.erases = 0; SectorMemory m; NetStore s; m.begin(&f); s.begin(m); SectorMemory::State now = m.state(); CHECK(now.left == 0 && now.free >= 2 && f.erases <= 1);
        for (int i = 0; i < start % 9; ++i) { const std::string name = "Net" + std::to_string(start * 10 + i), password = "secret" + std::to_string(start * 10 + i); s.remember(net(name.c_str(), password.c_str())); s.setWifi(i % 2 == 0); CHECK(left() == 0); s.forget(name.c_str()); CHECK(left() == 0 && !f.has(name) && !f.has(password)); now = m.state(); CHECK(now.left == 0 && now.erases == static_cast<uint32_t>(f.erases)); const SectorMemory::State last = m.lastState(); CHECK(last.left == now.left && last.free == now.free && last.erases == now.erases); }
        erases += f.erases;
    }
    CHECK(!f.misuse && erases < 1600); // 2,400 changes in 300 starts: one erase for two of them; a sector stands 100,000
    { SectorMemory a; a.begin(&f); f.erases = 0; for (int i = 0; i < 1000; ++i) { SectorMemory b; b.begin(&f); } CHECK(f.erases == 0); } // starts alone use up nothing
    f.s[0] = f.s[1] = std::string(4096, '\xFF'); SectorMemory m; m.begin(&f); m.write("key", "12345", 5); f.s[1].replace(100, 6, "secret"); CHECK(m.state().left == 1); SectorMemory b; b.begin(&f); CHECK(b.state().left == 0 && !f.has("secret")); // it also sees what is left
}
static void around() {
    Rig g; g.r.around.clear(); for (int i = 0; i < 30; ++i) g.r.around["N" + std::to_string(i)] = {"p", -90 + i}; g.r.around[std::string(32, 'L')] = {"p", -20}; g.w.turn(true); g.run(1000); CHECK(g.w.seen() == 16);
    bool order = true; for (uint8_t i = 1; i < g.w.seen(); ++i) order = order && g.w.network(i - 1).rssi >= g.w.network(i).rssi; CHECK(order);
    struct Twice final : WifiRadio { bool start() override { return true; } void stop() override {} bool search() override { return true; } void join(const char *, const char *) override {} void leave() override {} RadioState state() override { return RadioState::Idle; }
        int found(SeenNetwork *o, int) override { const int8_t r[4] = {-80, -50, -60, -40}; for (int i = 0; i < 4; ++i) { strcpy(o[i].name, i == 2 ? "B" : "A"); o[i].rssi = r[i]; } return 4; } } twice;
    Memory m; NetStore s; s.begin(m); WifiLink w; w.begin(twice, s); w.turn(true); for (uint32_t t = 0; t < 1000; t += 100) w.poll(t); CHECK(w.seen() == 2 && is(w.network(0).name, "A") && w.network(0).rssi == -40 && is(w.network(1).name, "B")); // two routers, one name
    Rig broken; broken.r.works = false; broken.w.turn(true); broken.run(1000); CHECK(broken.w.state() == WifiState::Broken && broken.w.trouble() == WifiTrouble::Radio && broken.r.searches == 0); broken.w.turn(false); CHECK(broken.w.state() == WifiState::Off);
}
static void the_time() {
    const auto at = [](int y, int mo, int d, int h, int mi = 0, int s = 0) { CalendarTime c; c.year = static_cast<uint16_t>(y); c.month = static_cast<uint8_t>(mo); c.day = static_cast<uint8_t>(d); c.hour = static_cast<uint8_t>(h); c.minute = static_cast<uint8_t>(mi); c.second = static_cast<uint8_t>(s); return secondsSince2000(c); };
    CHECK(at(2026, 12, 16, 0) + UNIX_TO_2000 == 1797379200u);
    CHECK(localSeconds(at(2026, 12, 16, 16, 24, 5), 2, true) == at(2026, 12, 16, 18, 24, 5) && localSeconds(at(2026, 7, 1, 12), 2, true) == at(2026, 7, 1, 15) && localSeconds(at(2026, 7, 1, 12), 2, false) == at(2026, 7, 1, 14));
    CHECK(localSeconds(at(2026, 3, 29, 0, 59, 59), 2, true) == at(2026, 3, 29, 2, 59, 59) && localSeconds(at(2026, 3, 29, 1), 2, true) == at(2026, 3, 29, 4)); // 29 March 2026
    CHECK(localSeconds(at(2026, 10, 25, 0, 59, 59), 2, true) == at(2026, 10, 25, 3, 59, 59) && localSeconds(at(2026, 10, 25, 1), 2, true) == at(2026, 10, 25, 3));
    CHECK(lastSundayAtOne(2027, 3) == at(2027, 3, 28, 1) && lastSundayAtOne(2027, 10) == at(2027, 10, 31, 1) && lastSundayAtOne(2024, 3) == at(2024, 3, 31, 1));
    CHECK(localSeconds(at(2026, 12, 31, 23), 2, true) == at(2027, 1, 1, 1) && localSeconds(at(2026, 1, 1, 3), -5, false) == at(2025, 12, 31, 22));
    const uint32_t built = at(2026, 12, 16, 0); CHECK(believableTime(built, built) && !believableTime(built - 1, built) && believableTime(at(2036, 12, 1, 0), built) && !believableTime(at(2037, 2, 1, 0), built) && !believableTime(0, built));
    CHECK(!worthWriting(100, 101) && !worthWriting(101, 100) && worthWriting(100, 102) && worthWriting(3700, 100));
}
int main() {
    off_means_off(); the_first_time(); the_network_goes_and_comes(); which_one(); forgotten(); strange_memory(); what_is_forgotten_is_gone(); the_power_is_cut(); a_switch_erases_nothing(); forgetting_erases_nothing(); nothing_is_left_and_nothing_piles_up(); around(); the_time();
    printf("wifi_link: %d checks, %d failures\n", checks, failures); return failures != 0;
}
