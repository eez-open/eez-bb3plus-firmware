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
#include "../funcgen.h"

// Function generator sample timer: TIM7 (basic timer, APB1_TIMER_CLOCK)
// update interrupt at FUNCGEN_SAMPLE_RATE. Not configured in CubeMX, so the
// registers are set here.

// the same as the ADC interrupts (DRDY, SPI3 DMA): they share the chip select
// decoder, so they must not preempt each other. Above the SPI2 (BB3+ link) and
// USB interrupts, which would delay the ADC reading (at 64 kSPS the reading
// has to end before the next conversion updates the data).
#define TIM7_IRQ_PRIORITY 0

void funcgen_tim7_init(void) {
    __HAL_RCC_TIM7_CLK_ENABLE();

    TIM7->CR1 = TIM_CR1_ARPE;
    TIM7->PSC = 0;
    TIM7->ARR = APB1_TIMER_CLOCK / FUNCGEN_SAMPLE_RATE - 1;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM7->DIER = TIM_DIER_UIE;

    HAL_NVIC_SetPriority(TIM7_IRQn, TIM7_IRQ_PRIORITY, 0);
    // enabled in NVIC all the time (masked only by hw_io_lock), the counter is
    // started and stopped
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

void hw_funcgen_tim7_enable(bool enable) {
    if (enable) {
        if (!(TIM7->CR1 & TIM_CR1_CEN)) {
            TIM7->CNT = 0;
            TIM7->CR1 |= TIM_CR1_CEN;
        }
    } else {
        TIM7->CR1 &= ~TIM_CR1_CEN;
        TIM7->SR = 0;
    }
}

void TIM7_IRQHandler(void) {
    if (TIM7->SR & TIM_SR_UIF) {
        TIM7->SR = ~TIM_SR_UIF;
        funcgen_on_sample();
    }
}
