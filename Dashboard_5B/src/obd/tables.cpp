#include "tables.h"

#include <math.h>

namespace obd {

bool isAskedByPage(ObdFocus focus, ObdSignal signal) {
    if (focus == ObdFocus::Egt) return signal == ObdSignal::Egt1 || signal == ObdSignal::Egt3 || signal == ObdSignal::Egt4;
    return (focus == ObdFocus::Dpf || focus == ObdFocus::Car) && isPageSignal(signal) && signal != ObdSignal::OilTempUds;
}

uint8_t extraIndex(uint16_t pid) {
    uint8_t i = 0;
    while (i < OBD_EXTRA_COUNT && EXTRA_PIDS[i] != pid) ++i;
    return i;
}

uint8_t findRequest(uint8_t service, uint16_t id) {
    for (uint8_t i = 0; i < CANDIDATES_SIZE; ++i) {
        if (CANDIDATES[i].service == service && CANDIDATES[i].id == id) return i;
    }
    return 0xFF;
}

bool hasCandidate(ObdSignal signal) {
    for (const Candidate &candidate : CANDIDATES) {
        if (candidate.signal == signal) return true;
    }
    return false;
}

float decode(uint8_t pid, const uint8_t *d) {
    switch (pid) {
        case 0x01: return static_cast<float>(d[0] & 0x7F);
        case 0x04: return d[0] * 100.0f / 255.0f;
        case 0x0B:
        case 0x0D:
        case 0x33: return d[0];
        case 0x05:
        case 0x0F:
        case 0x5C: return d[0] - 40.0f;
        case 0x0C: return word16(d) / 4.0f;
        case 0x42: return word16(d) / 1000.0f;
        case 0x62: return d[0] - 125.0f;
        case 0x63: return word16(d);
        default:   return NAN; // a PID without its formula gives no value
    }
}

bool decode(const Candidate &candidate, const uint8_t *payload, uint8_t length, float &value) {
    if (length != candidate.length) return false;
    if (candidate.supportBit != ALWAYS && ((payload[0] >> candidate.supportBit) & 1) == 0) return false;
    const uint8_t *d = payload + candidate.offset;
    float raw = 0;
    switch (candidate.raw) {
        case Raw::U8:  raw = d[0]; break;
        case Raw::U16: raw = word16(d); break;
        case Raw::S16: raw = static_cast<int16_t>(word16(d)); break;
        case Raw::U32: raw = static_cast<float>((static_cast<uint32_t>(word16(d)) << 16) | word16(d + 2)); break;
    }
    value = raw / static_cast<float>(candidate.divisor) + candidate.bias;
    return true;
}

bool plausible(ObdSignal signal, float value) {
    switch (signal) {
        case ObdSignal::SootCalculated: return value >= -10 && value <= 100;
        case ObdSignal::SootMeasured:   return value >= -50 && value <= 100;
        case ObdSignal::AshMass:        return value >= 0 && value <= 150;
        case ObdSignal::DpfDistance:    return value >= 0 && value <= 5000;
        case ObdSignal::DpfPressure:    return value >= -100 && value <= 1500;
        case ObdSignal::Egt1:
        case ObdSignal::Egt3:
        case ObdSignal::Egt4:           return value >= -300 && value <= 1300;
        case ObdSignal::OilTempUds:     return value >= -50 && value <= 200;
        default:                        return true;
    }
}

const char *unit(ObdSignal signal) {
    switch (signal) {
        case ObdSignal::SootCalculated:
        case ObdSignal::SootMeasured:
        case ObdSignal::AshMass:     return " g";
        case ObdSignal::DpfDistance: return " km";
        case ObdSignal::DpfPressure: return " hPa";
        case ObdSignal::RegenLock:   return "";
        default:                     return " C";
    }
}

} // namespace obd
