#pragma once

#include <Arduino.h>

// 0: disabled (default, the sensor is not fitted);
// 1: VEML7700 on I2C; 2: LDR on ADS1115 A0.
// Can be overridden from build_opt.h with -DDASH_LIGHT_SENSOR_BACKEND=1.
#ifndef DASH_LIGHT_SENSOR_BACKEND
#define DASH_LIGHT_SENSOR_BACKEND 0
#endif

class LightSensor {
public:
    bool begin();
    bool readLux(float &lux);
    bool isAvailable() const { return available_; }
    const char *backendName() const;
private:
    bool available_ = false;
};

extern LightSensor lightSensor;
