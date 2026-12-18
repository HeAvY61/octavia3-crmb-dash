#include "network_core.h"

#include <stdio.h>
#include <string.h>

void NetworkCore::begin(uint32_t boot, uint32_t built, int8_t zoneHours, bool summerTime, bool trial) {
    built_ = built;
    zoneHours_ = zoneHours;
    summerTime_ = summerTime;
    store_.begin(platform_.memory());
    link_.begin(platform_.radio(), store_);
    access_.begin(boot, store_.key());
    update_.begin(platform_.slot(), version_, trial);
    liveAllowed_ = store_.liveOn();
    if (store_.wifiOn()) link_.turn(true);
    publish(platform_.now());
}

void NetworkCore::poll() {
    const uint32_t nowMs = platform_.now();
    if (restart_ && nowMs - restartMs_ >= RESTART_MS) {
        restart_ = false;
        platform_.restart();
    }
    Wishes wishes;
    {
        std::lock_guard<std::mutex> guard(lock_);
        wishes = wishes_;
        wishes_ = Wishes(); // a password does not stay here
    }
    carryOut(wishes, nowMs);
    link_.poll(nowMs);
    followLink(nowMs);
    followTime(nowMs);
    const bool fast = server_ && (api_.liveOn() || api_.filesOn());
    if (fast != fast_) platform_.fast(fast_ = fast);
    publish(nowMs);
}

void NetworkCore::carryOut(const Wishes &wishes, uint32_t nowMs) {
    if (wishes.forgetPc) store_.forgetKey();
    if (wishes.saveKey) {
        store_.saveKey(wishes.key);
        platform_.log("PC", "a PC was paired with the board");
    }
    if (wishes.live >= 0) {
        store_.setLive(wishes.live != 0);
        liveAllowed_ = wishes.live != 0;
    }
    if (wishes.wifi == 0 && link_.state() != WifiState::Off) {
        store_.setWifi(false);
        stopping_ = true;
        publish(nowMs); // the next step may take a few seconds
        if (server_) platform_.stopServer();
        server_ = false;
        link_.turn(false);
        stopping_ = false;
        access_.closePairing();
    } else if (wishes.wifi == 1) {
        store_.setWifi(true);
        link_.turn(true);
    }
    if (wishes.forget) link_.forget(wishes.forgetName);
    if (wishes.search) link_.search();
    if (wishes.join == Join::Written) link_.join(wishes.network.name, wishes.network.password);
    if (wishes.join == Join::Known) link_.joinKnown(wishes.network.name);
    if (wishes.time) timeWanted_ = true;
}

void NetworkCore::followLink(uint32_t nowMs) {
    const WifiState state = link_.state();
    if (state == WifiState::Joined && lastState_ != WifiState::Joined) {
        platform_.log("WIFI", "connected");
        if (!server_) server_ = platform_.startServer();
        timeWanted_ = true;
    }
    if (state != WifiState::Joined && lastState_ == WifiState::Joined) {
        platform_.log("WIFI", state == WifiState::Off ? "off" : "the link stopped");
        timeAsked_ = false;
    }
    if (link_.trouble() != lastTrouble_) {
        lastTrouble_ = link_.trouble();
        if (lastTrouble_ == WifiTrouble::WrongPassword) platform_.log("WIFI", "the network did not accept the password");
        if (lastTrouble_ == WifiTrouble::Radio) platform_.log("WIFI", "the radio did not start");
    }
    lastState_ = state;
    const uint64_t count = access_.lastCount();
    if (count != heardCount_) {
        heardCount_ = count;
        std::lock_guard<std::mutex> guard(lock_);
        view_.pcHeard = count != 0;
        view_.pcHeardMs = nowMs;
    }
}

void NetworkCore::followTime(uint32_t nowMs) {
    uint32_t utc = 0, atMs = 0;
    const bool joined = link_.state() == WifiState::Joined;
    if (platform_.takeTime(utc, atMs)) {
        const uint32_t local = localSeconds(utc, zoneHours_, summerTime_);
        const bool good = believableTime(local, built_);
        timeAsked_ = false;
        timeMs_ = nowMs;
        timeWaitMs_ = good ? TIME_AGAIN_MS : TIME_RETRY_MS;
        std::lock_guard<std::mutex> guard(lock_);
        view_.time = good ? NetTime::Done : NetTime::NoAnswer;
        if (good) {
            timeKnown_ = true;
            view_.timeLocal = clockLocal_ = local;
            clockAtMs_ = atMs;
            clockReady_ = true;
        }
        return;
    }
    if (timeAsked_ && nowMs - timeMs_ >= TIME_ANSWER_MS) {
        timeAsked_ = false;
        timeMs_ = nowMs;
        timeWaitMs_ = TIME_RETRY_MS;
        std::lock_guard<std::mutex> guard(lock_);
        view_.time = NetTime::NoAnswer;
    }
    if (!joined || timeAsked_ || (!timeWanted_ && nowMs - timeMs_ < timeWaitMs_)) return;
    timeWanted_ = false;
    timeAsked_ = true;
    timeMs_ = nowMs;
    platform_.askTime();
    std::lock_guard<std::mutex> guard(lock_);
    view_.time = NetTime::Asking;
}

