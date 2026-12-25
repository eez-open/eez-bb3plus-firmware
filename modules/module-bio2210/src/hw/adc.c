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

#include <math.h>

#include <bb3-readings.h>

#include "board.h"
#include "../streams.h"

////////////////////////////////////////////////////////////////////////////////
// The analog inputs: TIM6 starts a conversion of ADC1 (32 samples, ~31 us)
// HW_ADC_CONVERSION_RATE times per second. When it ends, the interrupt switches the
// multiplexer to the next input, which has until the next conversion to settle.
//
// Once per second, between two such conversions, ADC1 also measures its internal
// reference and the temperature sensor, for the diagnostics.

// the multiplexer: MUX0 .. MUX2 are the pins 13 .. 15 of the port C
#define MUX_PORT GPIOC
#define MUX_SHIFT 13
_Static_assert(MUX0_Pin == 1 << MUX_SHIFT && MUX1_Pin == 2 << MUX_SHIFT && MUX2_Pin == 4 << MUX_SHIFT, "the pins of the multiplexer changed");

// The raw values of the reading in progress, and its next input
static uint16_t raw_values[NUM_AIN];
static volatile uint8_t input;
// DWT cycle counter at the end of the last conversion
static volatile uint32_t conversion_cycles;

static void select_input(uint8_t i) {
    MUX_PORT->BSRR = (uint32_t)i << MUX_SHIFT | (uint32_t)(~i & 7) << (MUX_SHIFT + 16);
}

////////////////////////////////////////////////////////////////////////////////
// The supply of the MCU, which is also the reference of the ADC, from the internal
// reference (VREFINT), and the temperature. They are measured as injected
// conversions, each twice: the first one charges the sampling capacitor, only the
// second one is used.

#define NUM_DIAG_CONVERSIONS 4
#define DIAG_VREFINT LL_ADC_INJ_RANK_2
#define DIAG_TEMPERATURE LL_ADC_INJ_RANK_4

// in conversions of the inputs
#define DIAG_PERIOD HW_ADC_CONVERSION_RATE

static uint32_t diag_count;
// 0 - not measured
static volatile uint16_t vrefint_raw;
static volatile uint16_t temperature_raw;

// the raw values measured in the factory, with the reference of 3.3 V
static struct {
    float vrefint;
    float temperature1;
    float temperature2;
} factory;

static void read_factory_values(void) {
    // the same read-only area as the UID (hw_get_unique_id)
    HAL_ICACHE_Disable();
    factory.vrefint = *VREFINT_CAL_ADDR;
    factory.temperature1 = *TEMPSENSOR_CAL1_ADDR;
    factory.temperature2 = *TEMPSENSOR_CAL2_ADDR;
    HAL_ICACHE_Enable();
}

static void configure_diag_conversions(void) {
    static const uint32_t channels[NUM_DIAG_CONVERSIONS] = {
        ADC_CHANNEL_VREFINT, ADC_CHANNEL_VREFINT, ADC_CHANNEL_TEMPSENSOR, ADC_CHANNEL_TEMPSENSOR
    };
    static const uint32_t ranks[NUM_DIAG_CONVERSIONS] = {
        ADC_INJECTED_RANK_1, ADC_INJECTED_RANK_2, ADC_INJECTED_RANK_3, ADC_INJECTED_RANK_4
    };

    // HAL configures more than one injected conversion only if this is set, the
    // regular group stays one conversion
    hadc1.Init.ScanConvMode = ADC_SCAN_ENABLE;

    for (int i = 0; i < NUM_DIAG_CONVERSIONS; i++) {
        ADC_InjectionConfTypeDef config = {
            .InjectedChannel = channels[i],
            .InjectedRank = ranks[i],
            .InjectedSamplingTime = ADC_SAMPLETIME_640CYCLES_5,
            .InjectedSingleDiff = ADC_SINGLE_ENDED,
            .InjectedOffsetNumber = ADC_OFFSET_NONE,
            .InjectedNbrOfConversion = NUM_DIAG_CONVERSIONS,
            .InjectedDiscontinuousConvMode = DISABLE,
            .AutoInjectedConv = DISABLE,
            .QueueInjectedContext = DISABLE,
            .ExternalTrigInjecConv = ADC_INJECTED_SOFTWARE_START,
            .ExternalTrigInjecConvEdge = ADC_EXTERNALTRIGINJECCONV_EDGE_NONE,
            .InjecOversamplingMode = DISABLE,
        };
        if (HAL_ADCEx_InjectedConfigChannel(&hadc1, &config) != HAL_OK) {
            Error_Handler();
        }
    }
}

// After each conversion of an input: ~280 us until the next one, the four
// conversions take ~42 us.
static void tick_diag_conversions(void) {
    if (diag_count == 0) {
        LL_ADC_ClearFlag_JEOS(ADC1);
        LL_ADC_INJ_StartConversion(ADC1);
    } else if (diag_count == 1 && LL_ADC_IsActiveFlag_JEOS(ADC1)) {
        vrefint_raw = LL_ADC_INJ_ReadConversionData12(ADC1, DIAG_VREFINT);
        temperature_raw = LL_ADC_INJ_ReadConversionData12(ADC1, DIAG_TEMPERATURE);
    }
    if (++diag_count == DIAG_PERIOD) {
        diag_count = 0;
    }
}

void adc_get_diag(hw_diag_t *diag) {
    diag->vdda = NAN;
    diag->temperature = NAN;
    if (vrefint_raw == 0) {
        return;
    }
    const float factory_vdda = VREFINT_CAL_VREF / 1000.0f;
    diag->vdda = factory_vdda * factory.vrefint / vrefint_raw;
    if (factory.temperature2 != factory.temperature1) {
        float raw = temperature_raw * diag->vdda / factory_vdda;
        diag->temperature = TEMPSENSOR_CAL1_TEMP + (raw - factory.temperature1) * (TEMPSENSOR_CAL2_TEMP - TEMPSENSOR_CAL1_TEMP) / (factory.temperature2 - factory.temperature1);
    }
}

////////////////////////////////////////////////////////////////////////////////

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc) {
    uint32_t now = DWT->CYCCNT;
    uint8_t i = input;
    raw_values[i] = (uint16_t)HAL_ADC_GetValue(hadc);

    uint8_t next = i + 1 == NUM_AIN ? 0 : i + 1;
    select_input(next);

    // the interrupt of the sync pulse doesn't come between the changes
    // (hw_adc_get_sync_position)
    __disable_irq();
    if (next == 0) {
        streams_on_reading(raw_values, hw_din_read());
    }
    input = next;
    conversion_cycles = now;
    __enable_irq();

    tick_diag_conversions();
}

void hw_adc_start(void) {
    read_factory_values();
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK) {
        Error_Handler();
    }
    configure_diag_conversions();

    input = 0;
    select_input(0);
    conversion_cycles = DWT->CYCCNT;
    if (HAL_ADC_Start_IT(&hadc1) != HAL_OK || HAL_TIM_Base_Start(&htim6) != HAL_OK) {
        Error_Handler();
    }
}

uint32_t hw_adc_get_sync_position(float *fraction) {
    float cycles_per_conversion = (float)SystemCoreClock / HW_ADC_CONVERSION_RATE;
    float done = (DWT->CYCCNT - conversion_cycles) / cycles_per_conversion;
    // e.g. the interrupt is pending, the conversion has just ended
    if (done > 0.999f) {
        done = 0.999f;
    }
    *fraction = (input + done) / NUM_AIN;
    return bb3_readings_taken();
}
