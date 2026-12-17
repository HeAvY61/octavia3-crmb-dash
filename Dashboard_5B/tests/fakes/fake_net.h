#pragma once
// The network of a PC test and of the simulator: a radio with the networks around it, the
// settings memory and the rest of the platform. Nothing is real and nothing leaves the program.
#include "../../src/net/network_core.h"
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

struct FakeNetMemory final : NetMemory {
    std::map<std::string, std::string> data; int writes = 0;
    size_t read(const char *n, void *out, size_t size) override { const auto it = data.find(n); if (it == data.end() || it->second.size() != size) return 0; memcpy(out, it->second.data(), size); return size; }
    bool write(const char *n, const void *d, size_t size) override { ++writes; data[n].assign(static_cast<const char *>(d), size); return true; }
    void erase(const char *n) override { data.erase(n); }
    bool has(const std::string &text) const { for (const auto &x : data) if (x.second.find(text) != std::string::npos) return true; return false; }
};
struct FakeRadio final : WifiRadio {
    struct Net { std::string password; int rssi; bool hidden = false; };
    std::map<std::string, Net> around; bool on = false, works = true, misuse = false, silent = false; int searches = 0, joins = 0, starts = 0; int left = -1;
    int searchTurns = 2, joinTurns = 0, turn = 0; std::string joining; RadioState now = RadioState::Idle; int weak = 0;
    bool start() override { ++starts; on = works; return works; }
    void stop() override { on = false; now = RadioState::Idle; }
    bool search() override { if (!on || now == RadioState::Trying) misuse = true; ++searches; left = searchTurns; return true; }
    int found(SeenNetwork *out, int max) override {
        if (left > 0) { --left; return SEARCHING; } int n = 0;
        for (const auto &a : around) { if (n == max) break; snprintf(out[n].name, sizeof(out[n].name), "%s", a.second.hidden ? "" : a.first.c_str()); out[n].rssi = static_cast<int8_t>(a.second.rssi); out[n].locked = !a.second.password.empty(); ++n; }
        return n;
    }
    void join(const char *name, const char *password) override {
        if (!on) misuse = true; ++joins; joining = name; turn = joinTurns; const auto it = around.find(name);
        now = silent ? RadioState::Trying : it == around.end() ? RadioState::NotFound : it->second.password != password || weak-- > 0 ? RadioState::WrongPassword : RadioState::Joined;
    }
    void leave() override { now = RadioState::Idle; }
    RadioState state() override { if (turn > 0) { --turn; return RadioState::Trying; } if (now == RadioState::Joined && !around.count(joining)) now = RadioState::Lost; return now; }
};
struct FakeSlot final : FirmwareSlot {
    std::string data; bool starts = false;
    uint32_t room() override { return 0x300000; }
    char *hold(uint32_t bytes) override { data.assign(bytes, 0); return &data[0]; }
    bool install(uint32_t) override { return starts = true; }
    void letGo() override {}
};
struct FakeNet : NetPlatform {
    FakeRadio r; FakeNetMemory m; FakeSlot s; std::function<uint32_t()> clock = []() { return 0u; };
    bool server = false, isFast = false, off = true, timeWorks = true, asked = false, misuse = false; int restarts = 0, wakes = 0, timeAsks = 0; uint32_t utc = 0; uint8_t seed = 1;
    std::vector<std::string> events;
    WifiRadio &radio() override { return r; }
    NetMemory &memory() override { return m; }
    FirmwareSlot &slot() override { return s; }
    uint32_t now() override { return clock(); }
    void sleep(uint32_t) override {}
    void random(uint8_t *out, size_t size) override { for (size_t i = 0; i < size; ++i) out[i] = static_cast<uint8_t>(seed += 37); }
    bool startServer() override { if (server || !r.on) misuse = true; return server = true; }
    void stopServer() override { if (!server || !r.on) misuse = true; server = false; }
    void fast(bool on) override { isFast = on; }
    void address(char (&text)[16], int8_t &rssi) override { snprintf(text, sizeof(text), "192.168.1.50"); rssi = -55; }
    void askTime() override { ++timeAsks; asked = timeWorks; }
    bool takeTime(uint32_t &u, uint32_t &at) override { if (!asked) return false; asked = false; u = utc; at = now(); return true; }
    void facts(BoardStatus &x) override { x.clock = "set"; x.engineOff = off; }
    bool engineOff() override { return off; }
    void wakeCard() override { ++wakes; }
    void restart() override { ++restarts; }
    void log(const char *type, const char *text) override { events.push_back(std::string(type) + " " + text); }
};
