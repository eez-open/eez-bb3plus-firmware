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

#include <stm32h5xx_ll_tim.h>

#include "board.h"
#include "../streams.h"

////////////////////////////////////////////////////////////////////////////////
// The analog inputs: TIM6 starts the conversions of ADC1 (see HW_ADC_SCAN_RATE), and
// when one ends, the interrupt switches the multiplexer to the next input that is on.
// Between the conversions ADC1 also measures, once per second, its internal reference
// and the temperature sensor, for the diagnostics.
//
//   inputs that are on  a conversion                  the period
//   two or more         32 samples, ~31 us            312.5 us
//   one, or none        16 samples, ~15 us            32 us

// TIM6 counts at 2 MHz (MX_TIM6_Init)
#define TIMER_CLOCK 2000000U
#define SCAN_PERIOD (TIMER_CLOCK / HW_ADC_SCAN_RATE)
#define SHORT_PERIOD (TIMER_CLOCK / HW_ADC_MAX_READINGS_PER_SECOND)
_Static_assert(SCAN_PERIOD * HW_ADC_SCAN_RATE == TIMER_CLOCK && SHORT_PERIOD * HW_ADC_MAX_READINGS_PER_SECOND == TIMER_CLOCK, "the timer has whole periods");

// the multiplexer: MUX0 .. MUX2 are the pins 13 .. 15 of the port C
#define MUX_PORT GPIOC
#define MUX_SHIFT 13
_Static_assert(MUX0_Pin == 1 << MUX_SHIFT && MUX1_Pin == 2 << MUX_SHIFT && MUX2_Pin == 4 << MUX_SHIFT, "the pins of the multiplexer changed");

// The inputs that are on, in the order they are converted. With none of them on there
// are still readings, without values: the digital inputs are read with them.
static uint8_t sequence[NUM_AIN];
static uint8_t num_inputs;
// conversions of a reading, and per second
static uint8_t conversions_per_reading;
static uint32_t conversion_rate;

// The raw values of the reading in progress, and its next conversion
static uint16_t raw_values[NUM_AIN];
static volatile uint8_t position;
// DWT cycle counter at the end of the last conversion
static volatile uint32_t conversion_cycles;

static void select_input(uint8_t i) {
    MUX_PORT->BSRR = (uint32_t)i << MUX_SHIFT | (uint32_t)(~i & 7) << (MUX_SHIFT + 16);
}

////////////////////////////////////////////////////////////////////////////////
// The supply of the MCU, which is also the reference of the ADC, from the internal
// reference (VREFINT), and the temperature. Each is one injected conversion (~10 us),
// started after a conversion of an input. It ends before the next one, also at the
// shortest period (~16 us are left of it).

