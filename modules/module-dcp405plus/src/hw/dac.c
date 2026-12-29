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
#include "../channel.h"
#include "../dac_output.h"

////////////////////////////////////////////////////////////////////////////////
// DAC on the SPI of io_spi.c: the codes of the U and I outputs

// the command bytes that write the DAC output of U and of I
#define DAC_CMD_U 0x24
#define DAC_CMD_I 0x10

// Returns false if the SPI failed: the DAC may have kept its value, the write has to be
// repeated.
static bool dac_write(uint8_t command, uint16_t value) {
    io_spi_select_dac();
    uint8_t data[3] = { command, (uint8_t)(value >> 8), (uint8_t)(value & 0xFF) };
    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_RESET);
    bool ok = io_spi_write(data, sizeof(data));
    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_SET);
    return ok;
}

// the last write of each output went through
static bool u_written = true;
static bool i_written = true;

static void dac_write_u(uint16_t value) {
    u_written = dac_write(DAC_CMD_U, value);
    global_vars.u_dac = value;
}

static void dac_write_i(uint16_t value) {
    i_written = dac_write(DAC_CMD_I, value);
    global_vars.i_dac = value;
}

////////////////////////////////////////////////////////////////////////////////
// DAC output execution (FIXED / RAMP / WAVEFORM), driven by TIM6 every
// DAC_TICK_PERIOD_SEC. The values are computed in dac_output.c, dac_tick() only
// writes them to the DAC.

// TIM6 period-elapsed callback (every DAC_TICK_PERIOD_SEC, see
// HAL_TIM_PeriodElapsedCallback).
static void dac_tick(void) {
    uint16_t new_u_dac, new_i_dac;
    dac_compute_values(&new_u_dac, &new_i_dac);

    // a failed write is repeated in the next tick
    if (new_u_dac != global_vars.u_dac || !u_written) {
        dac_write_u(new_u_dac);
    }
    if (new_i_dac != global_vars.i_dac || !i_written) {
        dac_write_i(new_i_dac);
    }
}

uint16_t hw_get_u_dac(void) {
    return global_vars.u_dac;
}

void hw_lock_dac_tick(void) {
    HAL_NVIC_DisableIRQ(TIM6_IRQn);
}

void hw_unlock_dac_tick(void) {
    HAL_NVIC_EnableIRQ(TIM6_IRQn);
}

void hw_write_i_dac_now(void) {
    hw_lock_dac_tick();
    uint16_t value = dac_get_value(CH_RESOURCE_I);
    if (value != global_vars.i_dac || !i_written) {
        dac_write_i(value);
    }
    hw_unlock_dac_tick();
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim) {
    if (htim->Instance == TIM6) {
        dac_tick();
    }
}

// At every power-up of the isolated side (analog.c), while the DAC tick runs:
// the DAC starts at 0 and the tick writes the values of dac_output.c.
void dac_init(void) {
    hw_lock_dac_tick();
    dac_write_i(0);
    dac_write_u(0);
    hw_unlock_dac_tick();
}

// The DACs start as FIXED 0 in dac_output.c, matching global_vars.u_dac and
// i_dac (0, as dac_init sets them), so the tick writes nothing until the
// channel sets a value. Started before the isolated side has power (the
// writes then go nowhere, dac_init and the tick write them again).
void dac_start(void) {
    HAL_TIM_Base_Start_IT(&htim6);
}
