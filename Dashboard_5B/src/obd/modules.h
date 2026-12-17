#pragma once

#include <stdint.h>

#include "../obd_client.h"

/*
 * V13.9: the reads that do not belong to the pages: who the car is (engine code, VIN) and three
 * values that the engine ECU does not have (oil temperature from the instrument cluster, gear
 * and clutch temperatures from the automatic gearbox).
 *
 * This table is the whole list. Each row is one read-only request, always the same eight bytes;
 * there are no sessions and no other services for these computers. The identifiers of the
 * cluster and of the gearbox come from public lists and were not seen on our cars: every
 * answer is kept raw, written to the log and checked before it is shown (src/module_values.h).
 */

namespace obd {

constexpr uint8_t VIN_SERVICE = 0x09;
constexpr uint8_t NO_MODULE = 0xFF;

struct ModuleRead {
    uint32_t requestId;
    uint32_t replyId;
    uint8_t service;     // 22, or 09 for the VIN
    uint16_t id;
    uint8_t length;      // bytes of the answer, after the identifier
    uint32_t intervalMs; // 0: once
    const char *name;    // for the log
};

extern const ModuleRead MODULES[OBD_MODULE_COUNT];

// A read without an answer is tried again after this long, three times; then it rests.
constexpr uint32_t MODULE_RETRY_MS = 5000;
constexpr uint8_t MODULE_MAX_FAILURES = 3;
constexpr uint32_t MODULE_REST_MS = 60000;

} // namespace obd
