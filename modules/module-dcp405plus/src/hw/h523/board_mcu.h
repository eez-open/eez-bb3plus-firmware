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

// What is different on the board r4B5 with the STM32H523, see h503/ for the boards
// before it. The pins and their interrupts are in main.h (CubeMX).

// the ADC (adc.c)
#define ADC_SPI SPI3
#define ADC_SPI_HANDLE hspi3
#define ADC_SPI_IRQn SPI3_IRQn

// the IOEXP, the temperature sensor and the DAC (io_spi.c), of 100 MHz (PLL1Q):
// 3.1 MHz (the IOEXP takes up to 5 MHz) and 12.5 MHz
#define IO_SPI_HANDLE hspi2
#define IO_SPI_FORCE_RESET __HAL_RCC_SPI2_FORCE_RESET
#define IO_SPI_RELEASE_RESET __HAL_RCC_SPI2_RELEASE_RESET
#define IO_SPI_PRESCALER_IOEXP SPI_BAUDRATEPRESCALER_32
#define IO_SPI_PRESCALER_DAC SPI_BAUDRATEPRESCALER_8

// main.c
void SystemClock_Config(void);

// 250 MHz from the 10 MHz clock of BB3+, or from the internal oscillator if there is
// no such clock.
void clock_init(void);

#endif // BOARD_MCU_H
