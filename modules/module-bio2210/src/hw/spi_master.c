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

#include "board.h"

// SPI3. The chip select is a digital output, serial.c writes it.

// Bytes on the way, no more than the FIFO holds (16): none is lost if an interrupt
// comes between them
#define MAX_BYTES_ON_THE_WAY 8

// more than half of a period of the lowest clock (1.02 us)
#define LAST_PULSE_US 2

bool hw_spi_start(uint8_t prescaler, uint8_t mode) {
    hspi3.Init.BaudRatePrescaler = (uint32_t)prescaler << SPI_CFG1_MBR_Pos;
    hspi3.Init.CLKPolarity = mode & 2 ? SPI_POLARITY_HIGH : SPI_POLARITY_LOW;
    hspi3.Init.CLKPhase = mode & 1 ? SPI_PHASE_2EDGE : SPI_PHASE_1EDGE;
    // SCK and MOSI keep their levels between the transfers, the inputs of the
    // output buffers would float
    hspi3.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_ENABLE;
    return HAL_SPI_Init(&hspi3) == HAL_OK;
}

void hw_spi_stop(void) {
    __HAL_SPI_DISABLE(&hspi3);
}

// By the registers: HAL disables the SPI as soon as the last bit is sampled, which
// cuts the last clock pulse in the modes 0 and 2 (errata ES0621, 2.17.2).
bool hw_spi_transfer(const uint8_t *tx, uint8_t *rx, uint16_t size) {
    // at the lowest clock a byte takes 17 us
    uint32_t timeout_ms = size / 50U + 10U;
    uint32_t start = HAL_GetTick();
    uint16_t sent = 0;
    uint16_t received = 0;

    SPI3->IFCR = SPI_IFCR_EOTC | SPI_IFCR_TXTFC | SPI_IFCR_UDRC | SPI_IFCR_OVRC | SPI_IFCR_MODFC | SPI_IFCR_SUSPC;
    SPI3->CR2 = size;
    SPI3->CR1 |= SPI_CR1_SPE;
    SPI3->CR1 |= SPI_CR1_CSTART;

    bool ok = true;
    while (ok && (received < size || !(SPI3->SR & SPI_SR_EOT))) {
        if (sent < size && sent - received < MAX_BYTES_ON_THE_WAY && SPI3->SR & SPI_SR_TXP) {
            *(volatile uint8_t *)&SPI3->TXDR = tx[sent++];
        }
        if (received < size && SPI3->SR & SPI_SR_RXP) {
            rx[received++] = *(volatile uint8_t *)&SPI3->RXDR;
        }
        ok = HAL_GetTick() - start < timeout_ms;
    }

    hw_delay_us(LAST_PULSE_US);
    __HAL_SPI_DISABLE(&hspi3);
    return ok;
}
