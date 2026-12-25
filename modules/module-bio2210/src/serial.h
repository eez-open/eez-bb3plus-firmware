/*
 * EEZ DIB BIO2210 firmware
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef SERIAL_H
#define SERIAL_H

////////////////////////////////////////////////////////////////////////////////
// serial.c - the serial buses for the devices of the user: UART (DOUT1 TX, DIN1
// RX), SPI master (DOUT2 SCK, DOUT3 MOSI, DIN2 MISO, any other free output as the
// chip select) and I2C master (SCL, SDA). All with the +VIO levels. The transfers
// are SCPI commands (COMMunicate).
//
// The UART and the SPI take their output pins (pins.h) while they are enabled.
// The I2C pins have no other function, but the bus is the one of the I/O expander
// and the EEPROM of the module: a device that holds SCL or SDA low stops them too.

#include "module.h"
#include "hw.h"

////////////////////////////////////////////////////////////////////////////////
// All off, the default settings. serial_reset is for *RST.
void serial_init(void);
void serial_reset(void);

////////////////////////////////////////////////////////////////////////////////
// UART, 8 data bits

#define UART_MIN_BAUD 300
#define UART_MAX_BAUD 3000000
#define UART_DEFAULT_BAUD 115200

typedef struct {
    int32_t baud;
    hw_uart_parity_t parity;
    uint8_t stop_bits; // 1 or 2
} uart_settings_t;

// The setters return 0 or the SCPI error. A changed setting restarts the UART if
// it is enabled: the bytes in its buffers are lost.
bb3_scpi_error_t uart_set_state(bool enabled);
bool uart_get_state(void);
bb3_scpi_error_t uart_set_settings(const uart_settings_t *settings);
const uart_settings_t *uart_get_settings(void);

bb3_scpi_error_t uart_transmit(const uint8_t *data, uint16_t size);

////////////////////////////////////////////////////////////////////////////////
// SPI, 8 bits, the most significant one first

typedef struct {
    // the clock is one of HW_SPI_CLOCK / (2 << prescaler)
    uint8_t prescaler;
    uint8_t mode; // 0 .. 3
    // the chip select, low in a transfer: 0 none, or the number of the output
    // (1 - DOUT1)
    uint8_t chip_select;
} spi_settings_t;

bb3_scpi_error_t spi_set_state(bool enabled);
bool spi_get_state(void);
bb3_scpi_error_t spi_set_settings(const spi_settings_t *settings);
const spi_settings_t *spi_get_settings(void);

// Hz of the prescaler, and the fastest one that is not above the frequency (the
// slowest one if there is none)
float spi_get_frequency(uint8_t prescaler);
uint8_t spi_find_prescaler(float frequency);

// size bytes out and in
bb3_scpi_error_t spi_transfer(const uint8_t *tx, uint8_t *rx, uint16_t size);

////////////////////////////////////////////////////////////////////////////////
// I2C

// 400 kHz (fast) or 100 kHz
void i2c_set_fast(bool fast);
bool i2c_is_fast(void);

// address: 7 bits. BB3_SCPI_ERROR_HARDWARE_MISSING if no device answers,
// BB3_SCPI_ERROR_SETTINGS_CONFLICT for the addresses of the module itself.
bb3_scpi_error_t i2c_transfer(int32_t address, const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size);

// The addresses that answer, without the ones of the module. Returns their
// number.
#define I2C_MIN_ADDRESS 0x08
#define I2C_MAX_ADDRESS 0x77
uint8_t i2c_scan(uint8_t addresses[I2C_MAX_ADDRESS - I2C_MIN_ADDRESS + 1]);

#endif // SERIAL_H
