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

#include <stm32h5xx_ll_dma.h>

#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// Time and the MCU

uint32_t hw_tick_ms(void) {
    return HAL_GetTick();
}

// the lower 32 bits are the cycle counter, which wraps around every 17 s: the main loop
// calls it sooner
uint64_t hw_get_cycles(void) {
    static uint64_t cycles;
    cycles += (uint32_t)(DWT->CYCCNT - (uint32_t)cycles);
    return cycles;
}

void board_wait_until(uint64_t cycles) {
    while ((int32_t)(DWT->CYCCNT - (uint32_t)cycles) < 0) {
    }
}

void hw_delay_us(uint32_t us) {
    uint32_t start = DWT->CYCCNT;
    uint32_t cycles = us * (SystemCoreClock / 1000000U);
    while (DWT->CYCCNT - start < cycles) {
    }
}

// The UID is in the read-only area of the STM32H5, which is not cacheable: a
// read through the ICACHE (on since MX_ICACHE_Init) is a bus fault, so the
// ICACHE is off during the read. Without the interrupts: the one of USB reads the
// UID too (the serial number, usbd_desc.c) and turns the ICACHE on after it.
void hw_get_unique_id(uint32_t id[3]) {
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    HAL_ICACHE_Disable();
    id[0] = HAL_GetUIDw0();
    id[1] = HAL_GetUIDw1();
    id[2] = HAL_GetUIDw2();
    HAL_ICACHE_Enable();
    __set_PRIMASK(primask);
}

void board_stop_gpdma2(uint32_t channel) {
    if (LL_DMA_IsEnabledChannel(GPDMA2, channel)) {
        LL_DMA_SuspendChannel(GPDMA2, channel);
        uint32_t start = DWT->CYCCNT;
        // the transfer that runs, a few cycles
        while (!LL_DMA_IsActiveFlag_SUSP(GPDMA2, channel) && DWT->CYCCNT - start < SystemCoreClock / 100000U) {
        }
    }
    LL_DMA_ResetChannel(GPDMA2, channel);
    LL_DMA_ClearFlag_SUSP(GPDMA2, channel);
    LL_DMA_ClearFlag_TC(GPDMA2, channel);
}

////////////////////////////////////////////////////////////////////////////////
// The start: its steps, and the ones that failed (hw_diag_t)

static struct {
    uint8_t step;
    const char *step_name;
    bool is_step_failed;

    uint8_t first_failed;
    const char *first_failed_name;
    uint8_t num_failed;
} start;

void board_set_init_step(const char *name) {
    start.step++;
    start.step_name = name;
    start.is_step_failed = false;
}

void board_on_error(void) {
    if (start.is_step_failed) {
        return;
    }
    start.is_step_failed = true;
    if (start.num_failed == 0) {
        start.first_failed = start.step;
        start.first_failed_name = start.step_name;
    }
    start.num_failed++;
}

////////////////////////////////////////////////////////////////////////////////
// The main loop: the passes per second and the longest one

static struct {
    uint32_t period_start_ms;
    uint32_t last_cycles;
    uint32_t count;
    uint32_t longest_cycles;

    uint32_t per_second;
    uint32_t longest_us;
} loop;

static void count_loop(void) {
    uint32_t cycles = (uint32_t)hw_get_cycles();
    if (cycles - loop.last_cycles > loop.longest_cycles) {
        loop.longest_cycles = cycles - loop.last_cycles;
    }
    loop.last_cycles = cycles;
    loop.count++;

    uint32_t elapsed = HAL_GetTick() - loop.period_start_ms;
    if (elapsed >= 1000) {
        loop.per_second = (uint32_t)((uint64_t)loop.count * 1000U / elapsed);
        loop.longest_us = loop.longest_cycles / (SystemCoreClock / 1000000U);
        loop.period_start_ms += elapsed;
        loop.count = 0;
        loop.longest_cycles = 0;
    }
}

////////////////////////////////////////////////////////////////////////////////

void hw_get_diag(hw_diag_t *diag) {
    diag->external_clock = clock_is_external();
    diag->failed_init = start.first_failed;
    diag->failed_init_name = start.first_failed_name;
    diag->num_failed_inits = start.num_failed;
    fault_get_diag(diag);
    adc_get_diag(diag);
    pins_get_diag(diag);
    diag->loops_per_second = loop.per_second;
    diag->longest_loop_us = loop.longest_us;
}

////////////////////////////////////////////////////////////////////////////////
// The sync pulse of BB3+

void HAL_GPIO_EXTI_Rising_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == DIB_TIN_Pin) {
        // the sample streams take their position at the pulse, the sync actions
        // become due (*TRG starts the waveforms at the pulse)
        bb3_sync_on_pulse();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Init and the main loop: the drivers and the links, around the module
// (module.c)

void board_init(void) {
    // DWT cycle counter for hw_delay_us, the position of the sync pulse (adc.c),
    // the USB frame interval (usb.c) and the main loop
    DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    dac_init();

    // the runtime, the inputs and the outputs
    if (!module_init()) {
        Error_Handler();
    }

    // after the runtime: the first frame is built in spi_init
    spi_init();
    usb_init();

    loop.period_start_ms = HAL_GetTick();
    loop.last_cycles = DWT->CYCCNT;
}

void board_tick(void) {
    count_loop();
    dac_tick();
    module_tick();
    spi_tick();
    usb_tick();
}
