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

#include "module.h"
#include "hw.h"
#include "afe3/ain.h"
#include "aout.h"
#include "pwm.h"
#include "funcgen.h"
#include "acan.h"
#include "cal.h"
#include "diag.h"
#include "streams.h"

#include <math.h>
#include <string.h>

#include "module_assets.h"
#include "module_scpi.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Comm protocol with BB3+: the frames and the module fields are handled by the
// shared runtime (bb3-module.c), this file provides what is specific to the
// module: the fields received from BB3+ are applied to the module
// (on_field_set) and the module state is copied to the fields (update_fields).
// The rest is SCPI: the runtime receives the commands (see "SCPI transport" in
// docs/module_protocol.md), the handlers of the module commands are in scpi.c.
// The runtime answers the status and trigger commands of BB3+ itself, with the
// callbacks below and the trigger callbacks of funcgen.c.

// The field groups of the module (generated module_fields.h): the function
// generator of each resource (DOUT1..8, then AOUT1..4, as the funcgen.c
// resources), the analog inputs, the analog outputs (AOUT3/4 don't use the
// fields of the DAC7760, on_aout_field doesn't store them) and the PWM
// channels.
_Static_assert(MODULE_FIELD_FUNCGEN_COUNT == FUNCGEN_NUM_RESOURCES, "funcgen fields");
_Static_assert(MODULE_FIELD_AIN_COUNT == AIN_NUM_CHANNELS, "ain fields");
_Static_assert(MODULE_FIELD_AOUT_COUNT == AOUT_NUM_CHANNELS, "aout fields");
_Static_assert(MODULE_FIELD_PWM_COUNT == PWM_NUM_CHANNELS, "pwm fields");

// AOUT output_range: the mode, the range and the output enabled of AOUT1/2 in
// one field (the option of the GUI dropdown and the range in the numeric
// keypad): output disabled, then the voltage ranges, then the current ranges
#define AOUT_OUTPUT_RANGE_OFF 0
#define AOUT_OUTPUT_RANGE_VOLTAGE_FIRST 1
#define AOUT_OUTPUT_RANGE_CURRENT_FIRST (AOUT_OUTPUT_RANGE_VOLTAGE_FIRST + AOUT_NUM_VOLTAGE_RANGES)
#define AOUT_NUM_OUTPUT_RANGES (AOUT_OUTPUT_RANGE_CURRENT_FIRST + AOUT_NUM_CURRENT_RANGES)

static int32_t get_aout_output_range(uint8_t aout) {
    if (!aout_is_output_enabled(aout)) {
        return AOUT_OUTPUT_RANGE_OFF;
    }
    return aout_get_mode(aout) == AOUT_MODE_VOLTAGE ?
        AOUT_OUTPUT_RANGE_VOLTAGE_FIRST + aout_get_voltage_range(aout) :
        AOUT_OUTPUT_RANGE_CURRENT_FIRST + aout_get_current_range(aout);
}

////////////////////////////////////////////////////////////////////////////////
// Fields received from BB3+ (e.g. from the module GUI pages). The rules the
// SCPI commands follow are in the logic modules (e.g. the bias interlock in
// pwm.c, the range setting in afe3/ain.c, the source mode in funcgen.c), both
// use them. The declared ranges are already applied, the limits that depend on
// the module state are here. The value stored in the field is the one the
// module took (the runtime sends it back to BB3+ if it differs from the
// received one). The fields that are only stored have no case: yt_view_rate,
// and acan.efficiency_formula, which update_fields reads.

