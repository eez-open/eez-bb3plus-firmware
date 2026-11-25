/*
 * EEZ DIB MIO168+ firmware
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
// SPI4 bus, the devices are selected through the chip select decoder (cs.c):
// the IO expanders PCAL9714 (DIN IOEXP, AFE3 IOEXP, SPI mode 0) and the
// switches TLE7500x (DOUT, AFE3 relay driver, SPI mode 1) at 2.8 MHz, the
// DACs (DAC7760 mode 0, DAC7563 mode 1) at 11.25 MHz (spi4_transfer_ex).

extern SPI_HandleTypeDef hspi4;

#define SPI_TIMEOUT 10

// 90 MHz (APB2) / 32 = 2.8 MHz, the IO expanders and the switches are up to
// 5 MHz
#define SPI4_BAUDRATE_PRESCALER SPI_BAUDRATEPRESCALER_32

static bool spi4_configured;
static uint32_t spi4_clk_phase;
static uint32_t spi4_prescaler;

static void spi4_configure(uint32_t clk_phase, uint32_t prescaler) {
    if (spi4_configured && spi4_clk_phase == clk_phase && spi4_prescaler == prescaler) {
        return;
    }

    if (!spi4_configured) {
        // HAL_SPI_Init only rewrites the configuration registers (with SPI
        // disabled) when the handle is already initialized, MSP (pins) is
        // not touched. Chip select is decoded from CS_A2..A0, so NSS is not
        // used.
        hspi4.Init.CLKPhase = clk_phase;
        hspi4.Init.NSS = SPI_NSS_SOFT;
        hspi4.Init.BaudRatePrescaler = prescaler;
        if (HAL_SPI_Init(&hspi4) != HAL_OK) {
            Error_Handler();
        }
    } else {
        // faster than HAL_SPI_Init, the function generator interrupt
        // switches between the devices; SPI is enabled again by the HAL
        // transfer functions
        __HAL_SPI_DISABLE(&hspi4);
        MODIFY_REG(hspi4.Instance->CR1, SPI_CR1_CPHA | SPI_CR1_BR, clk_phase | prescaler);
        hspi4.Init.CLKPhase = clk_phase;
        hspi4.Init.BaudRatePrescaler = prescaler;
    }

    spi4_configured = true;
    spi4_clk_phase = clk_phase;
    spi4_prescaler = prescaler;
}

HAL_StatusTypeDef spi4_transfer(uint8_t cs_code, uint32_t clk_phase, const uint8_t *tx, uint8_t *rx, uint16_t size) {
    return spi4_transfer_ex(cs_code, clk_phase, SPI4_BAUDRATE_PRESCALER, tx, rx, size);
}

static HAL_StatusTypeDef transfer(uint8_t cs_code, uint32_t clk_phase, uint32_t prescaler, const uint8_t *tx, uint8_t *rx, uint16_t size);

HAL_StatusTypeDef spi4_transfer_ex(uint8_t cs_code, uint32_t clk_phase, uint32_t prescaler, const uint8_t *tx, uint8_t *rx, uint16_t size) {
    hw_io_lock();
    HAL_StatusTypeDef status = transfer(cs_code, clk_phase, prescaler, tx, rx, size);
    hw_io_unlock();
    return status;
}

HAL_StatusTypeDef spi4_transfer_unlocked(uint8_t cs_code, uint32_t clk_phase, const uint8_t *tx, uint8_t *rx, uint16_t size) {
    return transfer(cs_code, clk_phase, SPI4_BAUDRATE_PRESCALER, tx, rx, size);
}

static HAL_StatusTypeDef transfer(uint8_t cs_code, uint32_t clk_phase, uint32_t prescaler, const uint8_t *tx, uint8_t *rx, uint16_t size) {
    spi4_configure(clk_phase, prescaler);

    cs_set_code(cs_code);
    delay_us(1);

    HAL_StatusTypeDef status;
    if (rx) {
        status = HAL_SPI_TransmitReceive(&hspi4, (uint8_t *)tx, rx, size, SPI_TIMEOUT);
    } else {
        status = HAL_SPI_Transmit(&hspi4, (uint8_t *)tx, size, SPI_TIMEOUT);
    }

    delay_us(1);
    cs_set_code(CS_CODE_NONE);
    delay_us(1);

    return status;
}