// in conversions of the inputs, both start again when the inputs change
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
    static const uint32_t channels[] = { ADC_CHANNEL_VREFINT, ADC_CHANNEL_TEMPSENSOR };

    // the sampling times and the internal connections, start_diag_conversion selects
    // the channel
    for (uint32_t i = 0; i < sizeof(channels) / sizeof(channels[0]); i++) {
        ADC_InjectionConfTypeDef config = {
            .InjectedChannel = channels[i],
            .InjectedRank = ADC_INJECTED_RANK_1,
            .InjectedSamplingTime = ADC_SAMPLETIME_640CYCLES_5,
            .InjectedSingleDiff = ADC_SINGLE_ENDED,
            .InjectedOffsetNumber = ADC_OFFSET_NONE,
            .InjectedNbrOfConversion = 1,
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

static void start_diag_conversion(uint32_t channel) {
    LL_ADC_INJ_SetSequencerRanks(ADC1, LL_ADC_INJ_RANK_1, channel);
    LL_ADC_ClearFlag_JEOS(ADC1);
    LL_ADC_INJ_StartConversion(ADC1);
}

static bool read_diag_conversion(volatile uint16_t *raw) {
    if (!LL_ADC_IsActiveFlag_JEOS(ADC1)) {
        return false;
    }
    *raw = LL_ADC_INJ_ReadConversionData12(ADC1, LL_ADC_INJ_RANK_1);
    return true;
}

// After each conversion of an input
static void tick_diag_conversions(void) {
    if (diag_count == 0) {
        start_diag_conversion(LL_ADC_CHANNEL_VREFINT);
    } else if (diag_count == 1) {
        if (read_diag_conversion(&vrefint_raw)) {
            start_diag_conversion(LL_ADC_CHANNEL_TEMPSENSOR);
        }
    } else if (diag_count == 2) {
        read_diag_conversion(&temperature_raw);
    }
    if (++diag_count == conversion_rate) {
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
    uint8_t i = position;
    uint16_t raw = (uint16_t)HAL_ADC_GetValue(hadc);
    if (num_inputs > 0) {
        raw_values[sequence[i]] = raw;
    }

    uint8_t next = i + 1 == conversions_per_reading ? 0 : i + 1;
    if (num_inputs > 1) {
        select_input(sequence[next]);
    }

    // the interrupt of the sync pulse doesn't come between the changes
    // (hw_adc_get_sync_position)
    __disable_irq();
    if (next == 0) {
        streams_on_reading(raw_values, hw_din_read());
    }
    position = next;
    conversion_cycles = now;
    __enable_irq();

    tick_diag_conversions();
}

static void set_inputs(uint8_t inputs) {
    uint8_t num = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        raw_values[ain] = 0;
        if ((inputs >> ain) & 1) {
            sequence[num++] = ain;
        }
    }
    if (num > 0) {
        select_input(sequence[0]);
    }

    __disable_irq();
    num_inputs = num;
    conversions_per_reading = num > 1 ? num : 1;
    conversion_rate = num > 1 ? HW_ADC_SCAN_RATE : HW_ADC_MAX_READINGS_PER_SECOND;
    position = 0;
    conversion_cycles = DWT->CYCCNT;
    __enable_irq();

    diag_count = 0;

    // the same raw values with both
    if (num > 1) {
        LL_ADC_ConfigOverSamplingRatioShift(ADC1, LL_ADC_OVS_RATIO_32, LL_ADC_OVS_SHIFT_RIGHT_2);
    } else {
        LL_ADC_ConfigOverSamplingRatioShift(ADC1, LL_ADC_OVS_RATIO_16, LL_ADC_OVS_SHIFT_RIGHT_1);
    }
}

// The first conversion comes after a whole SCAN_PERIOD, so the multiplexer settles, also
// if the next ones come sooner.
static void start_timer(void) {
    LL_TIM_DisableARRPreload(TIM6);
    LL_TIM_SetCounter(TIM6, 0);
    LL_TIM_SetAutoReload(TIM6, SCAN_PERIOD - 1);
    LL_TIM_EnableARRPreload(TIM6);
    LL_TIM_SetAutoReload(TIM6, TIMER_CLOCK / conversion_rate - 1);
    LL_TIM_EnableCounter(TIM6);
}

void hw_adc_start(uint8_t inputs) {
    read_factory_values();
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK) {
        Error_Handler();
    }
    configure_diag_conversions();

    set_inputs(inputs);
    if (HAL_ADC_Start_IT(&hadc1) != HAL_OK) {
        Error_Handler();
    }
    start_timer();
}

uint32_t hw_adc_change_inputs_begin(void) {
    LL_TIM_DisableCounter(TIM6);
    HAL_NVIC_DisableIRQ(ADC1_IRQn);

    // a conversion that runs is not used, it ends in a few us
    LL_ADC_REG_StopConversion(ADC1);
    uint32_t start = DWT->CYCCNT;
    while (LL_ADC_REG_IsConversionOngoing(ADC1) || LL_ADC_INJ_IsConversionOngoing(ADC1)) {
        if (DWT->CYCCNT - start > SystemCoreClock / 1000U) {
            Error_Handler();
        }
    }
    LL_ADC_ClearFlag_EOC(ADC1);
    LL_ADC_ClearFlag_EOS(ADC1);
    LL_ADC_ClearFlag_JEOS(ADC1);
    HAL_NVIC_ClearPendingIRQ(ADC1_IRQn);

    return bb3_readings_taken();
}

void hw_adc_change_inputs_end(uint8_t inputs) {
    set_inputs(inputs);
    HAL_NVIC_EnableIRQ(ADC1_IRQn);
    LL_ADC_REG_StartConversion(ADC1);
    start_timer();
}

uint32_t hw_adc_get_sync_position(float *fraction) {
    float cycles_per_conversion = (float)SystemCoreClock / conversion_rate;
    float done = (DWT->CYCCNT - conversion_cycles) / cycles_per_conversion;
    // e.g. the interrupt is pending, the conversion has just ended
    if (done > 0.999f) {
        done = 0.999f;
    }
    *fraction = (position + done) / conversions_per_reading;
    return bb3_readings_taken();
}
