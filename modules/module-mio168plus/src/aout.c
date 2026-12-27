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

#include <math.h>

#include "module.h"
#include "hw.h"
#include "aout.h"
#include "funcgen.h"
#include "cal.h"

// Analog outputs. The calibration (cal.c) is applied when the DAC code is
// computed from the set value.
//
// AOUT1, AOUT2: DAC7760, 12-bit, voltage or current output (one of them, as
// selected by the range), the code is linear from the range min to max.
//
// AOUT3, AOUT4: DAC7563, 12-bit, 0 .. 2.5 V (internal reference, gain 1)
// amplified around 1.25 V: Vout = 8.25 * (Vdac - 1.25), i.e. +-10.31 V.

#define DAC7563_VREF 2.5
#define DAC7563_OFFSET 1.25
#define DAC7563_GAIN 8.25

typedef struct {
    uint8_t mode;
    uint8_t voltage_range;
    uint8_t current_range;
    float voltage;
    float current;
    bool output_enabled;

    // driven by the function generator, range limits of the code and the
    // calibration of the range
    bool funcgen;
    float funcgen_min;
    float funcgen_max;
    float funcgen_cal_scale;
    float funcgen_cal_offset;
} aout_t;

static aout_t aout[AOUT_NUM_CHANNELS];

// BB3+ inhibit (aout_set_inhibited): AOUT1, AOUT2 disabled, AOUT3, AOUT4 at
// 0 V, also while the function generator drives them. The settings are kept.
static volatile bool inhibited;

static const float voltage_limits[AOUT_NUM_VOLTAGE_RANGES][2] = {
    { 0, 5.0f },
    { 0, 10.0f },
    { -5.0f, 5.0f },
    { -10.0f, 10.0f },
};

static const float current_limits[AOUT_NUM_CURRENT_RANGES][2] = {
    { 0.004f, 0.020f },
    { 0, 0.020f },
    { 0, 0.024f },
};

static const uint8_t dac7760_voltage_ranges[AOUT_NUM_VOLTAGE_RANGES] = {
    DAC7760_RANGE_0_5V,
    DAC7760_RANGE_0_10V,
    DAC7760_RANGE_PM5V,
    DAC7760_RANGE_PM10V,
};

static const uint8_t dac7760_current_ranges[AOUT_NUM_CURRENT_RANGES] = {
    DAC7760_RANGE_4_20MA,
    DAC7760_RANGE_0_20MA,
    DAC7760_RANGE_0_24MA,
};

static float clamp(float value, float min, float max) {
    return value < min ? min : value > max ? max : value;
}

static uint16_t to_code(double value, double min, double max) {
    double code = round(4095.0 * (value - min) / (max - min));
    return code < 0 ? 0 : code > 4095 ? 4095 : (uint16_t)code;
}

////////////////////////////////////////////////////////////////////////////////
// DAC7760

// a control register value that is not known: not written yet, or the
// write failed
#define DAC7760_CONTROL_UNKNOWN 0xFFFF

// last written control register
static uint16_t dac7760_control[AOUT_NUM_DAC7760_CHANNELS] = { DAC7760_CONTROL_UNKNOWN, DAC7760_CONTROL_UNKNOWN };

static uint16_t dac7760_get_control(uint8_t channel) {
    const aout_t *a = &aout[channel];
    uint16_t control = a->mode == AOUT_MODE_VOLTAGE ? dac7760_voltage_ranges[a->voltage_range] : dac7760_current_ranges[a->current_range];
    if (a->output_enabled && !inhibited) {
        control |= DAC7760_CONTROL_OUTEN;
    }
    return control;
}

static uint16_t dac7760_get_code(uint8_t channel) {
    const aout_t *a = &aout[channel];
    if (a->mode == AOUT_MODE_VOLTAGE) {
        const float *limits = voltage_limits[a->voltage_range];
        return to_code(cal_aout_value(channel, a->mode, a->voltage_range, a->voltage), limits[0], limits[1]);
    } else {
        const float *limits = current_limits[a->current_range];
        return to_code(cal_aout_value(channel, a->mode, a->current_range, a->current), limits[0], limits[1]);
    }
}

