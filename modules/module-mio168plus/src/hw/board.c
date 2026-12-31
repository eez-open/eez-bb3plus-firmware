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
#include "../afe3/ain.h"
#include "../aout.h"

////////////////////////////////////////////////////////////////////////////////
// The hw_... functions of hw.h

uint32_t hw_tick_ms(void) {
    return HAL_GetTick();
}

void hw_delay_ms(uint32_t ms) {
    HAL_Delay(ms);
}

void hw_get_unique_id(uint32_t id[3]) {
    id[0] = HAL_GetUIDw0();
    id[1] = HAL_GetUIDw1();
    id[2] = HAL_GetUIDw2();
}

////////////////////////////////////////////////////////////////////////////////
// Diagnostics (diag.c)

// the passes of the main loop (board_tick) in the second that runs, and in the last
// one
static struct {
    uint32_t last_cycles;
    uint32_t start_ms;
    uint32_t count;
    uint32_t longest_cycles;
    uint32_t per_second;
    uint32_t longest_us;
} loop;

static void count_loop(void) {
    uint32_t cycles = DWT->CYCCNT;
    if (cycles - loop.last_cycles > loop.longest_cycles) {
        loop.longest_cycles = cycles - loop.last_cycles;
    }
    loop.last_cycles = cycles;
    loop.count++;

    uint32_t elapsed = HAL_GetTick() - loop.start_ms;
    if (elapsed >= 1000) {
        loop.per_second = (uint32_t)((uint64_t)loop.count * 1000U / elapsed);
        loop.longest_us = loop.longest_cycles / (SystemCoreClock / 1000000U);
        loop.start_ms += elapsed;
        loop.count = 0;
        loop.longest_cycles = 0;
    }
}

// Each transfer has the IO locked for less than the time between the ADC readings
// at AIN_READINGS_PER_SECOND, so no reading is lost.
static void get_chips(hw_diag_t *diag) {
    diag->din_ok = din_check(&diag->din_conf);
    uint8_t inputs;
    diag->dac_alarm = hw_ioexp1_read_inputs(&inputs) && !(inputs & IOEXP1_DAC_ALARM);
    diag->dout_ok = dout_check();

    diag->afe_ioexp_ok = false;
    diag->afe_ioexp_conf = 0;
    diag->afe_relays_ok = false;
    diag->amplifier_faults = 0;
    if (ain_is_afe_present()) {
        diag->afe_ioexp_ok = afe3_ioexp_check(&diag->afe_ioexp_conf);
        diag->afe_relays_ok = afe3_relay_check();
        uint8_t outputs;
        if (diag->afe_ioexp_ok && hw_afe3_ioexp_read_diag(&outputs)) {
            diag->amplifier_faults = (outputs & AFE3_IOEXP_DIAG_1 ? 0 : 1) | (outputs & AFE3_IOEXP_DIAG_2 ? 0 : 2);
        }
    }
}

// board_io_reset initialized the chips again: what was read before it is over
static bool chips_changed;

void hw_get_diag(hw_diag_t *diag) {
    if (adc_get_rate() == AIN_READINGS_PER_SECOND || chips_changed) {
        chips_changed = false;
        get_chips(diag);
    }
    adc_get_diag(diag);
    mcu_get_diag(diag);
    fault_get_diag(diag);
    diag->loops_per_second = loop.per_second;
    diag->longest_loop_us = loop.longest_us;
}

////////////////////////////////////////////////////////////////////////////////
// Init, the IO reset and the main loop: the drivers and the links, around the
// module (module.c)

void board_init(void) {
    // the ADC and the SPI4 devices are held in reset (IO_RESET low since
    // MX_GPIO_Init)
    HAL_Delay(10);
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_SET);

    pwm_tim4_init();

    delay_init();
    cs_set_code(CS_CODE_NONE);

    mcu_init();

    // the devices that don't answer are reported by diag.c
    dout_hw_init();
    // IOEXP1 before the module, the AFE ID is read from it (ain_init)
    din_init();

    // the inputs and outputs and the runtime
    if (!module_init()) {
        Error_Handler();
    }

    // after the AFE ranges are set (ain_init)
    if (ain_is_afe_present()) {
        adc_init();
    }

    funcgen_tim7_init();

    // after the runtime: the first frame is built in spi_init
    spi_init();
    usb_init();
}

void board_io_reset(void) {
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_RESET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_SET);
    HAL_Delay(10);

    // the last set state
    uint8_t dout = hw_dout_get();
    dout_hw_init();
    hw_dout_write(dout);

    din_init();

    aout_restore();

    ain_restore();
    adc_restart();

    chips_changed = true;
}

// EXTI9_5: AFE_DRDY (falling edge), DIB_OE_SYNC (rising edge), the same
// priority as the function generator timer interrupt
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == AFE_DRDY_Pin) {
        adc_on_drdy();
    } else if (GPIO_Pin == DIB_OE_SYNC_Pin) {
        // the sample streams take their position at the pulse, the sync
        // actions become due (*TRG starts the waveforms at the pulse)
        bb3_sync_on_pulse();
    }
}

void board_tick(void) {
    count_loop();

    // the TEST1 test point blinks (1 s period) while the main loop runs
    HAL_GPIO_WritePin(TEST1_GPIO_Port, TEST1_Pin, HAL_GetTick() % 1000 < 500 ? GPIO_PIN_SET : GPIO_PIN_RESET);

    adc_tick();

    module_tick();

    spi_tick();

    usb_tick();
}
