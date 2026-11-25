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
// SPI3 is shared by the IOEXP (ioexp.c), the temperature sensor (hw.c) and
// the DAC (dac.c). The DAC needs a different clock phase and speed than the
// other two. SPI3 is initialized again when the other setup is used next
// (changing only the clock phase didn't work reliably).

typedef enum {
    SPI3_FOR_IOEXP, // as MX_SPI3_Init sets it up
    SPI3_FOR_DAC
} spi3_device_t;

static spi3_device_t spi3_device = SPI3_FOR_IOEXP;

static void spi3_init(uint32_t clock_phase, uint32_t baud_rate_prescaler) {
    HAL_SPI_DeInit(&hspi3);
    hspi3.Init.CLKPhase = clock_phase;
    hspi3.Init.BaudRatePrescaler = baud_rate_prescaler;
    if (HAL_SPI_Init(&hspi3) != HAL_OK) {
        Error_Handler();
    }
}

void spi3_select_ioexp(void) {
    if (spi3_device != SPI3_FOR_IOEXP) {
        spi3_init(SPI_PHASE_1EDGE, SPI_BAUDRATEPRESCALER_16);
        spi3_device = SPI3_FOR_IOEXP;
    }
}

// the TMP126 takes the setup of the IOEXP: mode 0, 4.5 MHz (max. 10 MHz)
void spi3_select_temp_sensor(void) {
    spi3_select_ioexp();
}

void spi3_select_dac(void) {
    if (spi3_device != SPI3_FOR_DAC) {
        spi3_init(SPI_PHASE_2EDGE, SPI_BAUDRATEPRESCALER_4);
        spi3_device = SPI3_FOR_DAC;
    }
}
