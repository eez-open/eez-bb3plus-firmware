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

#include <math.h>

#include "module.h"
#include "hw.h"
#include "aout.h"
#include "cal.h"

// The output voltage of the code HW_DAC_CODE_MAX + 1: the reference voltage of
// the MCU (2.495 V) with the gain of the op-amp (4.165)
#define OUTPUT_FULL_SCALE 10.391f

typedef struct {
    float voltage;
    // the function generator writes the output
    bool funcgen;
    // code = voltage * scale + offset, with the calibration
    float scale;
    float offset;
} output_t;

static output_t outputs[NUM_AOUT];
static volatile bool inhibited;

static void write_output(uint8_t aout, float voltage) {
    const output_t *output = &outputs[aout];
    float code = inhibited ? 0 : voltage * output->scale + output->offset + 0.5f;
    if (code < 0) {
        code = 0;
    } else if (code > HW_DAC_CODE_MAX) {
        code = HW_DAC_CODE_MAX;
    }
    hw_dac_write(aout, (uint16_t)code);
}

void aout_update(uint8_t aout) {
    output_t *output = &outputs[aout];

    float cal_scale, cal_offset;
    cal_aout_linear(aout, &cal_scale, &cal_offset);
    float codes_per_volt = (HW_DAC_CODE_MAX + 1) / OUTPUT_FULL_SCALE;

    hw_funcgen_timer_lock();
    output->scale = cal_scale * codes_per_volt;
    output->offset = cal_offset * codes_per_volt;
    hw_funcgen_timer_unlock();

    if (!output->funcgen) {
        write_output(aout, output->voltage);
    }
}

void aout_init(void) {
    inhibited = false;
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        outputs[aout].voltage = 0;
        outputs[aout].funcgen = false;
        aout_update(aout);
    }
}

void aout_set_voltage(uint8_t aout, float voltage) {
    outputs[aout].voltage = voltage;
    if (!outputs[aout].funcgen) {
        write_output(aout, voltage);
    }
}

float aout_get_voltage(uint8_t aout) {
    return outputs[aout].voltage;
}

void aout_funcgen_begin(uint8_t aout) {
    outputs[aout].funcgen = true;
}

void aout_funcgen_end(uint8_t aout) {
    outputs[aout].funcgen = false;
    write_output(aout, outputs[aout].voltage);
}

void aout_funcgen_write(uint8_t aout, float voltage) {
    write_output(aout, voltage);
}

void aout_set_inhibited(bool on) {
    inhibited = on;
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        // the function generator writes the next sample itself
        if (on || !outputs[aout].funcgen) {
            write_output(aout, outputs[aout].voltage);
        }
    }
}
