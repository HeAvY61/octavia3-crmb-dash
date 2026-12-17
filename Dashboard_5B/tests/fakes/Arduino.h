#pragma once
// Minimal Arduino replacement for tests/test_rtc_manager.cpp. Not compiled by Arduino.
#include <cstddef>
#include <cstdint>
#include <cstring>
using TickType_t = uint32_t;
#define pdMS_TO_TICKS(ms) (ms)
