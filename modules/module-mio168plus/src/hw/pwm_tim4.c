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

// PWM1 - TIM4 CH1 (PD12), PWM2 - TIM4 CH2 (PD13), PWM mode 1 (output high
// while the counter is below CCR), started by pwm_tim4_init().

extern TIM_HandleTypeDef htim4;

void pwm_tim4_init(void) {
    if (HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1) != HAL_OK) {
        Error_Handler();
    }
    if (HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_2) != HAL_OK) {
        Error_Handler();
    }
}

void hw_pwm_tim4_write(uint16_t prescaler, uint16_t period, uint32_t pulse1, uint32_t pulse2) {
    // ARR and CCR preload: the new values are taken at the next update event,
    // so the running period is not cut short. The prescaler is always
    // preloaded. The update event is forced if the period has to change
    // immediately (e.g. from a very low frequency).
    __HAL_TIM_ENABLE_OCxPRELOAD(&htim4, TIM_CHANNEL_1);
    __HAL_TIM_ENABLE_OCxPRELOAD(&htim4, TIM_CHANNEL_2);
    htim4.Instance->CR1 |= TIM_CR1_ARPE;

    bool timing_changed = htim4.Instance->PSC != prescaler || htim4.Instance->ARR != period;

    htim4.Instance->PSC = prescaler;
    htim4.Instance->ARR = period;
    htim4.Instance->CCR1 = pulse1;
    htim4.Instance->CCR2 = pulse2;

    if (timing_changed) {
        // update event: reload PSC, ARR, CCR now and restart the counter
        htim4.Instance->EGR = TIM_EGR_UG;
    }
}
