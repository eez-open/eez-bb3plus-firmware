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

#include <math.h>

////////////////////////////////////////////////////////////////////////////////
// The supply of the MCU (the 3.3 V of BB3+), which is also the reference of its ADC,
// from the internal reference (VREFINT), and its temperature. Only ADC1 is used, at
// register level: the HAL driver of the ADC is not in the project.

// Raw values measured in the factory with the reference of FACTORY_VDDA (the datasheet
// of STM32F446, "Temperature sensor calibration values" and "Internal reference voltage
// calibration values")
#define FACTORY_VREFINT ((const uint16_t *)0x1FFF7A2AUL)
#define FACTORY_TEMPERATURE_1 ((const uint16_t *)0x1FFF7A2CUL)
#define FACTORY_TEMPERATURE_2 ((const uint16_t *)0x1FFF7A2EUL)
#define FACTORY_VDDA 3.3f
#define TEMPERATURE_1 30.0f
#define TEMPERATURE_2 110.0f

#define CHANNEL_VREFINT 17U
#define CHANNEL_TEMPERATURE 18U

void mcu_init(void) {
    __HAL_RCC_ADC1_CLK_ENABLE();

    // PCLK2 / 4 = 22.5 MHz, and the longest sampling, 480 cycles: the temperature
    // sensor needs 10 us
    ADC123_COMMON->CCR = ADC_CCR_ADCPRE_0 | ADC_CCR_TSVREFE;
    ADC1->SMPR1 = ADC_SMPR1_SMP17 | ADC_SMPR1_SMP18;
    // the ADC, the sensor and the reference have settled until the first conversion, a
    // second later (diag.c)
    ADC1->CR2 = ADC_CR2_ADON;
}

// 22 us, 0 if it failed
static uint32_t convert(uint32_t channel) {
    ADC1->SQR3 = channel;
    ADC1->SR = 0;
    ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_SWSTART;
    uint32_t start = DWT->CYCCNT;
    while (!(ADC1->SR & ADC_SR_EOC)) {
        if (DWT->CYCCNT - start > SystemCoreClock / 1000U) {
            return 0;
        }
    }
    return ADC1->DR;
}

void mcu_get_diag(hw_diag_t *diag) {
    diag->vdda = NAN;
    diag->temperature = NAN;

    uint32_t vrefint = convert(CHANNEL_VREFINT);
    uint32_t temperature = convert(CHANNEL_TEMPERATURE);
    if (vrefint == 0 || temperature == 0) {
        return;
    }
    diag->vdda = FACTORY_VDDA * *FACTORY_VREFINT / vrefint;
    float raw = temperature * diag->vdda / FACTORY_VDDA;
    diag->temperature = TEMPERATURE_1 + (raw - *FACTORY_TEMPERATURE_1) * (TEMPERATURE_2 - TEMPERATURE_1) / (*FACTORY_TEMPERATURE_2 - *FACTORY_TEMPERATURE_1);
}
