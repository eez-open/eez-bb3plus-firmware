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

    bool dout_ok = dout_hw_init();
    // IOEXP1 before the module, the AFE ID is read from it (ain_init)
    bool din_ok = din_init();

    // the inputs and outputs and the runtime
    if (!module_init()) {
        Error_Handler();
    }

    // after the AFE ranges are set (ain_init)
    bool adc_ok = ain_is_afe_present() ? adc_init() : true;

    funcgen_tim7_init();

    // after the runtime: the first frame is built in spi_init
    spi_init();
    usb_init();

    // the devices that didn't answer
    module_report_init_error(dout_ok, CHANNEL_DOUT, "DOUT switch not responding");
    module_report_init_error(din_ok, CHANNEL_DIN, "DIN IOEXP not responding");
    module_report_init_error(adc_ok, BB3_SCPI_NO_CHANNEL, "ADC not responding");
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
    adc_init();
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
    // the TEST1 test point blinks (1 s period) while the main loop runs
    HAL_GPIO_WritePin(TEST1_GPIO_Port, TEST1_Pin, HAL_GetTick() % 1000 < 500 ? GPIO_PIN_SET : GPIO_PIN_RESET);

    adc_tick();

    module_tick();

    spi_tick();

    usb_tick();
}