// Writes the control register (if changed) and the data register.
static bool dac7760_update(uint8_t channel) {
    uint16_t control = dac7760_get_control(channel);
    uint16_t old_control = dac7760_control[channel];

    bool ok = true;
    if (control != old_control) {
        // the range is changed with the output disabled, the output is
        // enabled after the data for the new range is written
        bool range_changed = old_control == DAC7760_CONTROL_UNKNOWN ||
            (control & DAC7760_CONTROL_RANGE_MASK) != (old_control & DAC7760_CONTROL_RANGE_MASK);
        if (range_changed && (control & DAC7760_CONTROL_OUTEN)) {
            ok &= hw_dac7760_write(channel, DAC7760_REG_CONTROL, control & ~DAC7760_CONTROL_OUTEN);
            ok &= hw_dac7760_write(channel, DAC7760_REG_DATA, (uint16_t)(dac7760_get_code(channel) << 4));
        }
        ok &= hw_dac7760_write(channel, DAC7760_REG_CONTROL, control);
        dac7760_control[channel] = ok ? control : DAC7760_CONTROL_UNKNOWN;
    }

    ok &= hw_dac7760_write(channel, DAC7760_REG_DATA, (uint16_t)(dac7760_get_code(channel) << 4));
    return ok;
}

////////////////////////////////////////////////////////////////////////////////
// DAC7563

static bool dac7563_update(uint8_t channel) {
    float voltage = inhibited ? 0.0f : aout[channel].voltage;
    double vdac = cal_aout_value(channel, AOUT_MODE_VOLTAGE, 0, voltage) / DAC7563_GAIN + DAC7563_OFFSET;
    return hw_dac7563_write(channel - AOUT_NUM_DAC7760_CHANNELS, to_code(vdac, 0, DAC7563_VREF * 4095.0 / 4096.0));
}

////////////////////////////////////////////////////////////////////////////////

static bool update(uint8_t channel) {
    if (aout[channel].funcgen) {
        // written by aout_funcgen_end
        return true;
    }
    return aout_is_dac7760(channel) ? dac7760_update(channel) : dac7563_update(channel);
}

// the settings after aout_init and aout_reset
static void set_defaults(void) {
    for (uint8_t i = 0; i < AOUT_NUM_CHANNELS; i++) {
        aout_t *a = &aout[i];
        a->mode = AOUT_MODE_VOLTAGE;
        a->voltage_range = 0;
        a->current_range = 0;
        a->voltage = 0;
        a->current = current_limits[0][0];
        a->output_enabled = !aout_is_dac7760(i);
    }
}

bool aout_init(void) {
    bool ok = true;

    set_defaults();

    for (uint8_t i = 0; i < AOUT_NUM_DAC7760_CHANNELS; i++) {
        // software reset: output off, all registers default
        ok &= hw_dac7760_write(i, DAC7760_REG_RESET, 0x0001);
        ok &= hw_dac7760_write(i, DAC7760_REG_CONFIG, 0x0000);
        dac7760_control[i] = DAC7760_CONTROL_UNKNOWN;
    }

    ok &= hw_dac7563_init();

    for (uint8_t i = 0; i < AOUT_NUM_CHANNELS; i++) {
        ok &= update(i);
    }

    return ok;
}

bool aout_reset(void) {
    set_defaults();
    bool ok = true;
    for (uint8_t i = 0; i < AOUT_NUM_CHANNELS; i++) {
        ok &= update(i);
    }
    return ok;
}

bool aout_restore(void) {
    bool ok = true;

    for (uint8_t i = 0; i < AOUT_NUM_DAC7760_CHANNELS; i++) {
        ok &= hw_dac7760_write(i, DAC7760_REG_CONFIG, 0x0000);
    }
    ok &= hw_dac7563_init();

    for (uint8_t i = 0; i < AOUT_NUM_CHANNELS; i++) {
        if (!aout[i].funcgen) {
            if (aout_is_dac7760(i)) {
                dac7760_control[i] = DAC7760_CONTROL_UNKNOWN;
            }
            ok &= update(i);
        } else if (aout_is_dac7760(i) && dac7760_control[i] != DAC7760_CONTROL_UNKNOWN) {
            // the range of the function generator, with the output disabled
            // first as in aout_funcgen_begin; the sample interrupt writes the
            // data
            uint16_t control = dac7760_control[i];
            hw_io_lock();
            bool written = hw_dac7760_write(i, DAC7760_REG_CONTROL, control & ~DAC7760_CONTROL_OUTEN) &&
                hw_dac7760_write(i, DAC7760_REG_CONTROL, control);
            dac7760_control[i] = written ? control : DAC7760_CONTROL_UNKNOWN;
            hw_io_unlock();
            ok &= written;
        }
    }

    return ok;
}

