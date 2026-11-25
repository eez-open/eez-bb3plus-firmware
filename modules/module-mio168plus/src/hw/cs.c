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

////////////////////////////////////////////////////////////////////////////////
// Chip selects of the SPI3 and SPI4 devices are decoded from CS_A2..A0 by one
// decoder shared by both buses, see CS_CODE_NONE.

void delay_init(void) {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void delay_us(uint32_t us) {
    uint32_t start = DWT->CYCCNT;
    uint32_t cycles = us * (SystemCoreClock / 1000000U);
    while (DWT->CYCCNT - start < cycles) {
    }
}

// CS_A2..A0 are all on the same port (GPIOA)
void cs_set_code(uint8_t code) {
    if (code != CS_CODE_NONE) {
        // the idle code selects the ADC: tSCCS after its last reading
        adc_wait_cs_hold();
    }

    uint32_t set = 0;
    uint32_t reset = 0;
    if (code & 0b001) set |= CS_A0_Pin; else reset |= CS_A0_Pin;
    if (code & 0b010) set |= CS_A1_Pin; else reset |= CS_A1_Pin;
    if (code & 0b100) set |= CS_A2_Pin; else reset |= CS_A2_Pin;

    // all three address lines change at once, otherwise the decoder could
    // shortly select some other device in between
    CS_A0_GPIO_Port->BSRR = set | (reset << 16);
}

////////////////////////////////////////////////////////////////////////////////
// IO lock: masks the function generator sample interrupt (funcgen_tim7.c), the
// ADC interrupt (afe3/adc.c) doesn't start a reading while the IO is locked

static volatile uint32_t io_lock_count;

static bool is_in_interrupt(void) {
    return __get_IPSR() != 0;
}

void hw_io_lock(void) {
    if (is_in_interrupt()) {
        return;
    }
    // counted before the timer interrupt is masked: at the end of its reading
    // the ADC interrupt unmasks it only if the IO isn't locked
    io_lock_count++;
    NVIC_DisableIRQ(TIM7_IRQn);
    __DSB();
    __ISB();
    // the reading the ADC interrupt started uses the chip select decoder
    adc_wait_transfer();
}

void hw_io_unlock(void) {
    if (is_in_interrupt() || io_lock_count == 0) {
        return;
    }
    if (io_lock_count > 1) {
        io_lock_count--;
        return;
    }

    // The ADC interrupt waits, so it can't start a reading (which masks the
    // timer interrupt) before the timer interrupt is unmasked. The conversion
    // that came while the IO was locked is read now.
    HAL_NVIC_DisableIRQ(AFE_DRDY_EXTI_IRQn);
    __DSB();
    __ISB();
    adc_on_io_unlock();
    io_lock_count = 0;
    NVIC_EnableIRQ(TIM7_IRQn);
    HAL_NVIC_EnableIRQ(AFE_DRDY_EXTI_IRQn);
}

bool io_is_locked(void) {
    return io_lock_count > 0;
}
