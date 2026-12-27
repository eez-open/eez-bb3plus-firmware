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

// The ADC adds up so many conversions of a channel: a single one has a noise of some
// degrees.
#define OVERSAMPLING 16U

// Its noise is slower than these conversions too: the temperature is the average of about
// so many readings, one per second (diag.c)
#define TEMPERATURE_READINGS 16

static struct {
    uint16_t vrefint;
    uint16_t temperature_1;
    uint16_t temperature_2;
    bool is_started;
    uint8_t num_readings;
    float average_temperature;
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

// Both channels, 0.7 ms. The results are in JDR1 and JDR2.
static void start_conversions(void) {
    ADC1->CR = ADC_CR_ADVREGEN | ADC_CR_JADSTART;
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
    ADC1->CFGR2 = ADC_CFGR2_JOVSE | ADC_CFGR2_OVSR_1 | ADC_CFGR2_OVSR_0; // OVERSAMPLING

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

    // a sequence of two injected conversions: each has its own data register
    ADC1->JSQR = ADC_JSQR_JL_0 | (CHANNEL_VREFINT << ADC_JSQR_JSQ1_Pos) | (CHANNEL_TEMPERATURE << ADC_JSQR_JSQ2_Pos);
    // the sensor settles in 26 us
    delay_us(30);
    start_conversions();
    mcu.is_started = true;
}

void mcu_get_diag(hw_diag_t *diag) {
    diag->vdda = NAN;
    diag->temperature = NAN;
    if (!mcu.is_started) {
        return;
    }

    // of the conversions that the last call started, a second ago: no wait here
    if (!wait_bits(&ADC1->CR, ADC_CR_JADSTART, 0)) {
        return;
    }
    float vrefint = (float)ADC1->JDR1 / OVERSAMPLING;
    float temperature = (float)ADC1->JDR2 / OVERSAMPLING;
    start_conversions();
    if (vrefint == 0 || temperature == 0) {
        return;
    }
    diag->vdda = FACTORY_VDDA * mcu.vrefint / vrefint;
    if (mcu.temperature_2 != mcu.temperature_1) {
        float raw = temperature * diag->vdda / FACTORY_VDDA;
        float reading = TEMPERATURE_1 + (raw - mcu.temperature_1) * (TEMPERATURE_2 - TEMPERATURE_1) / (mcu.temperature_2 - mcu.temperature_1);
        // of all the readings until there are enough, then a running average
        if (mcu.num_readings < TEMPERATURE_READINGS) {
            mcu.num_readings++;
        }
        mcu.average_temperature += (reading - mcu.average_temperature) / mcu.num_readings;
        diag->temperature = mcu.average_temperature;
    }
}
