/*
 * EEZ DIB DCP405+ firmware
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

#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// The SPI (IO_SPI_HANDLE of board_mcu.h) is shared by the IOEXP (ioexp.c), the
// temperature sensor (hw.c) and the DAC (dac.c). The DAC needs a different clock
// phase and speed than the other two. The SPI is initialized again when the other
// setup is used next (changing only the clock phase didn't work reliably).

typedef enum {
    IO_SPI_FOR_IOEXP, // as its MX_SPIx_Init sets it up
    IO_SPI_FOR_DAC
} io_spi_device_t;

static io_spi_device_t io_spi_device = IO_SPI_FOR_IOEXP;

static void io_spi_init(uint32_t clock_phase, uint32_t baud_rate_prescaler) {
    HAL_SPI_DeInit(&IO_SPI_HANDLE);
    IO_SPI_HANDLE.Init.CLKPhase = clock_phase;
    IO_SPI_HANDLE.Init.BaudRatePrescaler = baud_rate_prescaler;
    if (HAL_SPI_Init(&IO_SPI_HANDLE) != HAL_OK) {
        Error_Handler();
    }
}

void io_spi_select_ioexp(void) {
    if (io_spi_device != IO_SPI_FOR_IOEXP) {
        io_spi_init(SPI_PHASE_1EDGE, IO_SPI_PRESCALER_IOEXP);
        io_spi_device = IO_SPI_FOR_IOEXP;
    }
}

// the TMP126 takes the setup of the IOEXP: mode 0, at most 10 MHz
void io_spi_select_temp_sensor(void) {
    io_spi_select_ioexp();
}

void io_spi_select_dac(void) {
    if (io_spi_device != IO_SPI_FOR_DAC) {
        io_spi_init(SPI_PHASE_2EDGE, IO_SPI_PRESCALER_DAC);
        io_spi_device = IO_SPI_FOR_DAC;
    }
}
