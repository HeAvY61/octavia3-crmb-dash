#pragma once

#include <stdint.h>

/*
 * The protocol numbers and all the durations and limits of the ECU client.
 * The tables with the identifiers of each value are in tables.h.
 */

namespace obd {

constexpr uint32_t REQUEST_ID = 0x7DF;
constexpr uint32_t PHYSICAL_REQUEST_ID = 0x7E0;
constexpr uint32_t ENGINE_RESPONSE_ID = 0x7E8;
constexpr uint32_t GEARBOX_RESPONSE_ID = 0x7E9;
constexpr uint8_t MODE_01 = 0x01;
constexpr uint8_t READ_DID = 0x22;
constexpr uint8_t SESSION_CONTROL = 0x10;
constexpr uint8_t EXTENDED_SESSION = 0x03;
constexpr uint8_t DEFAULT_SESSION = 0x01;
// The VCDS services that reach the log, besides 10 and 22.
constexpr uint8_t SECURITY_ACCESS = 0x27;
constexpr uint8_t DEFINE_DID = 0x2C;
constexpr uint8_t TESTER_PRESENT = 0x3E;

constexpr uint32_t ONLINE_INTERVAL_MS = 50;      // at most 20 requests/s
constexpr uint32_t SEARCH_INTERVAL_MS = 1000;    // the first minute without a reply
constexpr uint32_t IDLE_INTERVAL_MS = 5000;      // then rarely, while the car is silent
constexpr uint32_t SEARCH_DURATION_MS = 60000;
constexpr uint32_t RESPONSE_TIMEOUT_MS = 250;
// After NRC 78, counted from the request. Shorter than the 5 s of the standard: engine
// speed, road speed and CAN mode expire after 3 s, and the screen must not lose the live
// values because of a single slow parameter. A short reply that arrives later is still used.
constexpr uint32_t RESPONSE_PENDING_MS = 1500;
// Up to 5 s after the request, the late reply is still ours.
constexpr uint32_t LATE_REPLY_MS = 3500;
constexpr uint32_t RAW_RPM_MAX_AGE_MS = 1000; // the rpm that belongs to a pressure reading
constexpr uint32_t LONG_FRAME_TIMEOUT_MS = 250;
constexpr uint32_t OTHER_TESTER_HOLD_MS = 5000;
// Engine and road speed expire quickly; the slow signals share a quarter of the
// requests, so they need a larger margin in order not to alternate with "--".
constexpr uint32_t FAST_VALUE_MAX_AGE_MS = 3000;
// After the engine stops, 22 10F9 jumps to exactly 0.0 C and stays there (seen on the
// car, 2026-12-15): a default, not a temperature. With the engine running it is a value.
constexpr uint16_t EGT4_DID = 0x10F9;
constexpr uint16_t EGT4_DEFAULT = 0x0AAB;
constexpr uint32_t SLOW_VALUE_MAX_AGE_MS = 15000;
// Parameters of the pages, read only for the log: one round takes ~16 s.
constexpr uint32_t BACKGROUND_VALUE_MAX_AGE_MS = 60000;
constexpr uint8_t MASK_MAX_RETRIES = 2;
// After this many attempts the mask is no longer awaited before trying the DIDs.
constexpr uint8_t MASK_LOST_RETRIES = 4;
// A lost mask is still requested, rarely, in between values.
constexpr uint32_t MASK_RETRY_INTERVAL_MS = 10000;
// How far the LVGL task's "now" can lag behind the last received frame.
constexpr uint32_t CLOCK_SKEW_MS = 1000;

// The DPF and EGT pages
constexpr uint8_t MAX_OTHERS_BETWEEN_RPM = 3;
constexpr uint32_t BACKGROUND_INTERVAL_MS = 2000; // the background requests, for the log
// V13.5: the DPF pressure with the engine stopped, so that its offset is learned in a short stop.
constexpr uint32_t STOPPED_PRESSURE_MS = 1000;
// Car page: a request of its own at least this far apart (alternating turbo and DPF). The rest
// stay ordinary requests, so the engine and road speed do not slow down more than on EGT.
constexpr uint32_t CAR_INTERVAL_MS = 200;
constexpr uint8_t BOOST_PID = 0x0B;
// V12.8: the values only for the log. At most one request each second (5 % of them).
constexpr uint32_t EXTRA_INTERVAL_MS = 1000;
constexpr uint8_t MAX_EXTRA_FAILURES = 3;
constexpr uint32_t LOST_EXTRA_RETRY_MS = 15000; // under EXTRA_TIMEOUT_MS
// V13.3: the study values. Only while the last PACE_REQUESTS took at most PACE_MS (15 requests/s).
constexpr uint32_t STUDY_INTERVAL_MS = 1000; // 500 took 11 % of the rpm readings
constexpr uint32_t SLOW_STUDY_INTERVAL_MS = 5000; // otherwise, for the rail and the pedal
constexpr uint8_t PACE_REQUESTS = 32;
constexpr uint32_t PACE_MS = 2133;
// V13: what is on the screen takes this many of three turns of the slow values.
constexpr uint8_t WISH_TURNS = 2;
// The values with a warning light (WARNING_PIDS in tables.h).
constexpr uint32_t WARNING_INTERVAL_MS = 2000;
// The oil warms up slowly, and the pages that read everything often do not need it.
constexpr uint16_t OIL_WAIT_MS = 10000;
constexpr uint8_t OIL_PID = 0x5C;
// Consecutive implausible values, counted at most once every 2 s: the EGT page asks
// 5 times per second, and at ignition-on a sensor can be wrong for a short time.
constexpr uint8_t MAX_BAD_VALUES = 3;
constexpr uint32_t BAD_VALUE_INTERVAL_MS = 2000;
// If replies come slowly, the road speed and the slow signals take the page's turn.
constexpr uint32_t SPEED_GUARD_MS = 1200;
constexpr uint32_t SLOW_GUARD_MS = 9000;
// Lost reply: the value is requested again before it expires.
constexpr uint32_t SPEED_LATE_MS = 1800;
constexpr uint32_t SPEED_REPEAT_MS = 300;
constexpr uint32_t SLOW_LATE_MS = 10000;
constexpr uint32_t SLOW_REPEAT_MS = 1500;
constexpr uint32_t EXHAUSTED_RETRY_MS = 600000;
constexpr uint8_t MAX_TIMEOUTS = 2;
constexpr uint8_t MAX_BUSY_RETRIES = 3;
constexpr uint16_t TIMEOUT_WAIT_MS = 1000;
constexpr uint16_t BUSY_WAIT_MS = 2000;
constexpr uint16_t KNOWN_SOURCE_WAIT_MS = 2000;
// A source that replies with NRC 78 holds up the other requests: ask it rarely.
constexpr uint16_t SLOW_SOURCE_WAIT_MS = 10000;
constexpr uint16_t STUCK_SOURCE_WAIT_MS = 60000;

// The extended session. The ECU returns to the default session by itself
// after ~5 s without any request (the S3 timer of ISO 14229). That is why
// it does not matter if the board loses power and never gets to send 10 01.
constexpr uint32_t KEEP_ALIVE_MS = 2000;
constexpr uint32_t KEEP_ALIVE_PAUSE_MS = 20; // until the next request; fits within the 50 ms
constexpr uint32_t ENGINE_RUNNING_MS = 1000;
constexpr uint32_t ENGINE_STOPPED_MS = 10000;
constexpr uint32_t SESSION_RETRY_MS[] = {2000, 10000, 60000};
// After 7F, counted from the last opening; the next step when the session lasted only briefly.
constexpr uint32_t SESSION_REOPEN_MS[] = {10000, 40000, 160000, 600000};
constexpr uint32_t SHORT_SESSION_MS = 20000;
constexpr uint8_t MAX_CLOSE_TRIES = 3;
// This many Mode 01 requests without any value since the opening: the session disturbs the reading.
constexpr uint8_t MAX_MODE_LOST = 5;
constexpr uint32_t HARM_RETRY_MS[] = {60000, 600000};
constexpr uint32_t OTHER_SOURCES = 1UL << 31; // for requests that are not in the source table

// The log
constexpr uint8_t RESULT_VALUE = 1;      // below 0x10, so different from any NRC
constexpr uint8_t RESULT_LAYOUT = 2;
constexpr uint8_t RESULT_NO_VALUE = 3;
constexpr uint8_t RESULT_NO_REPLY = 4;

} // namespace obd
