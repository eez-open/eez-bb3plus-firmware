#pragma once

#include <stddef.h>
#include <stdint.h>

// Shared I2C bus (/dev/i2c-8) used by the touch controller (GSL1680) and the IO expander (TCA9554A).
// Safe to call from multiple threads: every transfer is a single I2C_RDWR ioctl and the kernel
// serializes transfers on the bus.

bool i2c_open();

bool i2c_write_register(uint8_t address, uint8_t reg, const uint8_t *data, size_t length);
bool i2c_read_register(uint8_t address, uint8_t reg, uint8_t *data, size_t length);
