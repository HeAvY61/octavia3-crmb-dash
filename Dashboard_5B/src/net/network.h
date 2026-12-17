#pragma once

#include <stdint.h>

#include "network_core.h"

// What the network needs from the rest of the board. Called from its tasks, so only values that can be read from there.
struct NetworkHooks {
    void (*facts)(BoardStatus &status);
    bool (*engineOff)();
    void (*log)(const char *type, const char *text);
    bool (*screenDark)(); // the light is off, so the flash may be written
};

// Reads what is remembered about the network. It may erase the flash, which stops the screen for a
// moment, so it is called before there is a picture.
void beginNetworkMemory();

// After beginNetworkMemory(). Starts the network task; the radio only if the user has turned Wi-Fi on. nullptr: no memory.
// version must stay valid. built: the day of the program, seconds since 2000.
NetworkCore *beginNetwork(const char *version, uint32_t boot, uint32_t built, bool trial, const NetworkHooks &hooks);
