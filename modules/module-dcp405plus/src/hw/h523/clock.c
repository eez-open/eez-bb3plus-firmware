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
// The clock of the MCU. BB3+ gives 10 MHz to all the modules, SystemClock_Config
// (CubeMX) makes 250 MHz of it. Without this clock (the mainboard has none, or slot 4
// is the source of it) the module runs from the internal oscillator (HSI, 1 %), at the
// same frequencies.
//
// The clock comes from a 3.3 V buffer: RCC_HSE_BYPASS_DIGITAL, the other bypass is
// for a small analog signal (2.2 V peak to peak at most).
//
// If the clock stops later, the clock security system of the MCU calls
// HAL_RCC_CSSCallback and the MCU is reset.

// HSE_STARTUP_TIMEOUT (100 ms) each
#define NUM_TRIES 3

// The clock that stopped this many times is not used any more, so that the module
// is not reset again and again.
#define MAX_CLOCK_LOSSES 3

static bool is_external;

static bool start_external(void) {
    if (fault_get_num_clock_losses() >= MAX_CLOCK_LOSSES) {
        return false;
    }
    RCC_OscInitTypeDef osc = {
        .OscillatorType = RCC_OSCILLATORTYPE_HSE,
        .HSEState = RCC_HSE_BYPASS_DIGITAL,
        .PLL.PLLState = RCC_PLL_NONE,
    };
    for (int i = 0; i < NUM_TRIES; i++) {
        if (HAL_RCC_OscConfig(&osc) == HAL_OK) {
            return true;
        }
    }
    osc.HSEState = RCC_HSE_OFF;
    HAL_RCC_OscConfig(&osc);
    return false;
}

// As SystemClock_Config, with HSI / 2 = 32 MHz as the source of the PLL and without
// the clock security system.
static void configure_internal(void) {
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {
    }

    RCC_OscInitTypeDef osc = {
        .OscillatorType = RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_HSI48,
        .HSIState = RCC_HSI_ON,
        .HSIDiv = RCC_HSI_DIV2,
        .HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT,
        .HSI48State = RCC_HSI48_ON,
        .PLL = {
            .PLLState = RCC_PLL_ON,
            .PLLSource = RCC_PLL1_SOURCE_HSI,
            .PLLM = 8,
            .PLLN = 125,
            .PLLP = 2,
            .PLLQ = 5,
            .PLLR = 2,
            .PLLRGE = RCC_PLL1_VCIRANGE_2,
            .PLLVCOSEL = RCC_PLL1_VCORANGE_WIDE,
        },
    };
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    RCC_ClkInitTypeDef clk = {
        .ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_PCLK3,
        .SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK,
        .AHBCLKDivider = RCC_SYSCLK_DIV1,
        .APB1CLKDivider = RCC_HCLK_DIV1,
        .APB2CLKDivider = RCC_HCLK_DIV1,
        .APB3CLKDivider = RCC_HCLK_DIV1,
    };
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5) != HAL_OK) {
        Error_Handler();
    }
    __HAL_FLASH_SET_PROGRAM_DELAY(FLASH_PROGRAMMING_DELAY_2);
}

void clock_init(void) {
    is_external = start_external();
    if (is_external) {
        SystemClock_Config();
    } else {
        configure_internal();
    }
}

hw_clock_t clock_get_source(void) {
    return is_external ? HW_CLOCK_BB3 : HW_CLOCK_INTERNAL;
}

// PLL1Q / 8, as MX_SPI3_Init sets it up.
void adc_spi_clock_init(void) {
}

// From HAL_RCC_NMI_IRQHandler: the MCU runs from HSI since the clock stopped, the PLL
// doesn't run.
void HAL_RCC_CSSCallback(void) {
    fault_restart_on_clock_lost();
}
