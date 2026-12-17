#include "wifi_link.h"

#include <stdio.h>
#include <string.h>

void WifiLink::turn(bool on) {
    if (on == (state_ != WifiState::Off)) return;
    trouble_ = WifiTrouble::None;
    searching_ = askedSearch_ = askedJoin_ = fromUser_ = false;
    seenCount_ = 0;
    tries_ = 0;
    refused_[0] = '\0';
    wanted_ = KnownNetwork();
    waitMs_ = FIRST_WAIT_MS;
    if (!on) {
        radio_->leave();
        radio_->stop();
        state_ = WifiState::Off;
        return;
    }
    const bool started = radio_->start();
    state_ = started ? WifiState::Searching : WifiState::Broken;
    if (!started) trouble_ = WifiTrouble::Radio;
    askedSearch_ = started;
}

void WifiLink::search() {
    if (state_ != WifiState::Off && state_ != WifiState::Broken) askedSearch_ = true;
}

void WifiLink::join(const char *name, const char *password) {
    if (state_ == WifiState::Off || state_ == WifiState::Broken || name[0] == '\0') return;
    snprintf(wanted_.name, sizeof(wanted_.name), "%s", name);
    snprintf(wanted_.password, sizeof(wanted_.password), "%s", password);
    askedJoin_ = fromUser_ = true;
    tries_ = 0;
}

void WifiLink::joinKnown(const char *name) {
    const KnownNetwork *known = store_->find(name);
    if (known == nullptr) return;
    const KnownNetwork copy = *known;
    join(copy.name, copy.password);
}

void WifiLink::forget(const char *name) {
    store_->forget(name);
    if (strcmp(refused_, name) == 0) refused_[0] = '\0';
    if (strcmp(wanted_.name, name) != 0) return;
    wanted_ = KnownNetwork();
    askedJoin_ = fromUser_ = false;
    if (state_ != WifiState::Joining && state_ != WifiState::Joined) return;
    radio_->leave();
    state_ = WifiState::Searching;
    askedSearch_ = true;
}

// ---- Steps -------------------------------------------------------------------

void WifiLink::startSearch(uint32_t nowMs) {
    askedSearch_ = false;
    searching_ = radio_->search();
    searchMs_ = nowMs;
    if (state_ != WifiState::Joined) state_ = WifiState::Searching;
    if (!searching_ && state_ != WifiState::Joined) wait(nowMs);
}

void WifiLink::readFound(uint32_t nowMs) {
    SeenNetwork found[SEEN];
    const int count = radio_->found(found, SEEN);
    if (count == WifiRadio::SEARCHING && nowMs - searchMs_ < SEARCH_MS) return;
    searching_ = false;
    ++searches_;
    if (count >= 0) {
        seenCount_ = 0;
        for (int i = 0; i < count; ++i) {
            if (found[i].name[0] == '\0') continue; // a hidden one
            uint8_t at = 0;
            while (at < seenCount_ && strcmp(seen_[at].name, found[i].name) != 0) ++at;
            if (at < seenCount_ && seen_[at].rssi >= found[i].rssi) continue;
            if (at == seenCount_) ++seenCount_;
            for (; at > 0 && seen_[at - 1].rssi < found[i].rssi; --at) seen_[at] = seen_[at - 1];
            seen_[at] = found[i];
        }
    }
    if (state_ == WifiState::Searching) choose(nowMs);
}

// The strongest network with a known password. If there is none, the last one used: a hidden
// network does not appear in a search.
void WifiLink::choose(uint32_t nowMs) {
    const KnownNetwork *best = nullptr;
    for (uint8_t i = 0; i < seenCount_ && best == nullptr; ++i)
        if (strcmp(seen_[i].name, refused_) != 0) best = store_->find(seen_[i].name);
    for (uint8_t i = 0; i < store_->count() && best == nullptr; ++i)
        if (strcmp(store_->network(i).name, refused_) != 0) best = &store_->network(i);
    if (best == nullptr) {
        if (store_->count() == 0 && trouble_ == WifiTrouble::None) trouble_ = WifiTrouble::NothingKnown;
        wait(nowMs);
        return;
    }
    wanted_ = *best;
    fromUser_ = false;
    startJoin(nowMs);
}

void WifiLink::startJoin(uint32_t nowMs) {
    askedJoin_ = false;
    radio_->leave();
    radio_->join(wanted_.name, wanted_.password);
    state_ = WifiState::Joining;
    sinceMs_ = nowMs;
}

void WifiLink::wait(uint32_t nowMs) {
    state_ = WifiState::Waiting;
    sinceMs_ = nowMs;
}

void WifiLink::failed(WifiTrouble trouble, uint32_t nowMs) {
    radio_->leave();
    trouble_ = trouble;
    if (trouble == WifiTrouble::WrongPassword && ++tries_ < TRIES) return startJoin(nowMs);
    if (trouble == WifiTrouble::WrongPassword) snprintf(refused_, sizeof(refused_), "%s", wanted_.name);
    tries_ = 0;
    fromUser_ = false;
    wait(nowMs);
}

void WifiLink::poll(uint32_t nowMs) {
    if (state_ == WifiState::Off || state_ == WifiState::Broken) return;
    if (searching_) readFound(nowMs);
    if (askedJoin_ && !searching_) {
        trouble_ = WifiTrouble::None;
        refused_[0] = '\0';
        return startJoin(nowMs);
    }
    if (askedSearch_ && !searching_ && state_ != WifiState::Joining) return startSearch(nowMs);
    const uint32_t age = nowMs - sinceMs_;
    if (state_ == WifiState::Joining) {
        switch (radio_->state()) {
            case RadioState::Joined:
                store_->remember(wanted_);
                trouble_ = WifiTrouble::None;
                tries_ = 0;
                waitMs_ = FIRST_WAIT_MS;
                state_ = WifiState::Joined;
                break;
            case RadioState::WrongPassword: failed(WifiTrouble::WrongPassword, nowMs); break;
            case RadioState::NotFound: failed(WifiTrouble::NotFound, nowMs); break;
            default:
                if (age >= JOIN_MS) failed(WifiTrouble::NoAnswer, nowMs);
        }
    } else if (state_ == WifiState::Joined) {
        if (radio_->state() != RadioState::Joined) {
            radio_->leave();
            wait(nowMs);
        }
    } else if (state_ == WifiState::Waiting && age >= waitMs_ && !searching_) {
        // Nothing to look for: the next search is the one the user asks for.
        bool known = false;
        for (uint8_t i = 0; i < store_->count(); ++i) known = known || strcmp(store_->network(i).name, refused_) != 0;
        if (!known) return;
        waitMs_ = waitMs_ * 2 < LAST_WAIT_MS ? waitMs_ * 2 : LAST_WAIT_MS;
        startSearch(nowMs);
    }
}
