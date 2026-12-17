#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sha256.h"

/*
 * What the board remembers about the network: at most three networks with their passwords, the
 * key of the paired PC and the two switches. Where: src/net/net_memory.h. The Wi-Fi library of
 * the ESP32 writes nothing itself.
 *
 * Names, passwords and the key are never written in a log, in a capture or on USB.
 * Only the network task uses this. No Arduino dependency: tests/test_wifi_link.cpp.
 */
constexpr size_t WIFI_NAME_SIZE = 33, WIFI_PASSWORD_SIZE = 65; // with the final zero

struct KnownNetwork {
    char name[WIFI_NAME_SIZE] = "";
    char password[WIFI_PASSWORD_SIZE] = ""; // empty: an open network
};

// Small values by name; on the board: SectorMemory.
class NetMemory {
public:
    virtual size_t read(const char *name, void *out, size_t size) = 0; // the bytes stored; 0 = none or another size
    virtual bool write(const char *name, const void *data, size_t size) = 0;
    virtual void erase(const char *name) = 0;

protected:
    ~NetMemory() = default;
};

class NetStore {
public:
    static constexpr uint8_t NETWORKS = 3;

    void begin(NetMemory &memory);

    // The last one used is the first.
    uint8_t count() const { return count_; }
    const KnownNetwork &network(uint8_t i) const { return networks_[i]; }
    const KnownNetwork *find(const char *name) const;
    // Also moves it to the front; a fourth one pushes out the oldest.
    void remember(const KnownNetwork &network);
    void forget(const char *name);

    bool hasKey() const { return hasKey_; }
    const uint8_t *key() const { return hasKey_ ? key_ : nullptr; }
    void saveKey(const uint8_t (&key)[SHA256_BYTES]);
    void forgetKey();

    bool wifiOn() const { return (switches_ & 1) != 0; }
    bool liveOn() const { return (switches_ & 2) != 0; }
    void setWifi(bool on) { setSwitch(1, on); }
    void setLive(bool on) { setSwitch(2, on); }

private:
    void save();
    void setSwitch(uint8_t bit, bool on);
    uint8_t place(const char *name) const; // count_ = unknown

    NetMemory *memory_ = nullptr;
    KnownNetwork networks_[NETWORKS];
    uint8_t count_ = 0;
    uint8_t key_[SHA256_BYTES] = {};
    bool hasKey_ = false;
    uint8_t switches_ = 0;
};
