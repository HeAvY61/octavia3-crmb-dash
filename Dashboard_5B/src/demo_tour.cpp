#include "demo_tour.h"

#include "config.h"

namespace {

constexpr uint8_t STEPS = sizeof(TOUR_STEPS) / sizeof(TOUR_STEPS[0]);

constexpr float IDLE_RPM = 830;
// rpm for each km/h, as measured on the car, and the speed at which the next gear comes.
constexpr float RPM_PER_KMH[] = {110.9f, 57.6f, 37.1f, 25.6f, 20.2f};
constexpr float SHIFT_KMH[] = {18, 38, 58, 78};
constexpr float CRUISE_KMH = 88;
constexpr uint32_t START_MS = 800, CRUISE_MS = 8800;

float between(float from, float to, float part) { return from + (to - from) * part; }

} // namespace

uint8_t DemoTour::count() { return STEPS; }

const TourStep &DemoTour::step() const { return TOUR_STEPS[index_]; }

void DemoTour::start(uint32_t nowMs) {
    running_ = true;
    index_ = 0;
    startMs_ = nowMs;
    elapsedMs_ = 0;
}

void DemoTour::update(uint32_t nowMs) {
    if (!running_) return;
    elapsedMs_ = nowMs - startMs_;
    uint32_t end = 0;
    for (uint8_t i = 0; i < STEPS; ++i) {
        end += TOUR_STEPS[i].seconds * 1000UL;
        if (elapsedMs_ >= end) continue;
        index_ = i;
        return;
    }
    running_ = false;
}

DemoValues demoValues(uint32_t elapsedMs, bool regenerating) {
    DemoValues v;
    const float part = elapsedMs <= START_MS ? 0.0f : elapsedMs >= CRUISE_MS ? 1.0f :
                       static_cast<float>(elapsedMs - START_MS) / (CRUISE_MS - START_MS);
    const float ripple = static_cast<float>(elapsedMs / 1000U * 7U % 11U) - 5.0f; // -5...5, another one each second
    v.speed = CRUISE_KMH * part;
    if (v.speed > 0.0f) {
        while (v.gear < sizeof(SHIFT_KMH) / sizeof(SHIFT_KMH[0]) && v.speed >= SHIFT_KMH[v.gear]) ++v.gear;
        v.rpm = v.speed * RPM_PER_KMH[v.gear++];
    }
    if (v.rpm < IDLE_RPM) v.rpm = IDLE_RPM + ripple * 2.0f;
    const float load = part == 0.0f ? 0.0f : part < 1.0f ? 1.0f : 0.45f; // standing, accelerating, steady
    v.loadPercent = between(18, 72, load) + ripple;
    v.torquePercent = between(12, 60, load) + ripple;
    v.intakeKpa = between(101, 195, load) + ripple;
    v.coolantC = 89;
    v.oilC = between(94, 97, part);
    v.intakeAirC = between(31, 36, part);
    v.batteryV = 14.2f + ripple * 0.02f;
    v.regenerating = regenerating;
    v.sootG = regenerating ? 15.6f : 17.2f;
    v.egt1C = (regenerating ? 520 : between(260, 430, load)) + ripple;
    v.egt3C = (regenerating ? 612 : between(210, 280, load)) + ripple;
    v.egt4C = (regenerating ? 590 : between(190, 250, load)) + ripple;
    v.dpfHpa = between(7, 62, part) + ripple * 0.5f;
    return v;
}

void fillDemoExhaust(const DemoValues &values, DpfInput &input) {
    const auto set = [](ObdReading &reading, float value) {
        reading.value = value;
        reading.state = ObdState::Value;
        reading.standard = true; // nothing to confirm about an invented value
    };
    set(input.at(DpfRow::SootCalculated), values.sootG * 0.6f);
    set(input.at(DpfRow::SootMeasured), values.sootG);
    set(input.at(DpfRow::AshMass), 28.4f);
    set(input.at(DpfRow::Pressure), values.dpfHpa);
    set(input.at(DpfRow::Offset), 0.4f);
    set(input.at(DpfRow::Distance), 287);
    set(input.at(DpfRow::Lock), 0);
    set(input.at(DpfRow::Egt1), values.egt1C);
    set(input.at(DpfRow::Egt3), values.egt3C);
    set(input.at(DpfRow::Egt4), values.egt4C);
    set(input.rpm, values.rpm);
    input.ecuRegen = values.regenerating ? DpfRegenSignal::On : DpfRegenSignal::Off;
}