// member: MODULE_FUNCGEN_..., the position in the element of the resource
static bool on_funcgen_field(uint8_t resource, uint16_t member, bb3_field_value_t *value) {
    const bb3_waveform_params_t *params = funcgen_get_params(resource);
    int32_t i = value->i32;

    switch (member) {
    case MODULE_FUNCGEN_TRIGGER_MODE:
        if ((i == BB3_TRIGGER_MODE_FIXED || i == BB3_TRIGGER_MODE_FUNCGEN) && i != funcgen_get_trigger_mode(resource)) {
            funcgen_set_trigger_mode(resource, (bb3_trigger_mode_t)i);
        }
        value->i32 = funcgen_get_trigger_mode(resource);
        break;
    case MODULE_FUNCGEN_WAVEFORM:
        if (i >= BB3_WAVEFORM_DC && i <= BB3_WAVEFORM_SAWTOOTH && i != params->waveform) {
            funcgen_set_waveform(resource, (bb3_waveform_shape_t)i);
        }
        value->i32 = params->waveform;
        break;
    case MODULE_FUNCGEN_FREQUENCY:
        if (value->f != params->frequency) {
            funcgen_set_frequency(resource, value->f);
        }
        value->f = params->frequency;
        break;
    case MODULE_FUNCGEN_PHASE_SHIFT:
        if (value->f != params->phase_shift) {
            funcgen_set_phase_shift(resource, value->f);
        }
        value->f = params->phase_shift;
        break;
    case MODULE_FUNCGEN_AMPLITUDE:
        if (value->f != params->amplitude) {
            funcgen_set_amplitude(resource, value->f);
        }
        value->f = params->amplitude;
        break;
    case MODULE_FUNCGEN_OFFSET:
        if (value->f != params->offset) {
            funcgen_set_offset(resource, value->f);
        }
        value->f = params->offset;
        break;
    case MODULE_FUNCGEN_DUTY:
        if (value->f != params->duty) {
            funcgen_set_duty(resource, value->f);
        }
        value->f = params->duty;
        break;
    }
    return true;
}

// member: MODULE_AIN_...
static bool on_ain_field(uint8_t ain, uint16_t member, bb3_field_value_t *value) {
    if (member == MODULE_AIN_RANGE) {
        int32_t i = value->i32;
        // also the same setting if the range is not set (a failed switch, the
        // setting reads as auto), to set it again
        if (ain_is_range_setting(ain, i) && (i != ain_get_range_setting(ain) || ain_get_range(ain) == AIN_RANGE_NOT_SET)) {
            ain_set_range_setting(ain, i);
        }
        value->i32 = ain_get_range_setting(ain);
    } else if (member == MODULE_AIN_NPLC) {
        if (fabsf(value->f - ain_get_nplc(ain)) > 1E-6f) {
            ain_set_nplc(ain, value->f);
        }
        value->f = ain_get_nplc(ain);
    }
    return true;
}

// member: MODULE_AOUT_...
static bool on_aout_field(uint8_t aout, uint16_t member, bb3_field_value_t *value) {
    // AOUT3/4 (DAC7563) have only the voltage, the setters of the other
    // members are for the DAC7760 (aout.h)
    if (!aout_is_dac7760(aout) && member != MODULE_AOUT_VOLTAGE) {
        return false;
    }

    int32_t i = value->i32;
    float min, max;

    switch (member) {
    case MODULE_AOUT_MODE:
        if (i == AOUT_MODE_CURRENT || i == AOUT_MODE_VOLTAGE) {
            funcgen_set_aout_mode(aout, (uint8_t)i);
        }
        value->i32 = aout_get_mode(aout);
        break;
    case MODULE_AOUT_VOLTAGE_RANGE:
        if (i >= 0 && i < AOUT_NUM_VOLTAGE_RANGES && i != aout_get_voltage_range(aout)) {
            aout_set_voltage_range(aout, (uint8_t)i);
        }
        value->i32 = aout_get_voltage_range(aout);
        break;
    case MODULE_AOUT_CURRENT_RANGE:
        if (i >= 0 && i < AOUT_NUM_CURRENT_RANGES && i != aout_get_current_range(aout)) {
            aout_set_current_range(aout, (uint8_t)i);
        }
        value->i32 = aout_get_current_range(aout);
        break;
    case MODULE_AOUT_VOLTAGE:
        aout_get_voltage_limits(aout, &min, &max);
        if (value->f >= min && value->f <= max && value->f != aout_get_voltage(aout)) {
            aout_set_voltage(aout, value->f);
        }
        value->f = aout_get_voltage(aout);
        break;
    case MODULE_AOUT_CURRENT:
        aout_get_current_limits(aout, &min, &max);
        if (value->f >= min && value->f <= max && value->f != aout_get_current(aout)) {
            aout_set_current(aout, value->f);
        }
        value->f = aout_get_current(aout);
        break;
    case MODULE_AOUT_OUTPUT_ENABLED:
        if (value->b != aout_is_output_enabled(aout)) {
            aout_set_output_enabled(aout, value->b);
        }
        value->b = aout_is_output_enabled(aout);
        break;
    case MODULE_AOUT_OUTPUT_RANGE:
        // as the separate fields, in their order: mode, range, output enabled
        if (i >= 0 && i < AOUT_NUM_OUTPUT_RANGES && i != get_aout_output_range(aout)) {
            bb3_field_value_t part;
            if (i != AOUT_OUTPUT_RANGE_OFF) {
                bool voltage = i < AOUT_OUTPUT_RANGE_CURRENT_FIRST;
                part.i32 = voltage ? AOUT_MODE_VOLTAGE : AOUT_MODE_CURRENT;
                on_aout_field(aout, MODULE_AOUT_MODE, &part);
                part.i32 = i - (voltage ? AOUT_OUTPUT_RANGE_VOLTAGE_FIRST : AOUT_OUTPUT_RANGE_CURRENT_FIRST);
                on_aout_field(aout, voltage ? MODULE_AOUT_VOLTAGE_RANGE : MODULE_AOUT_CURRENT_RANGE, &part);
            }
            part.b = i != AOUT_OUTPUT_RANGE_OFF;
            on_aout_field(aout, MODULE_AOUT_OUTPUT_ENABLED, &part);
        }
        value->i32 = get_aout_output_range(aout);
        break;
    }
    return true;
}

