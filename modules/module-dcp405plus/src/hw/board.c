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

global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
// Measurements for DIAG:INFO:ADC? and DIAG:INFO:CPU?

// main loop iterations (board_tick), for the CPU load, and the longest one in the
// second that runs
static uint32_t main_loop_count;
static uint32_t longest_loop_cycles;

static void count_loop(void) {
    static uint32_t last_cycles;
    uint32_t cycles = DWT->CYCCNT;
    if (cycles - last_cycles > longest_loop_cycles) {
        longest_loop_cycles = cycles - last_cycles;
    }
    last_cycles = cycles;
    main_loop_count++;
    fault_main_loop_runs();
}

// Updates the measured rates (the power channel measurement is in channel.c).
static void update_measurements(void) {
    // The ADC readings (DIAG:INFO:ADC?) and the USB frames (DIAG:INFO:CPU?)
    // per second, over 1 s windows so the reported values don't jitter.
    // Between updates they hold the rate of the previous window.
    static uint32_t rate_last_tick;
    static uint32_t rate_last_readings;
    static uint32_t rate_last_usb_count;

    // CPU load (DWT cycle counter, wraps after 17 s at 250 MHz)
    static uint32_t last_adc_isr_cycles;
    static uint32_t last_usb_isr_cycles;
    static uint32_t last_usb_build_cycles;
    static uint32_t last_loops;

    uint32_t tick = HAL_GetTick();
    uint32_t elapsed = tick - rate_last_tick;
    if (elapsed >= 1000) {
        uint32_t readings = adc_get_readings_taken();
        uint32_t usb_count = usb_get_frame_count();

        global_vars.measured_reading_rate = (readings - rate_last_readings) * 1000U / elapsed;
        global_vars.diag.usb_frames_per_second = (usb_count - rate_last_usb_count) * 1000U / elapsed;

        rate_last_tick = tick;
        rate_last_readings = readings;
        rate_last_usb_count = usb_count;

        uint32_t adc_isr_cycles, usb_isr_cycles, usb_build_cycles;
        adc_get_diag(&global_vars.diag.adc_busy, &global_vars.diag.adc_errors, &global_vars.diag.adc_stalls, &adc_isr_cycles);
        usb_get_cycles(&usb_isr_cycles, &usb_build_cycles);

        uint64_t cycles = (uint64_t)elapsed * (SystemCoreClock / 1000U);
        global_vars.diag.adc_isr = (uint16_t)((uint64_t)(adc_isr_cycles - last_adc_isr_cycles) * 1000U / cycles);
        global_vars.diag.usb_isr = (uint16_t)((uint64_t)(usb_isr_cycles - last_usb_isr_cycles) * 1000U / cycles);
        global_vars.diag.usb_build = (uint16_t)((uint64_t)(usb_build_cycles - last_usb_build_cycles) * 1000U / cycles);
        global_vars.diag.loops_per_second = (main_loop_count - last_loops) * 1000U / elapsed;
        global_vars.diag.longest_loop_us = longest_loop_cycles / (SystemCoreClock / 1000000U);
        longest_loop_cycles = 0;

        last_adc_isr_cycles = adc_isr_cycles;
        last_usb_isr_cycles = usb_isr_cycles;
        last_usb_build_cycles = usb_build_cycles;
        last_loops = main_loop_count;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Init and the main loop: the drivers and the links, around the module
// (module.c)

void board_init(void) {
    // DWT cycle counter for the CPU load (update_measurements) and hw_tick_us
    DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    mcu_init();

    adc_init(CH_MON_READING_RATE_DEFAULT);

    hw_set_output_enable(false);

    // the DAC tick, before the channel sets the DACs (channel_init)
    dac_start();

    // the IOEXP, the ADC and the DAC, if the module has AC power already
    analog_init();

    // the runtime and the channel
    if (!module_init()) {
        Error_Handler();
    }

    // after the runtime: the first frame is built in spi_init
    spi_init();
    usb_init();
}

void board_tick(void) {
    count_loop();

    ioexp_tick();

    analog_tick();

    hw_tick();

    adc_tick();

    update_measurements();

    module_tick();

    spi_tick();

    usb_tick();
}