void NetworkCore::publish(uint32_t nowMs) {
    (void)nowMs;
    char address[16] = "";
    int8_t rssi = 0;
    const bool joined = link_.state() == WifiState::Joined;
    if (joined) platform_.address(address, rssi);
    std::lock_guard<std::mutex> guard(lock_);
    view_.on = link_.state() != WifiState::Off && !stopping_;
    view_.stopping = stopping_;
    view_.link = link_.state();
    view_.trouble = link_.trouble();
    snprintf(view_.name, sizeof(view_.name), "%s", link_.name());
    snprintf(view_.address, sizeof(view_.address), "%s", address);
    view_.rssi = rssi;
    view_.searching = link_.searching();
    view_.searches = link_.searches();
    view_.seenCount = link_.seen();
    for (uint8_t i = 0; i < view_.seenCount; ++i) {
        view_.seen[i] = link_.network(i);
        view_.known[i] = store_.find(view_.seen[i].name) != nullptr;
    }
    for (uint8_t i = 0; i < store_.count(); ++i) {
        uint8_t at = 0;
        while (at < link_.seen() && strcmp(link_.network(at).name, store_.network(i).name) != 0) ++at;
        if (at < link_.seen()) continue;
        SeenNetwork &away = view_.seen[view_.seenCount];
        snprintf(away.name, sizeof(away.name), "%s", store_.network(i).name);
        away.rssi = 0;
        away.locked = store_.network(i).password[0] != '\0';
        view_.known[view_.seenCount++] = true;
    }
    view_.rememberedCount = store_.count();
    view_.liveAllowed = liveAllowed_;
    view_.liveOn = api_.liveOn();
    view_.filesOn = api_.filesOn();
}

// ---- The interface -----------------------------------------------------------

void NetworkCore::view(NetView &out) {
    {
        std::lock_guard<std::mutex> guard(lock_);
        out = view_;
    }
    const uint32_t nowMs = platform_.now();
    out.paired = access_.paired();
    out.pairing = access_.pairing(nowMs, out.code, out.codeLeftMs);
    out.update = update_.view(nowMs);
}

void NetworkCore::turn(bool on) {
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.wifi = on ? 1 : 0;
    view_.on = on; // the switch moves at once
}

void NetworkCore::search() {
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.search = true;
    view_.searching = true;
}

void NetworkCore::join(const char *name, const char *password) {
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.join = Join::Written;
    snprintf(wishes_.network.name, sizeof(wishes_.network.name), "%s", name);
    snprintf(wishes_.network.password, sizeof(wishes_.network.password), "%s", password);
}

void NetworkCore::joinKnown(const char *name) {
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.join = Join::Known;
    snprintf(wishes_.network.name, sizeof(wishes_.network.name), "%s", name);
}

void NetworkCore::forget(const char *name) {
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.forget = true;
    snprintf(wishes_.forgetName, sizeof(wishes_.forgetName), "%s", name);
}

void NetworkCore::allowLive(bool on) {
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.live = on ? 1 : 0;
    view_.liveAllowed = on;
}

void NetworkCore::askTime() {
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.time = true;
    view_.time = NetTime::Asking;
}

void NetworkCore::openPairing() {
    uint32_t number = 0;
    platform_.random(reinterpret_cast<uint8_t *>(&number), sizeof(number));
    access_.openPairing(number, platform_.now());
}

void NetworkCore::forgetPc() {
    access_.forget();
    std::lock_guard<std::mutex> guard(lock_);
    wishes_.forgetPc = true;
    wishes_.saveKey = false;
    view_.pcHeard = false;
}

bool NetworkCore::takeClock(uint32_t &local) {
    std::lock_guard<std::mutex> guard(lock_);
    if (!clockReady_) return false;
    clockReady_ = false;
    local = clockLocal_ + (platform_.now() - clockAtMs_) / 1000;
    return true;
}

// ---- The server --------------------------------------------------------------

void NetworkCore::status(BoardStatus &status) {
    platform_.facts(status);
    if (timeKnown_) status.clock = "net";
    std::lock_guard<std::mutex> guard(lock_);
    status.rssi = view_.rssi;
}

void NetworkCore::saveKey(const uint8_t (&key)[SHA256_BYTES]) {
    std::lock_guard<std::mutex> guard(lock_);
    memcpy(wishes_.key, key, sizeof(wishes_.key));
    wishes_.saveKey = true;
    wishes_.forgetPc = false;
}

void NetworkCore::restart() {
    restartMs_ = platform_.now();
    restart_ = true;
}
