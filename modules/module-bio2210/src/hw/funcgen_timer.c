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
#include "../funcgen.h"

// TIM7, FUNCGEN_SAMPLE_RATE (the period is in the .ioc)

void hw_funcgen_timer_enable(bool enable) {
    if (!enable) {
        TIM7->CR1 &= ~TIM_CR1_CEN;
        TIM7->SR = 0;
    } else if (!(TIM7->CR1 & TIM_CR1_CEN)) {
        // the first interrupt at once
        TIM7->CNT = TIM7->ARR;
        TIM7->SR = 0;
        TIM7->DIER = TIM_DIER_UIE;
        TIM7->CR1 |= TIM_CR1_CEN;
    }
}

void hw_funcgen_timer_lock(void) {
    HAL_NVIC_DisableIRQ(TIM7_IRQn);
}

void hw_funcgen_timer_unlock(void) {
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim) {
    if (htim->Instance == TIM7) {
        funcgen_on_sample();
    }
}
