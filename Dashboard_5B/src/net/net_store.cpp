#include "net_store.h"

#include <string.h>

namespace {
constexpr char NETWORKS_NAME[] = "networks", KEY_NAME[] = "key", SWITCHES_NAME[] = "switches";

bool ends(const char *text, size_t size) { return memchr(text, 0, size) != nullptr; }
} // namespace

void NetStore::begin(NetMemory &memory) {
    memory_ = &memory;
    count_ = 0;
    KnownNetwork stored[NETWORKS];
    if (memory.read(NETWORKS_NAME, stored, sizeof(stored)) == sizeof(stored)) {
        for (const KnownNetwork &x : stored)
            if (x.name[0] != '\0' && ends(x.name, sizeof(x.name)) && ends(x.password, sizeof(x.password))) networks_[count_++] = x;
    }
    hasKey_ = memory.read(KEY_NAME, key_, sizeof(key_)) == sizeof(key_);
    if (memory.read(SWITCHES_NAME, &switches_, 1) != 1) switches_ = 0; // all off until the user turns them on
}

uint8_t NetStore::place(const char *name) const {
    uint8_t i = 0;
    while (i < count_ && strcmp(networks_[i].name, name) != 0) ++i;
    return i;
}

const KnownNetwork *NetStore::find(const char *name) const {
    const uint8_t i = place(name);
    return i < count_ ? &networks_[i] : nullptr;
}

void NetStore::save() {
    for (uint8_t i = count_; i < NETWORKS; ++i) networks_[i] = KnownNetwork();
    if (count_ == 0) memory_->erase(NETWORKS_NAME);
    else memory_->write(NETWORKS_NAME, networks_, sizeof(networks_));
}

void NetStore::remember(const KnownNetwork &network) {
    if (network.name[0] == '\0') return;
    KnownNetwork first;
    memcpy(&first, &network, sizeof(first));
    uint8_t i = place(first.name);
    if (i == 0 && count_ > 0 && strcmp(networks_[0].password, first.password) == 0) return; // the same: the memory is not written
    if (i == count_) {
        if (count_ < NETWORKS) ++count_;
        i = static_cast<uint8_t>(count_ - 1);
    }
    for (; i > 0; --i) networks_[i] = networks_[i - 1];
    networks_[0] = first;
    save();
}

void NetStore::forget(const char *name) {
    uint8_t i = place(name);
    if (i == count_) return;
    for (--count_; i < count_; ++i) networks_[i] = networks_[i + 1];
    save();
}

void NetStore::saveKey(const uint8_t (&key)[SHA256_BYTES]) {
    memcpy(key_, key, sizeof(key_));
    hasKey_ = true;
    memory_->write(KEY_NAME, key_, sizeof(key_));
}

void NetStore::forgetKey() {
    memset(key_, 0, sizeof(key_));
    hasKey_ = false;
    memory_->erase(KEY_NAME);
}

void NetStore::setSwitch(uint8_t bit, bool on) {
    const uint8_t now = static_cast<uint8_t>(on ? switches_ | bit : switches_ & ~bit);
    if (now == switches_) return;
    switches_ = now;
    memory_->write(SWITCHES_NAME, &switches_, 1);
}
