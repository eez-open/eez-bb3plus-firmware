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

// The analog outputs: DAC1 of the MCU, without its output buffers (MX_DAC1_Init),
// and the op-amp of each output.

void dac_init(void) {
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        hw_dac_write(aout, 0);
    }
    if (HAL_DAC_Start(&hdac1, DAC_CHANNEL_1) != HAL_OK || HAL_DAC_Start(&hdac1, DAC_CHANNEL_2) != HAL_OK) {
        Error_Handler();
    }
}

void hw_dac_write(uint8_t aout, uint16_t code) {
    if (aout == 0) {
        DAC1->DHR12R1 = code;
    } else {
        DAC1->DHR12R2 = code;
    }
}