static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    // a field of a group: the element and the position of the field in it
    if (index >= MODULE_FIELD_FUNCGEN_FIRST && index <= MODULE_FIELD_FUNCGEN_LAST) {
        uint16_t offset = index - MODULE_FIELD_FUNCGEN_FIRST;
        return on_funcgen_field((uint8_t)(offset / MODULE_FUNCGEN_NUM_FIELDS), offset % MODULE_FUNCGEN_NUM_FIELDS, value);
    }

    if (index >= MODULE_FIELD_AIN_FIRST && index <= MODULE_FIELD_AIN_LAST) {
        uint16_t offset = index - MODULE_FIELD_AIN_FIRST;
        return on_ain_field((uint8_t)(offset / MODULE_AIN_NUM_FIELDS), offset % MODULE_AIN_NUM_FIELDS, value);
    }

    if (index >= MODULE_FIELD_AOUT_FIRST && index <= MODULE_FIELD_AOUT_LAST) {
        uint16_t offset = index - MODULE_FIELD_AOUT_FIRST;
        return on_aout_field((uint8_t)(offset / MODULE_AOUT_NUM_FIELDS), offset % MODULE_AOUT_NUM_FIELDS, value);
    }

    if (index >= MODULE_FIELD_PWM_FIRST && index <= MODULE_FIELD_PWM_LAST) {
        uint16_t offset = index - MODULE_FIELD_PWM_FIRST;
        uint8_t pwm = (uint8_t)(offset / MODULE_PWM_NUM_FIELDS);
        if (offset % MODULE_PWM_NUM_FIELDS == MODULE_PWM_DUTY) {
            if (value->f != pwm_get_duty(pwm)) {
                pwm_set_duty(pwm, value->f);
            }
            value->f = pwm_get_duty(pwm);
        } else {
            if (value->b != pwm_get_state(pwm)) {
                pwm_set_state(pwm, value->b);
            }
            value->b = pwm_get_state(pwm);
        }
        return true;
    }

    switch (index) {
    case MODULE_FIELD_DIN_RANGE:
        hw_ioexp1_set_output(IOEXP1_LEVEL_DIN, value->b);
        value->b = hw_ioexp1_get_output(IOEXP1_LEVEL_DIN);
        return true;
    case MODULE_FIELD_DIN_SPEED:
        hw_ioexp1_set_output(IOEXP1_SLOW_DIN, value->b);
        value->b = hw_ioexp1_get_output(IOEXP1_SLOW_DIN);
        return true;
    case MODULE_FIELD_DOUT: {
        // the field has the function generator state of the pins it drives
        // (dout_get_output_state), their fixed state is kept
        uint8_t mask = funcgen_get_dout_mask();
        uint8_t state = (uint8_t)(((uint8_t)value->i32 & ~mask) | (dout_get_fixed_state() & mask));
        if (state != dout_get_fixed_state()) {
            dout_set_fixed_state(state);
        }
        value->i32 = dout_get_output_state();
        return true;
    }
    case MODULE_FIELD_AIN_LINE_FREQUENCY:
        if ((uint32_t)value->i32 != ain_get_line_frequency()) {
            ain_set_line_frequency((uint32_t)value->i32);
        }
        value->i32 = (int32_t)ain_get_line_frequency();
        return true;
    case MODULE_FIELD_ACAN(MODULE_ACAN_ENABLED):
        if (ain_is_afe_present() && value->b != acan_is_enabled()) {
            acan_set_enabled(value->b);
        }
        value->b = acan_is_enabled();
        return true;
    case MODULE_FIELD_ACAN(MODULE_ACAN_PAIR):
        if (ain_is_afe_present() && value->i32 != acan_get_pair()) {
            acan_set_pair((uint8_t)value->i32);
        }
        value->i32 = acan_get_pair();
        return true;
    case MODULE_FIELD_PWM_FREQUENCY:
        if (value->f != pwm_get_frequency()) {
            pwm_set_frequency(value->f);
        }
        value->f = pwm_get_frequency();
        return true;
    case MODULE_FIELD_BIAS_ENABLED:
        if (value->b != pwm_is_bias_enabled()) {
            pwm_set_bias(value->b);
        }
        value->b = pwm_is_bias_enabled();
        return true;
    default:
        return true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The module state in the fields, before the runtime compares them with the
// values sent to BB3+

// Set value reported to BB3+: the value written by the function generator
// while it runs (the waveform is in the units of the source mode)
static float get_reported_set_value(uint8_t aout, uint8_t mode) {
    float value;
    uint8_t aout_mode = aout_is_dac7760(aout) ? aout_get_mode(aout) : AOUT_MODE_VOLTAGE;
    if (aout_mode == mode && funcgen_get_value(FUNCGEN_RESOURCE_AOUT1 + aout, &value)) {
        return value;
    }
    return mode == AOUT_MODE_VOLTAGE ? aout_get_voltage(aout) : aout_get_current(aout);
}

static int32_t get_cal_bits(bool enabled) {
    int32_t bits = 0;
    for (uint8_t channel = CHANNEL_AIN1; channel < CHANNEL_AOUT1 + AOUT_NUM_CHANNELS; channel++) {
        const cal_conf_t *conf = cal_get_channel_conf(channel, NULL);
        if (conf && (enabled ? conf->enabled : conf->valid)) {
            bits |= 1 << channel;
        }
    }
    return bits;
}

static void update_fields(void) {
    module_fields_t *f = &module_fields;

    // read once per window by the ADC interrupt (readings.c)
    uint8_t din;
    if (hw_din_read(&din)) {
        f->din = din;
    }
    f->din_range = hw_ioexp1_get_output(IOEXP1_LEVEL_DIN);
    f->din_speed = hw_ioexp1_get_output(IOEXP1_SLOW_DIN);
    // with the pins driven by the function generator
    f->dout = dout_get_output_state();

    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        const bb3_waveform_params_t *params = funcgen_get_params(resource);
        module_funcgen_t *func = &f->funcgen[resource];
        func->trigger_mode = funcgen_get_trigger_mode(resource);
        func->waveform = params->waveform;
        func->frequency = params->frequency;
        func->phase_shift = params->phase_shift;
        func->amplitude = params->amplitude;
        func->offset = params->offset;
        func->duty = params->duty;
        // the limits of the function generator (funcgen.c)
        float min, def;
        funcgen_get_limits(resource, FUNCGEN_PARAMETER_FREQUENCY, &min, &func->frequency_max, &def);
        funcgen_get_limits(resource, FUNCGEN_PARAMETER_AMPLITUDE, &func->amplitude_min, &func->amplitude_max, &def);
    }

    int32_t running = 0;
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (funcgen_is_running(resource)) {
            running |= 1 << resource;
        }
    }
    f->funcgen_running = running;

    for (uint8_t ain = 0; ain < AIN_NUM_CHANNELS; ain++) {
        module_ain_t *a = &f->ain[ain];
        a->value = ain_get_value(ain);
        a->range = ain_get_range_setting(ain);
        a->active_range = ain_get_range(ain);
        a->nplc = ain_get_nplc(ain);
    }

    f->ain_line_frequency = (int32_t)ain_get_line_frequency();
    int32_t overflow = 0;
    for (uint8_t ain = 0; ain < AIN_NUM_CHANNELS; ain++) {
        uint8_t range = ain_get_range(ain);
        if (range != AIN_RANGE_NOT_SET && fabsf(ain_get_value(ain)) >= ain_get_full_scale(ain, range)) {
            overflow |= 1 << ain;
        }
    }
    f->ain_overflow = overflow;
    f->afe_id = ain_get_afe_id();

    // AC analysis
    acan_results_t acan;
    if (!acan_is_enabled() || !acan_get_results(&acan)) {
        memset(&acan, 0, sizeof(acan));
    }
    f->acan.enabled = acan_is_enabled();
    f->acan.pair = acan_get_pair();
    f->acan.valid = acan.valid;
    f->acan.voltage_rms = acan.valid ? acan.voltage_rms : NAN;
    f->acan.current_rms = acan.valid ? acan.current_rms : NAN;
    f->acan.active_power = acan.valid ? acan.active_power : NAN;
    f->acan.reactive_power = acan.valid ? acan.reactive_power : NAN;
    f->acan.apparent_power = acan.valid ? acan.apparent_power : NAN;
    f->acan.power_factor = acan.valid ? acan.power_factor : NAN;
    f->acan.charge_ah = acan.valid ? acan.charge_ah : NAN;
    f->acan.energy_wh = acan.valid ? acan.energy_wh : NAN;
    f->acan.running_time = acan.valid ? acan.running_time : 0;
    float efficiency;
    f->acan.efficiency = acan_get_efficiency(module_fields.acan.efficiency_formula ? ACAN_EFFICIENCY_DCAC : ACAN_EFFICIENCY_ACDC, &efficiency) ? efficiency : NAN;

    for (uint8_t aout = 0; aout < AOUT_NUM_CHANNELS; aout++) {
        module_aout_t *a = &f->aout[aout];
        if (aout_is_dac7760(aout)) {
            a->mode = aout_get_mode(aout);
            a->voltage_range = aout_get_voltage_range(aout);
            a->current_range = aout_get_current_range(aout);
            a->current = get_reported_set_value(aout, AOUT_MODE_CURRENT);
            a->output_range = get_aout_output_range(aout);
            aout_get_current_limits(aout, &a->i_min, &a->i_max);
        } else {
            a->mode = AOUT_MODE_VOLTAGE;
        }
        // AOUT3, AOUT4 have no output enable, always on (aout_init)
        a->output_enabled = aout_is_output_enabled(aout);
        a->voltage = get_reported_set_value(aout, AOUT_MODE_VOLTAGE);
        aout_get_voltage_limits(aout, &a->u_min, &a->u_max);
    }

    f->pwm_frequency = pwm_get_frequency();
    for (uint8_t pwm = 0; pwm < PWM_NUM_CHANNELS; pwm++) {
        f->pwm[pwm].duty = pwm_get_duty(pwm);
        f->pwm[pwm].state = pwm_get_state(pwm);
    }
    f->bias_enabled = pwm_is_bias_enabled();

    f->cal_valid = get_cal_bits(false);
    f->cal_enabled = get_cal_bits(true);
    f->cal_channel = cal_is_active() ? cal_get_channel() + 1 : 0;
}

