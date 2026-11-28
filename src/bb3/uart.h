/*
 * EEZ BB3+ Application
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

#pragma once

#include <stdint.h>
#include <stdlib.h>

namespace eez {
namespace uart {

void init();
void tick();

// executes the received SCPI input, called from the SCPI thread
void onScpiInputAvailable();

// Opens or closes the UART (platform::uartOpen) by the function of DIN1
// (io_pins::FUNCTION_UART).
void refresh();
// Reopens the UART with the format of io_pins (g_uartBaudRate, ...) and
// clears the receive buffer.
void reinit();
void disable();

// The bytes received by the UART, from the thread of the platform (CM5) or
// SIMUlator:UART.
void onReceived(const uint8_t *data, size_t size);

// called from SCPI
bool transmit(const uint8_t *data, size_t size, int *err);
bool receive(uint8_t *data, uint16_t size, uint16_t &n, int *err);

enum UartMode {
	UART_MODE_BUFFER,
	UART_MODE_SCPI,
	UART_MODE_BOOKMARK,
};

/// The baud rates of the UART (SYSTem:COMMunicate:UART:BAUD, the IO pins
/// page, whose baud rate dropdown has them as the options UART_BAUD_RATES of
/// the project). The UART is bit-banged on the CM5 GPIOs, above 38400 baud it
/// loses bytes.
static const uint32_t BAUD_RATES[] = { 9600, 14400, 19200, 38400 };
static const uint32_t DEFAULT_BAUD_RATE = 9600;
static const int NUM_BAUD_RATES = (int)(sizeof(BAUD_RATES) / sizeof(BAUD_RATES[0]));

/// The index of the baud rate in BAUD_RATES, -1 if it is not one of them.
inline int getBaudRateIndex(uint32_t baudRate) {
    for (int i = 0; i < NUM_BAUD_RATES; i++) {
        if (BAUD_RATES[i] == baudRate) {
            return i;
        }
    }
    return -1;
}

} // uart
} // eez
