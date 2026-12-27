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

#include <math.h>

////////////////////////////////////////////////////////////////////////////////
// The supply of the MCU (the 3.3 V of BB3+), which is also the reference of its ADC,
// from the internal reference (VREFINT), and its temperature. Only ADC1 is used, at
// register level: the HAL driver of the ADC is not in the project, the flash is small.

// Raw values measured in the factory with the reference of FACTORY_VDDA, in the
// read-only area of the flash (RM0492, "Temperature sensor" and "Internal voltage
// reference")
#define FACTORY_VREFINT ((const uint16_t *)0x08FFF810UL)
#define FACTORY_TEMPERATURE_1 ((const uint16_t *)0x08FFF814UL)
#define FACTORY_TEMPERATURE_2 ((const uint16_t *)0x08FFF818UL)
#define FACTORY_VDDA 3.3f
#define TEMPERATURE_1 30.0f
#define TEMPERATURE_2 130.0f

#define CHANNEL_TEMPERATURE 16U
#define CHANNEL_VREFINT 17U

static struct {
    uint16_t vrefint;
    uint16_t temperature_1;
    uint16_t temperature_2;
    bool is_started;
} mcu;

static void delay_us(uint32_t us) {
    uint32_t start = DWT->CYCCNT;
    while (DWT->CYCCNT - start < us * (SystemCoreClock / 1000000U)) {
    }
}

// false if the bits don't get the value in 1 ms
static bool wait_bits(const volatile uint32_t *reg, uint32_t bits, uint32_t value) {
    uint32_t start = DWT->CYCCNT;
    while ((*reg & bits) != value) {
        if (DWT->CYCCNT - start > SystemCoreClock / 1000U) {
            return false;
        }
    }
    return true;
}

// The DWT cycle counter runs already (board_init).
void mcu_init(void) {
    // not cacheable, as the UID (hw_get_unique_id)
    HAL_ICACHE_Disable();
    mcu.vrefint = *FACTORY_VREFINT;
    mcu.temperature_1 = *FACTORY_TEMPERATURE_1;
    mcu.temperature_2 = *FACTORY_TEMPERATURE_2;
    HAL_ICACHE_Enable();

    __HAL_RCC_ADC_CLK_ENABLE();

    ADC1->CR = 0; // out of the deep power-down
    ADC1->CR = ADC_CR_ADVREGEN;
    delay_us(20);

    // HCLK / 8 = 31.25 MHz, and the longest sampling, 640.5 cycles: the temperature
    // sensor needs 5 us
    ADC12_COMMON->CCR = ADC_CCR_PRESC_2 | ADC_CCR_VREFEN | ADC_CCR_TSEN;
    ADC1->SMPR2 = ADC_SMPR2_SMP16 | ADC_SMPR2_SMP17;

    ADC1->CR = ADC_CR_ADVREGEN | ADC_CR_ADCAL;
    if (!wait_bits(&ADC1->CR, ADC_CR_ADCAL, 0)) {
        return;
    }
    delay_us(1);

    ADC1->ISR = ADC_ISR_ADRDY;
    ADC1->CR = ADC_CR_ADVREGEN | ADC_CR_ADEN;
    if (!wait_bits(&ADC1->ISR, ADC_ISR_ADRDY, ADC_ISR_ADRDY)) {
        return;
    }
    // the sensor and the reference have settled until the first conversion, a second
    // later (diag.c)
    mcu.is_started = true;
}

// 21 us, 0 if it failed
static uint32_t convert(uint32_t channel) {
    ADC1->SQR1 = channel << ADC_SQR1_SQ1_Pos;
    ADC1->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
    ADC1->CR = ADC_CR_ADVREGEN | ADC_CR_ADSTART;
    if (!wait_bits(&ADC1->CR, ADC_CR_ADSTART, 0) || !(ADC1->ISR & ADC_ISR_EOC)) {
        return 0;
    }
    return ADC1->DR;
}

void mcu_get_diag(hw_diag_t *diag) {
    diag->vdda = NAN;
    diag->temperature = NAN;
    if (!mcu.is_started) {
        return;
    }

    uint32_t vrefint = convert(CHANNEL_VREFINT);
    uint32_t temperature = convert(CHANNEL_TEMPERATURE);
    if (vrefint == 0 || temperature == 0) {
        return;
    }
    diag->vdda = FACTORY_VDDA * mcu.vrefint / vrefint;
    if (mcu.temperature_2 != mcu.temperature_1) {
        float raw = temperature * diag->vdda / FACTORY_VDDA;
        diag->temperature = TEMPERATURE_1 + (raw - mcu.temperature_1) * (TEMPERATURE_2 - TEMPERATURE_1) / (mcu.temperature_2 - mcu.temperature_1);
    }
}