uint8_t aout_get_mode(uint8_t channel) {
    return aout[channel].mode;
}

bool aout_set_mode(uint8_t channel, uint8_t mode) {
    aout[channel].mode = mode;
    return update(channel);
}

uint8_t aout_get_voltage_range(uint8_t channel) {
    return aout[channel].voltage_range;
}

bool aout_set_voltage_range(uint8_t channel, uint8_t range) {
    aout_t *a = &aout[channel];
    a->voltage_range = range;
    a->voltage = clamp(a->voltage, voltage_limits[range][0], voltage_limits[range][1]);
    return update(channel);
}

uint8_t aout_get_current_range(uint8_t channel) {
    return aout[channel].current_range;
}

bool aout_set_current_range(uint8_t channel, uint8_t range) {
    aout_t *a = &aout[channel];
    a->current_range = range;
    a->current = clamp(a->current, current_limits[range][0], current_limits[range][1]);
    return update(channel);
}

void aout_get_voltage_range_limits(uint8_t range, float *min, float *max) {
    *min = voltage_limits[range][0];
    *max = voltage_limits[range][1];
}

void aout_get_current_range_limits(uint8_t range, float *min, float *max) {
    *min = current_limits[range][0];
    *max = current_limits[range][1];
}

void aout_get_voltage_limits(uint8_t channel, float *min, float *max) {
    if (aout_is_dac7760(channel)) {
        aout_get_voltage_range_limits(aout[channel].voltage_range, min, max);
    } else {
        *min = AOUT_DAC7563_MIN;
        *max = AOUT_DAC7563_MAX;
    }
}

void aout_get_current_limits(uint8_t channel, float *min, float *max) {
    aout_get_current_range_limits(aout[channel].current_range, min, max);
}

float aout_get_voltage(uint8_t channel) {
    return aout[channel].voltage;
}

bool aout_set_voltage(uint8_t channel, float voltage) {
    aout[channel].voltage = voltage;
    return update(channel);
}

float aout_get_current(uint8_t channel) {
    return aout[channel].current;
}

bool aout_set_current(uint8_t channel, float current) {
    aout[channel].current = current;
    return update(channel);
}

bool aout_is_output_enabled(uint8_t channel) {
    return aout[channel].output_enabled;
}

bool aout_set_output_enabled(uint8_t channel, bool enabled) {
    aout[channel].output_enabled = enabled;
    return update(channel);
}

////////////////////////////////////////////////////////////////////////////////
// Function generator

// float only, called from the sample timer interrupt (double is not done by
// the FPU)
static uint16_t to_code_f(float value, float min, float max) {
    float code = roundf(4095.0f * (value - min) / (max - min));
    return code < 0 ? 0 : code > 4095 ? 4095 : (uint16_t)code;
}

