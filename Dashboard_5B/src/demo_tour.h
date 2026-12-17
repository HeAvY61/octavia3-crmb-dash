#pragma once

#include <stdint.h>

#include "dpf_analysis.h"

/*
 * V13.4: DEMO is a tour that the user starts from Settings. It opens the pages of TOUR_STEPS
 * (src/config.h) one after the other, once, with invented values that agree with each other.
 *
 * No Arduino or LVGL dependency: tests/test_demo_tour.cpp.
 */
struct TourStep {
    uint8_t page;      // PageId
    uint8_t seconds;
    bool regenerating; // the DPF is shown burning its soot
};

class DemoTour {
public:
    void start(uint32_t nowMs);
    void stop() { running_ = false; }
    void update(uint32_t nowMs); // after the last page it stops by itself
    bool running() const { return running_; }
    const TourStep &step() const;
    uint8_t number() const { return index_ + 1; } // from 1
    uint32_t startMs() const { return startMs_; }
    uint32_t elapsedMs() const { return elapsedMs_; } // at the last update()
    static uint8_t count();

private:
    bool running_ = false;
    uint8_t index_ = 0;
    uint32_t startMs_ = 0, elapsedMs_ = 0;
};

// A drive: from standstill to 88 km/h through five gears, then steady.
struct DemoValues {
    float speed = 0, rpm = 0;
    uint8_t gear = 0; // 0: none
    float loadPercent = 0, torquePercent = 0, intakeKpa = 0;
    float coolantC = 0, oilC = 0, intakeAirC = 0, batteryV = 0;
    float egt1C = 0, egt3C = 0, egt4C = 0, dpfHpa = 0, sootG = 0;
    bool regenerating = false;
};
DemoValues demoValues(uint32_t elapsedMs, bool regenerating);
void fillDemoExhaust(const DemoValues &values, DpfInput &input);
