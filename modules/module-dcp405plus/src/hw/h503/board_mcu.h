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

#ifndef BOARD_MCU_H
#define BOARD_MCU_H

// What is different on the boards with the STM32H503, before r4B5, see h523/ for the
// other ones. The pins and their interrupts are in main.h (CubeMX).

// the ADC (adc.c)
#define ADC_SPI SPI2
#define ADC_SPI_HANDLE hspi2
#define ADC_SPI_IRQn SPI2_IRQn

// the IOEXP, the temperature sensor and the DAC (io_spi.c), of 71.9 MHz (PLL2P):
// 4.5 MHz and 18 MHz
#define IO_SPI_HANDLE hspi3
#define IO_SPI_FORCE_RESET __HAL_RCC_SPI3_FORCE_RESET
#define IO_SPI_RELEASE_RESET __HAL_RCC_SPI3_RELEASE_RESET
#define IO_SPI_PRESCALER_IOEXP SPI_BAUDRATEPRESCALER_16
#define IO_SPI_PRESCALER_DAC SPI_BAUDRATEPRESCALER_4

#endif // BOARD_MCU_H
