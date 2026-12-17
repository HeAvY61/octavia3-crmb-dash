#pragma once

#include <atomic>
#include <mutex>
#include <stddef.h>
#include <stdint.h>

#include "api.h"
#include "net_clock.h"
#include "wifi_link.h"

/*
 * Everything about the network, tied together: the link, what is remembered, the time from the
 * internet, the paired PC and a new version.
 *
 * Three sides:
 *  - the interface leaves wishes and reads a copy of the state; it never waits for the radio;
 *  - poll(), from the network task, carries out the wishes and publishes the state;
 *  - the server asks through ApiBoard, from its own tasks.
 *
 * With Wi-Fi off the radio and the server are not even started.
 * No Arduino dependency: tests/test_network_core.cpp. The board: src/net/network.cpp.
 */

// What differs between the board and a PC.
class NetPlatform {
public:
    virtual WifiRadio &radio() = 0;
    virtual NetMemory &memory() = 0;
    virtual FirmwareSlot &slot() = 0;
    virtual uint32_t now() = 0;
    virtual void sleep(uint32_t ms) = 0;
    virtual void random(uint8_t *out, size_t size) = 0;

    virtual bool startServer() = 0;
    virtual void stopServer() = 0; // waits for the requests being answered
    virtual void fast(bool on) = 0; // the radio does not rest while something is being sent
    virtual void address(char (&text)[16], int8_t &rssi) = 0;
    virtual void askTime() = 0;                                  // does not wait
    virtual bool takeTime(uint32_t &utc, uint32_t &atMs) = 0;    // once for each answer; seconds since 2000

    virtual void facts(BoardStatus &status) = 0; // the rest of the board
    virtual bool engineOff() = 0;
    virtual void wakeCard() = 0;
    virtual void restart() = 0; // now
    virtual void log(const char *type, const char *text) = 0; // no names and no passwords here

protected:
    ~NetPlatform() = default;
};

enum class NetTime : uint8_t { None, Asking, Done, NoAnswer };

struct NetView {
    bool on = false, stopping = false;
    WifiState link = WifiState::Off;
    WifiTrouble trouble = WifiTrouble::None;
    char name[WIFI_NAME_SIZE] = "";
    char address[16] = "";
    int8_t rssi = 0;
    bool searching = false;
    uint32_t searches = 0;
    // Those of the last search, then the remembered ones that are not here, with rssi 0 (V13.7).
    static constexpr uint8_t LISTED = WifiLink::SEEN + NetStore::NETWORKS;
    uint8_t seenCount = 0;
    SeenNetwork seen[LISTED];
    bool known[LISTED] = {}; // its password is remembered
    uint8_t rememberedCount = 0;
    NetTime time = NetTime::None;
    uint32_t timeLocal = 0; // of the last answer; seconds since 2000, the time of the zone
    bool liveAllowed = false, liveOn = false, filesOn = false;
    bool paired = false, pcHeard = false; // heard: a signed request since the start
    uint32_t pcHeardMs = 0;
    bool pairing = false;
    char code[Access::CODE_DIGITS + 1] = "";
    uint32_t codeLeftMs = 0;
    UpdateView update;
};

class NetworkCore final : public ApiBoard {
public:
    static constexpr uint32_t TIME_RETRY_MS = 60000, TIME_AGAIN_MS = 6 * 3600000UL, TIME_ANSWER_MS = 20000; // SNTP itself waits up to 5 s
    static constexpr uint32_t RESTART_MS = 6000; // the last answer leaves and the log reaches the card (LogWriter::FLUSH_MS)

    NetworkCore(NetPlatform &platform, sdlog::LogReader &reader, CanCapture &capture, const char *version)
        : platform_(platform), version_(version), api_(access_, update_, reader, capture, *this, version) {}

    // built: the day of the program, seconds since 2000. trial: the first start of a version.
    void begin(uint32_t boot, uint32_t built, int8_t zoneHours, bool summerTime, bool trial);
    void poll(); // the network task, about ten times a second
    Api &api() { return api_; }

    // ---- The interface. None of these waits.
    void view(NetView &out);
    void turn(bool on);
    void search();
    void join(const char *name, const char *password);
    void joinKnown(const char *name);
    void forget(const char *name);
    void allowLive(bool on);
    void askTime();
    void openPairing();
    void closePairing() { access_.closePairing(); }
    void forgetPc();
    void answerUpdate(bool install) { update_.answer(install, platform_.now()); }

    // ---- loop(): the only one that writes the clock of the board. true once for each answer.
    bool takeClock(uint32_t &local);
    void kept() { update_.kept(); } // the new version has proved itself

    // ---- The server: ApiBoard
    void status(BoardStatus &status) override;
    bool engineOff() override { return platform_.engineOff(); }
    uint32_t now() override { return platform_.now(); }
    void sleep(uint32_t ms) override { platform_.sleep(ms); }
    void random(uint8_t *out, size_t size) override { platform_.random(out, size); }
    void saveKey(const uint8_t (&key)[SHA256_BYTES]) override;
    void wakeCard() override { platform_.wakeCard(); }
    void restart() override;
    bool stopping() override { return stopping_; }
    bool liveAllowed() override { return liveAllowed_; }

private:
    enum class Join : uint8_t { None, Written, Known };
    struct Wishes {
        int8_t wifi = -1, live = -1; // 0, 1; -1 = nothing
        bool search = false, time = false, forgetPc = false, saveKey = false, forget = false;
        Join join = Join::None;
        KnownNetwork network;
        char forgetName[WIFI_NAME_SIZE] = "";
        uint8_t key[SHA256_BYTES] = {};
    };

    void carryOut(const Wishes &wishes, uint32_t nowMs);
    void followLink(uint32_t nowMs);
    void followTime(uint32_t nowMs);
    void publish(uint32_t nowMs);

    NetPlatform &platform_;
    const char *version_;
    Access access_;
    FirmwareUpdate update_;
    Api api_;
    NetStore store_;
    WifiLink link_;
    uint32_t built_ = 0;
    int8_t zoneHours_ = 0;
    bool summerTime_ = false;

    std::atomic<bool> stopping_{false}, liveAllowed_{false}, restart_{false}, timeKnown_{false};
    uint32_t restartMs_ = 0;

    // Of the network task.
    bool server_ = false, fast_ = false;
    WifiState lastState_ = WifiState::Off;
    WifiTrouble lastTrouble_ = WifiTrouble::None;
    bool timeAsked_ = false, timeWanted_ = false;
    uint32_t timeMs_ = 0, timeWaitMs_ = 0;
    uint64_t heardCount_ = 0;

    std::mutex lock_; // the three below
    Wishes wishes_;
    NetView view_;
    bool clockReady_ = false;
    uint32_t clockLocal_ = 0, clockAtMs_ = 0;
};
