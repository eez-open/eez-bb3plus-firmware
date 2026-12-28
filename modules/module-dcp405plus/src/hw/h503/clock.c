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

#include "../board.h"

////////////////////////////////////////////////////////////////////////////////
// The clock of the MCU: 250 MHz from the 25 MHz crystal (SystemClock_Config, CubeMX).

hw_clock_t clock_get_source(void) {
    return HW_CLOCK_CRYSTAL;
}

// 25 MHz HSE (PER_CK) / 2, set here (not in CubeMX, where SPI2 is PLL2P / 4 =
// 18 MHz).
void adc_spi_clock_init(void) {
    RCC_PeriphCLKInitTypeDef clk = { 0 };
    clk.PeriphClockSelection = RCC_PERIPHCLK_CKPER | RCC_PERIPHCLK_SPI2;
    clk.CkperClockSelection = RCC_CLKPSOURCE_HSE;
    clk.Spi2ClockSelection = RCC_SPI2CLKSOURCE_CLKP;
    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK) {
        Error_Handler();
    }

    // the handle is initialized: only the configuration registers are
    // written (SPI2 disabled)
    hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
    if (HAL_SPI_Init(&hspi2) != HAL_OK) {
        Error_Handler();
    }
}

// From HAL_RCC_NMI_IRQHandler: the crystal stopped, the MCU runs from its internal
// oscillator now.
void HAL_RCC_CSSCallback(void) {
    fault_stop_on_clock_lost();
}
