#pragma once

#include <stddef.h>
#include <stdint.h>

#include "net_store.h"

/*
 * The link with the Wi-Fi network: which one, when to try again, when to stop trying. The radio
 * itself is behind WifiRadio; with the switch off it is never started.
 *
 * Off -> Searching -> Joining -> Joined. When the network disappears it looks again: after 2 s,
 * then less and less often, at most once a minute. A wrong password is not tried for ever.
 *
 * Only the network task uses this. No Arduino dependency: tests/test_wifi_link.cpp.
 */
struct SeenNetwork {
    char name[WIFI_NAME_SIZE] = "";
    int8_t rssi = -127;
    bool locked = true; // it asks for a password
};

enum class RadioState : uint8_t { Idle, Trying, Joined, WrongPassword, NotFound, Lost };

class WifiRadio {
public:
    static constexpr int SEARCHING = -1, FAILED = -2;

    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual bool search() = 0;                                  // begins; does not wait
    virtual int found(SeenNetwork *out, int max) = 0;           // how many, SEARCHING or FAILED
    virtual void join(const char *name, const char *password) = 0;
    virtual void leave() = 0;
    virtual RadioState state() = 0;

protected:
    ~WifiRadio() = default;
};

enum class WifiState : uint8_t { Off, Searching, Joining, Joined, Waiting, Broken };
enum class WifiTrouble : uint8_t { None, WrongPassword, NotFound, NoAnswer, NothingKnown, Radio };

class WifiLink {
public:
    static constexpr uint8_t SEEN = 16;
    static constexpr uint32_t JOIN_MS = 20000, SEARCH_MS = 15000;
    static constexpr uint32_t FIRST_WAIT_MS = 2000, LAST_WAIT_MS = 60000;
    static constexpr uint8_t TRIES = 2; // a weak signal looks like a wrong password

    void begin(WifiRadio &radio, NetStore &store) {
        radio_ = &radio;
        store_ = &store;
    }
    void turn(bool on);
    // The user.
    void search();                              // also while joined
    void join(const char *name, const char *password); // remembered only after it has worked
    void joinKnown(const char *name);
    void forget(const char *name);
    void poll(uint32_t nowMs);

    WifiState state() const { return state_; }
    WifiTrouble trouble() const { return trouble_; } // of the last try
    const char *name() const { return wanted_.name; } // being joined, or joined
    bool searching() const { return searching_; }
    // The last search: the strongest first, each name once.
    uint8_t seen() const { return seenCount_; }
    const SeenNetwork &network(uint8_t i) const { return seen_[i]; }
    uint32_t searches() const { return searches_; } // ended so far

private:
    void startSearch(uint32_t nowMs);
    void readFound(uint32_t nowMs);
    void choose(uint32_t nowMs);
    void startJoin(uint32_t nowMs);
    void failed(WifiTrouble trouble, uint32_t nowMs);
    void wait(uint32_t nowMs);

    WifiRadio *radio_ = nullptr;
    NetStore *store_ = nullptr;
    WifiState state_ = WifiState::Off;
    WifiTrouble trouble_ = WifiTrouble::None;
    KnownNetwork wanted_;
    bool fromUser_ = false;  // written or touched now, not chosen by the board
    bool askedSearch_ = false, askedJoin_ = false;
    uint8_t tries_ = 0;
    char refused_[WIFI_NAME_SIZE] = ""; // its password is wrong: not tried again by itself
    bool searching_ = false;
    uint32_t sinceMs_ = 0, searchMs_ = 0, waitMs_ = FIRST_WAIT_MS;
    SeenNetwork seen_[SEEN];
    uint8_t seenCount_ = 0;
    uint32_t searches_ = 0;
};
