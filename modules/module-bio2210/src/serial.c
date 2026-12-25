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

#include "serial.h"
#include "eeprom.h"
#include "funcgen.h"
#include "ioexp.h"
#include "pins.h"

static bool is_free(uint8_t pin) {
    return pins_get_user(pin) == PIN_USER_DOUT;
}

////////////////////////////////////////////////////////////////////////////////
// UART

#define UART_TX_PIN 0

static bool uart_enabled;
static uart_settings_t uart;

static bool start_uart(void) {
    return hw_uart_start((uint32_t)uart.baud, uart.parity, uart.stop_bits);
}

bb3_scpi_error_t uart_set_state(bool enabled) {
    if (enabled == uart_enabled) {
        return 0;
    }
    if (enabled) {
        if (!is_free(UART_TX_PIN)) {
            return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
        }
        if (!start_uart()) {
            return BB3_SCPI_ERROR_HARDWARE_ERROR;
        }
        pins_take(UART_TX_PIN, PIN_USER_UART);
    } else {
        pins_release(UART_TX_PIN, PIN_USER_UART);
        hw_uart_stop();
    }
    uart_enabled = enabled;
    return 0;
}

bool uart_get_state(void) {
    return uart_enabled;
}

bb3_scpi_error_t uart_set_settings(const uart_settings_t *settings) {
    if (settings->baud < UART_MIN_BAUD || settings->baud > UART_MAX_BAUD) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    uart = *settings;
    if (uart_enabled && !start_uart()) {
        return BB3_SCPI_ERROR_HARDWARE_ERROR;
    }
    return 0;
}

const uart_settings_t *uart_get_settings(void) {
    return &uart;
}

// the pins are off while BB3+ inhibits the outputs
static bb3_scpi_error_t check_enabled(bool enabled) {
    return enabled && !pins_is_inhibited() ? 0 : BB3_SCPI_ERROR_SETTINGS_CONFLICT;
}

bb3_scpi_error_t uart_transmit(const uint8_t *data, uint16_t size) {
    bb3_scpi_error_t error = check_enabled(uart_enabled);
    if (error) {
        return error;
    }
    return hw_uart_write(data, size) ? 0 : BB3_SCPI_ERROR_TOO_MUCH_DATA;
}

////////////////////////////////////////////////////////////////////////////////
// SPI

#define SPI_SCK_PIN 1
#define SPI_MOSI_PIN 2

static bool spi_enabled;
static spi_settings_t spi;

// the chip select high (not selected) or low
static void write_chip_select(bool high) {
    uint8_t pin = spi.chip_select ? 1 << (spi.chip_select - 1) : 0;
    dout_set_driven_pins(pin, high ? pin : 0);
}

static void release_spi_pins(void) {
    dout_set_driven_pins(0, 0);
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        pins_release(pin, PIN_USER_SPI);
    }
}

static bb3_scpi_error_t start_spi(void) {
    if (!is_free(SPI_SCK_PIN) || !is_free(SPI_MOSI_PIN) || (spi.chip_select && !is_free(spi.chip_select - 1))) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }
    if (!hw_spi_start(spi.prescaler, spi.mode)) {
        return BB3_SCPI_ERROR_HARDWARE_ERROR;
    }
    write_chip_select(true);
    pins_take(SPI_SCK_PIN, PIN_USER_SPI);
    pins_take(SPI_MOSI_PIN, PIN_USER_SPI);
    if (spi.chip_select) {
        pins_take(spi.chip_select - 1, PIN_USER_SPI);
    }
    return 0;
}

bb3_scpi_error_t spi_set_state(bool enabled) {
    if (enabled == spi_enabled) {
        return 0;
    }
    if (enabled) {
        bb3_scpi_error_t error = start_spi();
        if (error) {
            return error;
        }
    } else {
        release_spi_pins();
        hw_spi_stop();
    }
    spi_enabled = enabled;
    return 0;
}

bool spi_get_state(void) {
    return spi_enabled;
}

bb3_scpi_error_t spi_set_settings(const spi_settings_t *settings) {
    uint8_t cs = settings->chip_select;
    if (settings->mode > 3 || cs > NUM_DOUT || cs == SPI_SCK_PIN + 1 || cs == SPI_MOSI_PIN + 1) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    if (!spi_enabled) {
        spi = *settings;
        return 0;
    }

    if (cs && cs != spi.chip_select && !is_free(cs - 1)) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }
    spi_set_state(false);
    spi = *settings;
    return spi_set_state(true);
}

const spi_settings_t *spi_get_settings(void) {
    return &spi;
}

float spi_get_frequency(uint8_t prescaler) {
    return (float)HW_SPI_CLOCK / (2 << prescaler);
}

uint8_t spi_find_prescaler(float frequency) {
    uint8_t prescaler = HW_SPI_MIN_PRESCALER;
    while (prescaler < HW_SPI_MAX_PRESCALER && spi_get_frequency(prescaler) > frequency) {
        prescaler++;
    }
    return prescaler;
}

bb3_scpi_error_t spi_transfer(const uint8_t *tx, uint8_t *rx, uint16_t size) {
    bb3_scpi_error_t error = check_enabled(spi_enabled);
    if (error) {
        return error;
    }
    write_chip_select(false);
    bool ok = hw_spi_transfer(tx, rx, size);
    write_chip_select(true);
    return ok ? 0 : BB3_SCPI_ERROR_HARDWARE_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// I2C

static bool i2c_fast;

void i2c_set_fast(bool fast) {
    i2c_fast = fast;
    hw_i2c_set_fast(fast);
}

bool i2c_is_fast(void) {
    return i2c_fast;
}

static bool is_module_address(int32_t address) {
    return address == IOEXP_ADDRESS || address == EEPROM_ADDRESS || address == EEPROM_ID_PAGE_ADDRESS;
}

bb3_scpi_error_t i2c_transfer(int32_t address, const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    if (address < I2C_MIN_ADDRESS || address > I2C_MAX_ADDRESS) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    if (is_module_address(address)) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }
    switch (hw_i2c_transfer((uint8_t)address, tx, tx_size, rx, rx_size)) {
    case HW_I2C_OK: return 0;
    case HW_I2C_NO_ANSWER: return BB3_SCPI_ERROR_HARDWARE_MISSING;
    default: return BB3_SCPI_ERROR_HARDWARE_ERROR;
    }
}

uint8_t i2c_scan(uint8_t addresses[I2C_MAX_ADDRESS - I2C_MIN_ADDRESS + 1]) {
    uint8_t count = 0;
    for (int32_t address = I2C_MIN_ADDRESS; address <= I2C_MAX_ADDRESS; address++) {
        if (i2c_transfer(address, NULL, 0, NULL, 0) == 0) {
            addresses[count++] = (uint8_t)address;
        }
    }
    return count;
}

////////////////////////////////////////////////////////////////////////////////

static void set_defaults(void) {
    uart.baud = UART_DEFAULT_BAUD;
    uart.parity = HW_UART_PARITY_NONE;
    uart.stop_bits = 1;

    spi.prescaler = HW_SPI_MAX_PRESCALER;
    spi.mode = 0;
    spi.chip_select = 0;

    i2c_set_fast(false);
}

void serial_init(void) {
    uart_enabled = false;
    spi_enabled = false;
    set_defaults();
}

void serial_reset(void) {
    uart_set_state(false);
    spi_set_state(false);
    set_defaults();
}
