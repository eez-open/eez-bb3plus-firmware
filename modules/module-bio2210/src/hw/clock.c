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

////////////////////////////////////////////////////////////////////////////////
// The clock of the MCU. BB3+ gives 10 MHz to all the modules, so that their
// sampling and waveforms don't drift apart: SystemClock_Config (CubeMX) makes
// 250 MHz of it. Without this clock the module runs from the internal oscillator
// (HSI, 1 %), at the same frequencies, so BB3+ can still show what is wrong.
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

// As SystemClock_Config and PeriphCommonClock_Config, with HSI / 2 = 32 MHz as the
// source of the PLLs and without the clock security system.
static void configure_internal(void) {
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {
    }

    RCC_OscInitTypeDef osc = {
        .OscillatorType = RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_HSI48 | RCC_OSCILLATORTYPE_LSI,
        .HSIState = RCC_HSI_ON,
        .HSIDiv = RCC_HSI_DIV2,
        .HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT,
        .HSI48State = RCC_HSI48_ON,
        .LSIState = RCC_LSI_ON,
        .PLL = {
            .PLLState = RCC_PLL_ON,
            .PLLSource = RCC_PLL1_SOURCE_HSI,
            .PLLM = 8,
            .PLLN = 125,
            .PLLP = 2,
            .PLLQ = 2,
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

    RCC_PeriphCLKInitTypeDef periph = {
        .PeriphClockSelection = RCC_PERIPHCLK_SPI1 | RCC_PERIPHCLK_SPI3,
        .PLL2 = {
            .PLL2Source = RCC_PLL2_SOURCE_HSI,
            .PLL2M = 8,
            .PLL2N = 125,
            .PLL2P = 4,
            .PLL2Q = 2,
            .PLL2R = 4,
            .PLL2RGE = RCC_PLL2_VCIRANGE_2,
            .PLL2VCOSEL = RCC_PLL2_VCORANGE_WIDE,
            .PLL2ClockOut = RCC_PLL2_DIVP,
        },
        .Spi1ClockSelection = RCC_SPI1CLKSOURCE_PLL2P,
        .Spi3ClockSelection = RCC_SPI3CLKSOURCE_PLL2P,
    };
    if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK) {
        Error_Handler();
    }
}

void clock_init(void) {
    is_external = start_external();
    if (is_external) {
        SystemClock_Config();
        PeriphCommonClock_Config();
    } else {
        configure_internal();
    }
}

bool clock_is_external(void) {
    return is_external;
}

// NMI: the MCU runs from HSI since the clock stopped, the PLLs don't run
void HAL_RCC_CSSCallback(void) {
    fault_on_clock_lost();
}
