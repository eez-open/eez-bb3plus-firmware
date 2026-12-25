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

#include "module.h"
#include "hw.h"
#include "aout.h"
#include "cal.h"
#include "funcgen.h"

// The output voltage of the code HW_DAC_CODE_MAX + 1: the reference voltage of
// the MCU (2.495 V) with the gain of the op-amp (4.165)
#define OUTPUT_FULL_SCALE 10.391f

typedef struct {
    float voltage;
    // code = voltage * scale + offset, with the calibration
    float scale;
    float offset;
} output_t;

static output_t outputs[NUM_AOUT];
static bool inhibited;

// the outputs the function generator drives, bit 0 - AOUT1
static uint8_t funcgen_aouts;
static uint64_t funcgen_origin;

static bool is_funcgen(uint8_t aout) {
    return funcgen_aouts & (1 << aout);
}

float aout_get_code(uint8_t aout, float voltage) {
    float code = voltage * outputs[aout].scale + outputs[aout].offset;
    return code < 0 ? 0 : code > HW_DAC_CODE_MAX ? HW_DAC_CODE_MAX : code;
}

static void write_output(uint8_t aout) {
    hw_dac_write(aout, inhibited ? 0 : (uint16_t)(aout_get_code(aout, outputs[aout].voltage) + 0.5f));
}

// after a change of inhibited or of the outputs of the function generator
static void update_outputs(void) {
    hw_dac_run(inhibited ? 0 : funcgen_aouts, funcgen_origin);
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        if (inhibited || !is_funcgen(aout)) {
            write_output(aout);
        }
    }
}

void aout_update(uint8_t aout) {
    output_t *output = &outputs[aout];

    float cal_scale, cal_offset;
    cal_aout_linear(aout, &cal_scale, &cal_offset);
    float codes_per_volt = (HW_DAC_CODE_MAX + 1) / OUTPUT_FULL_SCALE;
    output->scale = cal_scale * codes_per_volt;
    output->offset = cal_offset * codes_per_volt;

    funcgen_update_aout(aout);
    if (!is_funcgen(aout)) {
        write_output(aout);
    }
}

void aout_init(void) {
    inhibited = false;
    funcgen_aouts = 0;
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        outputs[aout].voltage = 0;
        aout_update(aout);
    }
}

void aout_set_voltage(uint8_t aout, float voltage) {
    outputs[aout].voltage = voltage;
    if (!is_funcgen(aout)) {
        write_output(aout);
    }
}

float aout_get_voltage(uint8_t aout) {
    return outputs[aout].voltage;
}

void aout_run_funcgen(uint8_t aouts, uint64_t origin) {
    if (aouts || funcgen_aouts) {
        funcgen_aouts = aouts;
        funcgen_origin = origin;
        update_outputs();
    }
}

void aout_set_inhibited(bool on) {
    if (on != inhibited) {
        inhibited = on;
        update_outputs();
    }
}
