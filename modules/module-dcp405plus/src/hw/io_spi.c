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
//
// The DAC tick (TIM6) uses it in an interrupt, so it must never wait for the SPI without
// a limit: that would stop the whole module, also the link with BB3+. After a transfer
// that didn't end io_spi_restart resets the SPI, the next io_spi_select_... sets it up.

typedef enum {
    IO_SPI_FOR_IOEXP, // as its MX_SPIx_Init sets it up
    IO_SPI_FOR_DAC,
    IO_SPI_NOT_READY  // after io_spi_restart
} io_spi_device_t;

// io_spi_write: a write of the DAC takes 2 us, the ADC interrupts can come in between
#define WRITE_TIMEOUT_US 50

#define ALL_FLAGS (SPI_IFCR_EOTC | SPI_IFCR_TXTFC | SPI_IFCR_UDRC | SPI_IFCR_OVRC | \
    SPI_IFCR_CRCEC | SPI_IFCR_TIFREC | SPI_IFCR_MODFC | SPI_IFCR_SUSPC)

static io_spi_device_t io_spi_device = IO_SPI_FOR_IOEXP;

static volatile uint32_t num_failures;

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

void io_spi_restart(void) {
    num_failures++;
    IO_SPI_FORCE_RESET();
    IO_SPI_RELEASE_RESET();
    io_spi_device = IO_SPI_NOT_READY;
}

uint32_t io_spi_get_num_failures(void) {
    return num_failures;
}

// At register level: the time limit of the HAL functions is in ms.
bool io_spi_write(const uint8_t *data, uint32_t size) {
    SPI_TypeDef *spi = IO_SPI_HANDLE.Instance;

    SPI_2LINES_TX(&IO_SPI_HANDLE);
    spi->IFCR = ALL_FLAGS;
    spi->CR2 = size; // TSIZE
    spi->CR1 |= SPI_CR1_SPE;
    // all the bytes fit in the FIFO
    for (uint32_t i = 0; i < size; i++) {
        *(__IO uint8_t *)&spi->TXDR = data[i];
    }
    spi->CR1 |= SPI_CR1_CSTART;

    uint32_t start = DWT->CYCCNT;
    uint32_t timeout = WRITE_TIMEOUT_US * (SystemCoreClock / 1000000U);
    while (!(spi->SR & SPI_SR_EOT)) {
        if (DWT->CYCCNT - start > timeout) {
            io_spi_restart();
            return false;
        }
    }

    spi->IFCR = ALL_FLAGS;
    spi->CR1 &= ~SPI_CR1_SPE;
    return true;
}