////////////////////////////////////////////////////////////////////////////////

// BB3+ inhibit: the outputs are off while inhibited, also the ones the
// function generator drives (it keeps running), and as set again after
static void on_inhibit(bool inhibited) {
    aout_set_inhibited(inhibited);
    dout_set_inhibited(inhibited);
    pwm_set_inhibited(inhibited);
}

// BB3+ needs all the outputs off (power down, over-temperature): the function
// generator stops, AOUT1, AOUT2 are disabled, AOUT3, AOUT4 set to 0 V, the
// digital outputs low, PWM and bias off
static void on_all_outputs_off(void) {
    bb3_trigger_abort();
    for (uint8_t aout = 0; aout < AOUT_NUM_CHANNELS; aout++) {
        if (aout_is_dac7760(aout)) {
            aout_set_output_enabled(aout, false);
        } else {
            aout_set_voltage(aout, 0);
        }
    }
    dout_set_fixed_state(0);
    for (uint8_t pwm = 0; pwm < PWM_NUM_CHANNELS; pwm++) {
        pwm_set_state(pwm, false);
    }
    pwm_set_bias(false);
}

// The module actions (the native actions of the project), from the module GUI
// pages.
static void on_action(uint16_t action, int32_t index) {
    switch (action) {
    // the Diagnostics page
    case MODULE_ACTION_DIAG_CHECK:
        diag_check();
        break;
    }
}

