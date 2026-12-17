#pragma once
// Fake legacy I2C driver: the test owns the register file of the PCF85063.
#include <cstddef>
#include <cstdint>
typedef int i2c_port_t;
typedef int esp_err_t;
#define I2C_NUM_0 0
#define ESP_OK 0
esp_err_t i2c_master_write_read_device(i2c_port_t port, uint8_t address, const uint8_t *out, size_t outSize,
                                       uint8_t *in, size_t inSize, uint32_t timeout);
esp_err_t i2c_master_write_to_device(i2c_port_t port, uint8_t address, const uint8_t *data, size_t size,
                                     uint32_t timeout);
