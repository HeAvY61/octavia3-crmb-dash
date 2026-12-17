#include "light_sensor.h"

#if DASH_LIGHT_SENSOR_BACKEND == 0
// Disabled mode: no I2C transactions, brightness stays manual.
LightSensor lightSensor;
bool LightSensor::begin() { return false; }
bool LightSensor::readLux(float &lux) { (void)lux; return false; }
const char *LightSensor::backendName() const { return "disabled"; }
#else

#include <driver/i2c.h>

#if DASH_LIGHT_SENSOR_BACKEND != 1 && DASH_LIGHT_SENSOR_BACKEND != 2
#error "DASH_LIGHT_SENSOR_BACKEND must be 0 (off), 1 (VEML7700) or 2 (LDR/ADS1115)"
#endif

namespace {
constexpr i2c_port_t BUS = I2C_NUM_0; // Bus already initialised by the board.
constexpr TickType_t TIMEOUT = pdMS_TO_TICKS(25);

#if DASH_LIGHT_SENSOR_BACKEND == 1
constexpr uint8_t ADDRESS = 0x10;
bool writeConfig() {
    // ALS_GAIN x1/8, 100 ms integration, sensor on; low byte first.
    const uint8_t command[3] = {0x00, 0x00, 0x10};
    return i2c_master_write_to_device(BUS, ADDRESS, command, sizeof(command), TIMEOUT) == ESP_OK;
}
bool readValue(uint16_t &raw) {
    const uint8_t registerAddress = 0x04; // ALS_DATA
    uint8_t data[2] = {};
    if (i2c_master_write_read_device(BUS, ADDRESS, &registerAddress, 1,
                                     data, sizeof(data), TIMEOUT) != ESP_OK) return false;
    raw = static_cast<uint16_t>(data[0] | (static_cast<uint16_t>(data[1]) << 8));
    return true;
}
#else
constexpr uint8_t ADDRESS = 0x48;
bool writeConfig() {
    // ADS1115: AIN0/GND, +/-4.096 V, continuous mode, 128 SPS.
    const uint8_t command[3] = {0x01, 0xC2, 0x83};
    return i2c_master_write_to_device(BUS, ADDRESS, command, sizeof(command), TIMEOUT) == ESP_OK;
}
bool readValue(uint16_t &raw) {
    const uint8_t registerAddress = 0x00; // Conversion register
    uint8_t data[2] = {};
    if (i2c_master_write_read_device(BUS, ADDRESS, &registerAddress, 1,
                                     data, sizeof(data), TIMEOUT) != ESP_OK) return false;
    raw = static_cast<uint16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
    return true;
}
#endif
}

LightSensor lightSensor;

bool LightSensor::begin() {
    available_ = writeConfig();
    return available_;
}

bool LightSensor::readLux(float &lux) {
    if (!available_) return false;
    uint16_t raw = 0;
    if (!readValue(raw)) return false;
#if DASH_LIGHT_SENSOR_BACKEND == 1
    // VEML7700: gain x1/8 and 100 ms integration => 0.4608 lx/count.
    lux = static_cast<float>(raw) * 0.4608f;
#else
    // LDR on top to 3.3 V, fixed 10 kOhm resistor below, junction to AIN0.
    // Without calibrating the photoresistor this is a relative 0..1000
    // scale, not physical lux. Automatic mapping uses this scale separately.
    lux = static_cast<float>(raw & 0x7FFFU) * (1000.0f / 26400.0f);
    if (lux > 1000.0f) lux = 1000.0f;
#endif
    return true;
}

const char *LightSensor::backendName() const {
#if DASH_LIGHT_SENSOR_BACKEND == 1
    return "VEML7700";
#else
    return "LDR/ADS1115";
#endif
}

#endif // DASH_LIGHT_SENSOR_BACKEND == 0