// *RST: the channels to their default settings, the outputs off (BB3+ also
// sends it after an uncaught module flow error). The line frequency and the
// calibration are not channel settings.
static void on_reset(void) {
    // the waveforms stop first, the outputs get their fixed settings
    funcgen_reset();
    if (cal_is_active()) {
        cal_stop();
    }

    aout_reset();
    dout_set_fixed_state(0);
    pwm_reset();
    // DIN low threshold, no low pass filter
    hw_ioexp1_set_outputs(hw_ioexp1_get_outputs() & ~(IOEXP1_LEVEL_DIN | IOEXP1_SLOW_DIN));

    for (uint8_t ain = 0; ain < AIN_NUM_CHANNELS; ain++) {
        ain_set_range(ain, AIN_RANGE_AUTO);
        ain_set_average_size(ain, AIN_AVERAGE_DEFAULT_SIZE);
    }
    acan_set_enabled(false);
    acan_set_pair(ACAN_PAIR_P1);
}

// in the order of the module channel indexes (module.h)
static const bb3_channel_type_t channel_types[NUM_CHANNELS] = {
    [CHANNEL_DIN] = BB3_CHANNEL_TYPE_DIGITAL_INPUT,
    [CHANNEL_DOUT] = BB3_CHANNEL_TYPE_DIGITAL_OUTPUT,
    [CHANNEL_AIN1] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 1] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 2] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 3] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AOUT1] = BB3_CHANNEL_TYPE_ANALOG_OUTPUT,
    [CHANNEL_AOUT1 + 1] = BB3_CHANNEL_TYPE_ANALOG_OUTPUT,
    [CHANNEL_AOUT1 + 2] = BB3_CHANNEL_TYPE_ANALOG_OUTPUT,
    [CHANNEL_AOUT1 + 3] = BB3_CHANNEL_TYPE_ANALOG_OUTPUT,
    [CHANNEL_PWM1] = BB3_CHANNEL_TYPE_PWM_SOURCE,
    [CHANNEL_PWM1 + 1] = BB3_CHANNEL_TYPE_PWM_SOURCE,
};
_Static_assert(CHANNEL_AOUT1 - CHANNEL_AIN1 == AIN_NUM_CHANNELS, "AIN channels");
_Static_assert(CHANNEL_PWM1 - CHANNEL_AOUT1 == AOUT_NUM_CHANNELS, "AOUT channels");
_Static_assert(NUM_CHANNELS - CHANNEL_PWM1 == PWM_NUM_CHANNELS, "PWM channels");

