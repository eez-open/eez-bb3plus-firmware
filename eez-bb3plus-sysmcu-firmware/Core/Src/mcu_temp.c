/*
 * EEZ BB3+ Application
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

/*
 * Each sample converts the temperature sensor and VREFINT (rank 1 and 2 of
 * the regular sequence). VREFINT gives VDDA, so the temperature sensor value
 * can be scaled to the 3.0 V of the calibration values TS_CAL1 (30 C) and
 * TS_CAL2 (130 C). SAMPLES samples are averaged.
 *
 * The configuration is done here and not in the .ioc: the generated
 * MX_ADC1_Init() has a sampling time too short for the temperature sensor
 * (it needs at least 5 us).
 */

#include "main.h"

#include "mcu_temp.h"

extern ADC_HandleTypeDef hadc1;

#define SAMPLE_INTERVAL_MS 50
#define SAMPLES 16
#define ADC_TIMEOUT_MS 2

static bool adc_ok;
static uint32_t last_sample_tick;

static uint32_t sum_temp;
static uint32_t sum_vref;
static uint32_t num_samples;

static bool valid;
static int32_t temperature; // 0.01 C

void mcu_temp_init(void) {
	// ADC clock 64 MHz / 4 = 16 MHz: 160.5 cycles are 10 us
	hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
	hadc1.Init.ScanConvMode = ADC_SCAN_ENABLE;
	hadc1.Init.NbrOfConversion = 2;
	hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
	// the second conversion waits until the first one is read
	hadc1.Init.LowPowerAutoWait = ENABLE;
	hadc1.Init.SamplingTimeCommon1 = ADC_SAMPLETIME_160CYCLES_5;
	hadc1.Init.SamplingTimeCommon2 = ADC_SAMPLETIME_160CYCLES_5;
	if (HAL_ADC_Init(&hadc1) != HAL_OK) {
		return;
	}

	if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK) {
		return;
	}

	ADC_ChannelConfTypeDef config = {0};
	config.SamplingTime = ADC_SAMPLINGTIME_COMMON_1;

	config.Channel = ADC_CHANNEL_TEMPSENSOR;
	config.Rank = ADC_REGULAR_RANK_1;
	if (HAL_ADC_ConfigChannel(&hadc1, &config) != HAL_OK) {
		return;
	}

	config.Channel = ADC_CHANNEL_VREFINT;
	config.Rank = ADC_REGULAR_RANK_2;
	if (HAL_ADC_ConfigChannel(&hadc1, &config) != HAL_OK) {
		return;
	}

	adc_ok = true;
}

static bool sample(uint32_t *raw_temp, uint32_t *raw_vref) {
	if (HAL_ADC_Start(&hadc1) != HAL_OK) {
		return false;
	}

	bool ok = HAL_ADC_PollForConversion(&hadc1, ADC_TIMEOUT_MS) == HAL_OK;
	if (ok) {
		*raw_temp = HAL_ADC_GetValue(&hadc1);
		ok = HAL_ADC_PollForConversion(&hadc1, ADC_TIMEOUT_MS) == HAL_OK;
		if (ok) {
			*raw_vref = HAL_ADC_GetValue(&hadc1);
		}
	}

	HAL_ADC_Stop(&hadc1);
	return ok;
}

static void calculate(void) {
	uint32_t ts_cal1 = *TEMPSENSOR_CAL1_ADDR;
	uint32_t ts_cal2 = *TEMPSENSOR_CAL2_ADDR;
	uint32_t vrefint_cal = *VREFINT_CAL_ADDR;
	if (ts_cal2 <= ts_cal1) {
		valid = false;
		return;
	}

	// the average temperature sensor value scaled to VDDA = 3.0 V, times SAMPLES:
	// raw * VDDA / 3.0 V = raw * VREFINT_CAL / raw_vref
	uint32_t avg_vref = (sum_vref + SAMPLES / 2) / SAMPLES;
	if (avg_vref == 0) {
		valid = false;
		return;
	}
	int32_t raw_3v0 = (int32_t)(sum_temp * vrefint_cal / avg_vref);

	int32_t delta = raw_3v0 - (int32_t)(ts_cal1 * SAMPLES);
	int32_t span = (int32_t)((ts_cal2 - ts_cal1) * SAMPLES);
	temperature = TEMPSENSOR_CAL1_TEMP * 100 + delta * (TEMPSENSOR_CAL2_TEMP - TEMPSENSOR_CAL1_TEMP) * 100 / span;
	valid = true;
}

void mcu_temp_tick(void) {
	if (!adc_ok) {
		return;
	}

	uint32_t now = HAL_GetTick();
	if (now - last_sample_tick < SAMPLE_INTERVAL_MS) {
		return;
	}
	last_sample_tick = now;

	uint32_t raw_temp;
	uint32_t raw_vref;
	if (!sample(&raw_temp, &raw_vref)) {
		sum_temp = 0;
		sum_vref = 0;
		num_samples = 0;
		valid = false;
		return;
	}

	sum_temp += raw_temp;
	sum_vref += raw_vref;
	if (++num_samples == SAMPLES) {
		calculate();
		sum_temp = 0;
		sum_vref = 0;
		num_samples = 0;
	}
}

bool mcu_temp_valid(void) {
	return valid;
}

int32_t mcu_temp_get(void) {
	return temperature;
}
