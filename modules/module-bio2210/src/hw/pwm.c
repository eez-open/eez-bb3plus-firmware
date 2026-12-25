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
// PWM: the timers run all the time, a pin gets the output of its timer with
// hw_pin_set_function. PWM1, PWM2 and PWM3 are the channels 3, 2 and 1 of TIM1, PWM4
// is the channel 4 of TIM5.

static void start_timers(void) {
    static bool started;
    if (started) {
        return;
    }
    started = true;

    // the period is preloaded, as the pulses are
    TIM1->CR1 |= TIM_CR1_ARPE;
    TIM5->CR1 |= TIM_CR1_ARPE;
    if (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1) != HAL_OK ||
        HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_2) != HAL_OK ||
        HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_3) != HAL_OK ||
        HAL_TIM_PWM_Start(&htim5, TIM_CHANNEL_4) != HAL_OK
    ) {
        Error_Handler();
    }
}

// The new pulses come with the next period, all at once. With another frequency the
// timer starts a new period at once: the old one can take up to 10 s.
static void begin_update(TIM_TypeDef *timer) {
    timer->CR1 |= TIM_CR1_UDIS;
}

static void end_update(TIM_TypeDef *timer, uint32_t prescaler, uint32_t period) {
    bool changed = timer->PSC != prescaler - 1 || timer->ARR != period - 1;
    timer->PSC = prescaler - 1;
    timer->ARR = period - 1;
    timer->CR1 &= ~TIM_CR1_UDIS;
    if (changed) {
        timer->EGR = TIM_EGR_UG;
    }
}

void hw_pwm_timer1_write(uint32_t prescaler, uint32_t period, const uint32_t pulse[HW_PWM_TIMER1_NUM_CHANNELS]) {
    start_timers();
    begin_update(TIM1);
    TIM1->CCR3 = pulse[0];
    TIM1->CCR2 = pulse[1];
    TIM1->CCR1 = pulse[2];
    end_update(TIM1, prescaler, period);
}

void hw_pwm_timer5_write(uint32_t period, uint32_t pulse) {
    start_timers();
    begin_update(TIM5);
    TIM5->CCR4 = pulse;
    end_update(TIM5, 1, period);
}

////////////////////////////////////////////////////////////////////////////////
// The clock output: MCO1 of the MCU, the 10 MHz clock of BB3+ and the divider

void hw_clock_output_write(uint8_t divider) {
    MODIFY_REG(RCC->CFGR1, RCC_CFGR1_MCO1SEL | RCC_CFGR1_MCO1PRE, RCC_MCO1SOURCE_HSE | (uint32_t)divider << RCC_CFGR1_MCO1PRE_Pos);
}