static BB3_FIELDS_STORAGE(module_fields_t, MODULE_NUM_FIELDS) fields_storage;
static uint8_t scpi_request_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint8_t scpi_response_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static bb3_channel_status_t status_channels[NUM_CHANNELS];
static bb3_status_event_t status_events[BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE];

static const bb3_callbacks_t callbacks = {
    .tick_ms = hw_tick_ms,
    .on_field_set = on_field_set,
    .update_fields = update_fields,
    .on_inhibit = on_inhibit,
    .on_all_outputs_off = on_all_outputs_off,
    .on_reset = on_reset,
    .on_action = on_action,
    .get_unique_id = hw_get_unique_id,
};

bool protocol_init(void) {
    const bb3_config_t config = {
        .callbacks = &callbacks,
        MODULE_PROJECT_CONFIG(fields_storage),
        // comparing all the fields takes too long for every frame
        .fields_scan_period_ms = 5,
        .channel_types = channel_types,
        .status_channels = status_channels,
        .num_channels = NUM_CHANNELS,
        .status_events = status_events,
        .status_event_queue_size = BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE,
        .scpi_request = scpi_request_buffer,
        .scpi_response = scpi_response_buffer,
    };
    if (!bb3_init(&config)) {
        return false;
    }

    streams_init();
    funcgen_init();
    return true;
}
