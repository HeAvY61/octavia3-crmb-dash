#include "last_values.h"

#include <math.h>

namespace {

constexpr uint32_t bit(uint8_t index) { return 1UL << index; }
constexpr uint32_t bit(ObdSignal signal) { return bit(static_cast<uint8_t>(signal)); }
constexpr uint32_t AMBIENT = bit(LastValuesData::SIGNALS);
constexpr uint32_t KEPT =
    bit(ObdSignal::CoolantTemp) | bit(ObdSignal::OilTemp) | bit(ObdSignal::OilTempUds) | bit(ObdSignal::IntakeAirTemp) |
    bit(ObdSignal::EcuVoltage) | bit(ObdSignal::DtcCount) | bit(ObdSignal::SootCalculated) | bit(ObdSignal::SootMeasured) |
    bit(ObdSignal::AshVolume) | bit(ObdSignal::AshMass) | bit(ObdSignal::DpfDistance) |
    bit(ObdSignal::Egt1) | bit(ObdSignal::Egt3) | bit(ObdSignal::Egt4);

} // namespace

bool LastValues::keeps(ObdSignal signal) { return signal < ObdSignal::Count && (KEPT & bit(signal)) != 0; }

bool LastValues::valid(const LastValuesData &data) {
    if (data.version != LastValuesData::VERSION || data.count != LastValuesData::SIGNALS) return false;
    if ((data.known & ~(KEPT | AMBIENT)) != 0 || !isfinite(data.ambientC)) return false;
    for (const float value : data.values)
        if (!isfinite(value)) return false;
    return true;
}

void LastValues::seen(uint8_t index, float value, uint32_t nowMs) {
    now_[index] = value;
    atMs_[index] = nowMs;
    seen_ |= bit(index);
}

void LastValues::note(ObdSignal signal, const ObdReading &reading, uint32_t nowMs) {
    if (keeps(signal) && reading.state == ObdState::Value && isfinite(reading.value)) seen(static_cast<uint8_t>(signal), reading.value, nowMs);
}

void LastValues::noteAmbient(float celsius, uint32_t nowMs) {
    if (isfinite(celsius)) seen(LastValuesData::SIGNALS, celsius, nowMs);
}

void LastValues::keep(uint32_t nowMs, uint32_t clockSec) {
    if (!started_ || nowMs - keptMs_ > ROUND_MS) {
        started_ = true;
        startMs_ = nowMs;
        earlier_ = !empty();
    }
    keptMs_ = nowMs;
    if (earlier_ && nowMs - startMs_ < ROUND_MS) return;
    earlier_ = false;
    for (uint8_t i = 0; i <= LastValuesData::SIGNALS; ++i)
        if (nowMs - atMs_[i] > ROUND_MS) seen_ &= ~bit(i);
    if (seen_ == 0) return;
    data_.known = seen_;
    data_.clockSec = clockSec;
    for (uint8_t i = 0; i < LastValuesData::SIGNALS; ++i) data_.values[i] = now_[i];
    data_.ambientC = now_[LastValuesData::SIGNALS];
}

ObdReading LastValues::at(ObdSignal signal) const {
    ObdReading reading;
    if (!keeps(signal) || (data_.known & bit(signal)) == 0) return reading;
    reading.value = data_.values[static_cast<uint8_t>(signal)];
    reading.state = ObdState::Value;
    return reading;
}

bool LastValues::ambient(float &celsius) const {
    celsius = data_.ambientC;
    return (data_.known & AMBIENT) != 0;
}

bool LastValues::restore(const LastValuesData &data) {
    if (!valid(data)) return false;
    data_ = data;
    return true;
}