bool aout_funcgen_begin(uint8_t channel, float min, float max) {
    aout_t *a = &aout[channel];

    if (!aout_is_dac7760(channel)) {
        // DAC7563 code range in volts
        hw_io_lock();
        a->funcgen_min = (float)(-DAC7563_GAIN * DAC7563_OFFSET);
        a->funcgen_max = (float)(DAC7563_GAIN * (DAC7563_VREF * 4095.0 / 4096.0 - DAC7563_OFFSET));
        cal_aout_linear(channel, AOUT_MODE_VOLTAGE, 0, &a->funcgen_cal_scale, &a->funcgen_cal_offset);
        a->funcgen = true;
        hw_io_unlock();
        return true;
    }

    // the smallest range that covers min .. max, the largest one if none
    const float *limits;
    uint8_t range;
    uint8_t range_code;
    if (a->mode == AOUT_MODE_VOLTAGE) {
        range = AOUT_NUM_VOLTAGE_RANGES - 1;
        for (uint8_t i = 0; i < AOUT_NUM_VOLTAGE_RANGES; i++) {
            if (min >= voltage_limits[i][0] && max <= voltage_limits[i][1]) {
                range = i;
                break;
            }
        }
        limits = voltage_limits[range];
        range_code = dac7760_voltage_ranges[range];
    } else {
        range = AOUT_NUM_CURRENT_RANGES - 1;
        for (uint8_t i = 0; i < AOUT_NUM_CURRENT_RANGES; i++) {
            if (min >= current_limits[i][0] && max <= current_limits[i][1]) {
                range = i;
                break;
            }
        }
        limits = current_limits[range];
        range_code = dac7760_current_ranges[range];
    }

    float cal_scale, cal_offset;
    cal_aout_linear(channel, a->mode, range, &cal_scale, &cal_offset);

    hw_io_lock();
    a->funcgen_cal_scale = cal_scale;
    a->funcgen_cal_offset = cal_offset;
    hw_io_unlock();

    uint16_t control = inhibited ? range_code : (uint16_t)(range_code | DAC7760_CONTROL_OUTEN);
    if (a->funcgen && dac7760_control[channel] == control) {
        return true;
    }

    // the range with the output disabled, then the output on. The sample
    // interrupt is masked, it must not write the data in between.
    hw_io_lock();
    a->funcgen_min = limits[0];
    a->funcgen_max = limits[1];
    a->funcgen = true;
    bool ok = true;
    ok &= hw_dac7760_write(channel, DAC7760_REG_CONTROL, range_code);
    ok &= hw_dac7760_write(channel, DAC7760_REG_DATA, (uint16_t)(to_code_f(min, a->funcgen_min, a->funcgen_max) << 4));
    ok &= hw_dac7760_write(channel, DAC7760_REG_CONTROL, control);
    dac7760_control[channel] = ok ? control : DAC7760_CONTROL_UNKNOWN;
    hw_io_unlock();

    return ok;
}

void aout_funcgen_write(uint8_t channel, float value) {
    const aout_t *a = &aout[channel];
    if (inhibited) {
        // AOUT3, AOUT4 have no output enable
        value = 0.0f;
    }
    uint16_t code = to_code_f(value * a->funcgen_cal_scale + a->funcgen_cal_offset, a->funcgen_min, a->funcgen_max);
    if (aout_is_dac7760(channel)) {
        hw_dac7760_write(channel, DAC7760_REG_DATA, (uint16_t)(code << 4));
    } else {
        hw_dac7563_write(channel - AOUT_NUM_DAC7760_CHANNELS, code);
    }
}

bool aout_funcgen_end(uint8_t channel) {
    aout[channel].funcgen = false;
    if (aout_is_dac7760(channel)) {
        // control register is written again
        dac7760_control[channel] = DAC7760_CONTROL_UNKNOWN;
    }
    return update(channel);
}

////////////////////////////////////////////////////////////////////////////////

void aout_set_inhibited(bool on) {
    if (on == inhibited) {
        return;
    }
    inhibited = on;
    for (uint8_t i = 0; i < AOUT_NUM_CHANNELS; i++) {
        if (!aout[i].funcgen) {
            update(i);
        } else if (aout_is_dac7760(i) && dac7760_control[i] != DAC7760_CONTROL_UNKNOWN) {
            // the function generator writes only the data register (and
            // aout_funcgen_write writes 0 V to AOUT3, AOUT4 while inhibited)
            uint16_t control = on ? (uint16_t)(dac7760_control[i] & ~DAC7760_CONTROL_OUTEN) : (uint16_t)(dac7760_control[i] | DAC7760_CONTROL_OUTEN);
            hw_io_lock();
            dac7760_control[i] = hw_dac7760_write(i, DAC7760_REG_CONTROL, control) ? control : DAC7760_CONTROL_UNKNOWN;
            hw_io_unlock();
        }
    }
}
