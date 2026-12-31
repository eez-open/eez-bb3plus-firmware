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

#include "channel.h"
#include "hw.h"
#include "dac_output.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "module_fields.h"

////////////////////////////////////////////////////////////////////////////////
// Parameters: the DCP405+ ratings and defaults, see channel.h

const channel_params_t channel_params = {
    .U_MIN = 0.0f, .U_DEF = 0.0f, .U_MAX = 40.0f,
    .U_MIN_STEP = 0.01f, .U_DEF_STEP = 0.1f, .U_MAX_STEP = 5.0f,

    .I_MIN = 0.0f, .I_DEF = 0.0f, .I_MAX = 5.0f,
    .I_MIN_STEP = 0.01f, .I_DEF_STEP = 0.01f, .I_MAX_STEP = 1.0f,

    .I_LOW_RANGE_MAX = 0.05f,

    .U_CAL_POINTS = { 0.3f, 38.0f },
    .U_CAL_I_SET = 0.1f,

    .I_CAL_POINTS = { 0.05f, 4.8f },
    .I_CAL_U_SET = 30.0f,

    .I_LOW_RANGE_CAL_POINTS = { 0.0005f, 0.048f },
    .I_LOW_RANGE_CAL_U_SET = 30.0f,

    .OVP_DEFAULT_STATE = true,
    .OVP_MIN_DELAY = 0.0f, .OVP_DEFAULT_DELAY = 0.02f, .OVP_MAX_DELAY = 10.0f,

    .OCP_DEFAULT_STATE = false,
    .OCP_MIN_DELAY = 0.0f, .OCP_DEFAULT_DELAY = 0.02f, .OCP_MAX_DELAY = 10.0f,

    .OPP_DEFAULT_STATE = false,
    .OPP_MIN_DELAY = 1.0f, .OPP_DEFAULT_DELAY = 10.0f, .OPP_MAX_DELAY = 300.0f,
    .OPP_MIN_LEVEL = 0.0f, .OPP_DEFAULT_LEVEL = 155.0f,

    .PTOT = 155.0f,

    .U_RESOLUTION = 0.005f, .U_RESOLUTION_DURING_CALIBRATION = 0.0001f,
    .I_RESOLUTION = 0.0005f, .I_RESOLUTION_DURING_CALIBRATION = 0.00001f,
    .I_LOW_RESOLUTION = 0.000005f, .I_LOW_RESOLUTION_DURING_CALIBRATION = 0.0000001f,
    .P_RESOLUTION = 0.001f,

    .VOLTAGE_GND_OFFSET = 0.8267f,
    .CURRENT_GND_OFFSET = CH_I_GND_OFFSET,

    .CALIBRATION_DATA_TOLERANCE_PERCENT = 15.0f,

    .OCP_TRIP_LEVEL_PERCENT = 99.9f,
    .OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE = 0.0005f,
    .OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE = 0.000005f,
};

channel_t channel_state;

// measurement window, the ADC readings are averaged over it
#define MON_INTERVAL_MS 1

// the current set when the output is off, to prevent both CC and CV LEDs on
#define CURRENT_WHEN_CHANNEL_IS_OFF 0.002f

// HW OVP is activated only above this set voltage
#define HW_OVP_VOLTAGE_THRESHOLD 1.0f

// The output enable as in BB3 (channel.cpp executeOutputEnable): the sync
// pulse latches it with the DACs at the off values, OE_RAMP_DELAY_US after the
// pulse the DACs ramp to the set values in OE_RAMP_DURATION_US. With a step to
// the set value the output overshoots (5.63 V for 5 V without a load), above
// the HW OVP level. HW OVP is activated OE_RAMP_SETTLE_US after the ramp: the
// ramp has a step per DAC tick (200 us), the comparator fired during it.
#define OE_RAMP_DELAY_US 3000
#define OE_RAMP_DURATION_US 2000
#define OE_RAMP_SETTLE_US 2000

// Remote programming: how long before the output enable the DAC of the
// programmed value goes back to the off value (release_rprog_dac), else the
// output overshoots. It is the time of the DAC tick (200 us), of the filter of
// the set voltage (2.2 kohm and 100 nF, 1.2 ms down to 10 mV) and of the
// control loop, with a margin.
#define RPROG_DAC_RELEASE_US 3000

// The U ramp of a STEP starts from 0 also when the output is on: the voltage on the
// output capacitance is then above the DAC and the HW OVP comparator would fire. HW OVP
// is deactivated before it, and activated this long after the ramp, as after the ramp of
// the output enable.
#define STEP_RAMP_SETTLE_US 2000

// after the set voltage is lowered, HW OVP is deactivated (and SW OVP doesn't
// trip) while the output discharges. The HW OVP comparator fires when it is
// activated sooner than ~20 ms after the step, although the output has settled
// below its level (5 V -> 3 V without a load: trips with 2, 5 and 10 ms, none
// with 20 and 50 ms).
#define FALLING_EDGE_OVP_PERCENTAGE 2.0f
#define FALLING_EDGE_HW_OVP_DELAY_MS 20

// The HW OVP comparator's output can pulse when it wakes up (OVP_EN on): the
// IOEXP latched such pulses ~70 us after the activation, the output enable
// stayed on. A fault seen within this time after the activation is ignored.
#define HW_OVP_WAKE_UP_IGNORE_US 500
#define FALLING_EDGE_SW_OVP_DELAY_MS 5

// A waveform that falls more than FALLING_EDGE_OVP_PERCENTAGE in a DAC tick, e.g. the edge of
// a pulse or of a sawtooth: the output can't follow it (the down programmer discharges the
// output capacitor), it is above the HW OVP level. HW OVP is deactivated before such a fall
// and activated FALLING_EDGE_HW_OVP_DELAY_MS after it. It is also deactivated while the
// waveform is below the threshold, and activated WAVEFORM_RISE_SETTLE_MS after it, because the
// output overshoots when it rises from there.
//
// Two modules in parallel have one output, but their DAC ticks are not at the same time: when
// one of them has a rising edge first, the output is above the HW OVP level of the other one.
// There HW OVP is also deactivated before a fast rise, until WAVEFORM_RISE_SETTLE_MS after it.
//
// The DAC tick is an interrupt and HW OVP is switched in the main loop, so the main loop checks
// the waveform this long ahead. It is more than one pass of the main loop takes.
#define WAVEFORM_LOOK_AHEAD_MS 10
#define WAVEFORM_RISE_SETTLE_MS 2
#define MS_TO_DAC_TICKS(ms) ((uint32_t)((ms) / 1000.0f / DAC_TICK_PERIOD_SEC + 0.5f))

// Two modules in parallel: HW OVP is deactivated before a rise of the common output
// (coupling_is_u_rise_ahead) and activated this long after the module has set its DAC.
#define PAIR_RISE_SETTLE_US 2000

// The protections are checked once per measurement window, this is subtracted
// from the OVP and OCP delays to correct the error (BB3 PROT_DELAY_CORRECTION).
// The simulator adds 2 ms instead, the value BB3 has for its simulator
// (conf_advanced.h in modular-psu-firmware doesn't say why).
#ifndef BB3_MODULE_SIMULATOR
#define PROT_DELAY_CORRECTION 0.002f
#else
#define PROT_DELAY_CORRECTION -0.002f
#endif

////////////////////////////////////////////////////////////////////////////////

// prec is a decimal fraction (0.005, 0.000005, ...): divided by its integral
// reciprocal, the result is the float nearest to the multiple; n * prec is
// often a float step off (10000 * 0.000005f is below 0.05f, a max of the
// 50 mA range that rejects 50 mA)
static float round_prec(float value, float prec) {
    float r = roundf(1.0f / prec);
    return roundf(value * r) / r;
}

float channel_remap(float x, float x1, float y1, float x2, float y2) {
    return y1 + (x - x1) * (y2 - y1) / (x2 - x1);
}

// the DAC code of the value on the DAC scale 0 .. max, clamped
static uint16_t to_dac(float value, float max) {
    return channel_dac_clamp(channel_remap(value, 0.0f, 0.0f, max, CH_DAC_MAX));
}

////////////////////////////////////////////////////////////////////////////////
// Resolution

float channel_get_voltage_resolution(void) {
    return cal_is_active() ? channel_params.U_RESOLUTION_DURING_CALIBRATION : channel_params.U_RESOLUTION;
}

static bool is_micro_amper_allowed(void) {
    return channel_state.current_range_selection_mode != CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH;
}

float channel_get_current_resolution(float value) {
    bool calibrating = cal_is_active();
    float prec = calibrating ? channel_params.I_RESOLUTION_DURING_CALIBRATION : channel_params.I_RESOLUTION;
    if (!isnan(value) && value <= channel_params.I_LOW_RANGE_MAX && is_micro_amper_allowed()) {
        prec = calibrating ? channel_params.I_LOW_RESOLUTION_DURING_CALIBRATION : channel_params.I_LOW_RESOLUTION;
    }
    return prec;
}

float channel_get_current_resolution_of_range(void) {
    bool calibrating = cal_is_active();
    if (channel_state.current_range == CH_CURRENT_RANGE_LOW) {
        return calibrating ? channel_params.I_LOW_RESOLUTION_DURING_CALIBRATION : channel_params.I_LOW_RESOLUTION;
    }
    return calibrating ? channel_params.I_RESOLUTION_DURING_CALIBRATION : channel_params.I_RESOLUTION;
}

float channel_round_voltage(float value) {
    return round_prec(value, channel_get_voltage_resolution());
}

float channel_round_current(float value) {
    return round_prec(value, channel_get_current_resolution(value));
}

float channel_round_power(float value) {
    return round_prec(value, channel_params.P_RESOLUTION);
}

////////////////////////////////////////////////////////////////////////////////
// Current range

// the hardware output is on: enabled and not inhibited
static bool is_hw_output_on(void) {
    return channel_state.output_enabled && !channel_state.inhibited;
}

float channel_i_dac_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_DAC_FULL_SCALE / CH_I_LOW_RANGE_DIVIDER : CH_I_DAC_FULL_SCALE;
}

float channel_i_mon_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_MON_FULL_SCALE / CH_I_LOW_RANGE_DIVIDER : CH_I_MON_FULL_SCALE;
}

static float range_gnd_offset(uint8_t range) {
#ifndef BB3_MODULE_SIMULATOR
    return range == CH_CURRENT_RANGE_LOW ? channel_params.CURRENT_GND_OFFSET / CH_I_LOW_RANGE_DIVIDER : channel_params.CURRENT_GND_OFFSET;
#else
    (void)range;
    return 0.0f;
#endif
}

static float voltage_gnd_offset(void) {
#ifndef BB3_MODULE_SIMULATOR
    return channel_params.VOLTAGE_GND_OFFSET;
#else
    return 0.0f;
#endif
}

// The current ranges set on the hardware, the newest last, each with the
// first ADC reading taken with it: the raw readings of the field sample
// streams are converted (channel_get_mon_transform) a few ms after they are taken.
#define RANGE_HISTORY_SIZE 4

static struct {
    uint32_t seq;
    uint8_t range;
} range_history[RANGE_HISTORY_SIZE];
static uint8_t range_history_count;

// The current range switch on the hardware: CURR_HI (5 A range) or CURR_LO
// (50 mA range) while the output is on, both off while it is off. Both are
// off from the boot (ioexp_init).
static bool hw_range_on;
static uint8_t hw_range = CH_CURRENT_RANGE_HIGH;

// the sync pulse that latches the output off (do_output_enable), both range
// switches are off after it (range_off_tick)
static bb3_sync_action_t range_off_sync;

// current range of the readings: of the switch that is on, the high range
// with both off
static uint8_t mon_range(void) {
    return hw_range_on ? hw_range : CH_CURRENT_RANGE_HIGH;
}

static void add_range_history(void) {
    uint8_t range = mon_range();
    if (range_history_count > 0 && range_history[range_history_count - 1].range == range) {
        return;
    }
    if (range_history_count == RANGE_HISTORY_SIZE) {
        memmove(range_history, range_history + 1, (RANGE_HISTORY_SIZE - 1) * sizeof(range_history[0]));
        range_history_count--;
    }
    range_history[range_history_count].seq = hw_mon_readings_taken();
    range_history[range_history_count].range = range;
    range_history_count++;
}

// Drops the ranges no reading kept has: the ones before the newest range set
// before the oldest reading kept. So range_at compares a reading only with the
// ranges set after the oldest reading kept, whatever the time since the last
// range change (the reading numbers wrap around). channel_tick calls it.
static void prune_range_history(void) {
    uint32_t taken = hw_mon_readings_taken();
    uint32_t kept = taken - hw_mon_oldest_reading();
    int i = range_history_count - 1;
    while (i > 0 && taken - range_history[i].seq <= kept) {
        i--;
    }
    if (i > 0) {
        memmove(range_history, range_history + i, (range_history_count - i) * sizeof(range_history[0]));
        range_history_count -= (uint8_t)i;
    }
}

// The same I DAC code is 100 times more current in the 5 A range than in the
// 50 mA range, and the DAC takes a new code only at the next DAC tick (up to
// DAC_TICK_PERIOD_SEC later). The new code is written at once: before the
// switch to the 5 A range, after the switch to the 50 mA range, so the current
// is never above the old and the new one. From both off no current flows:
// the switch is on before the sync pulse latches the output enable.
static void set_hw_current_range(uint8_t range) {
    bool to_high = hw_range_on && range == CH_CURRENT_RANGE_HIGH && hw_range == CH_CURRENT_RANGE_LOW;
    bool to_low = hw_range_on && range == CH_CURRENT_RANGE_LOW && hw_range == CH_CURRENT_RANGE_HIGH;
    hw_range_on = true;
    hw_range = range;

    if (to_high) {
        hw_write_i_dac_now();
    }
    hw_set_current_range(range);
    if (to_low) {
        hw_write_i_dac_now();
    }

    add_range_history();
}

// After the sync pulse that latched the output off. channel_tick calls it also in
// a fault (the output is off then).
static void range_off_tick(void) {
    if (bb3_sync_action_take(&range_off_sync) && !is_hw_output_on()) {
        hw_range_on = false;
        hw_set_current_range_off();
        add_range_history();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The down programmer (SET_DP) is on, also with the output off: it discharges
// the output and a capacitive load. It is off on the follower in parallel
// (it would sink the current of the leader, channel_set_dp_coupling_off) and while
// an external source holds a voltage on the output that is off: a voltage
// still above DP_EXT_VOLTAGE_LEVEL after DP_EXT_VOLTAGE_DELAY_MS doesn't come
// from the output capacitor, and the down programmer would sink its maximum
// current from the source. It is on again when the output is turned on, or
// when the voltage falls below DP_EXT_VOLTAGE_GONE_LEVEL (the source is
// removed). With both range switches off the down programmer discharges the
// output only through their body diodes, down to about a diode drop, so the
// levels are above that.
#define DP_EXT_VOLTAGE_LEVEL 1.0f
#define DP_EXT_VOLTAGE_GONE_LEVEL 0.5f
#define DP_EXT_VOLTAGE_DELAY_MS 3000

static bool dp_coupling_off;
static bool dp_ext_voltage_off;
// when the voltage went above DP_EXT_VOLTAGE_LEVEL, 0 while it is below
static uint32_t dp_ext_voltage_since_ms;

static void apply_dp_enable(void) {
    hw_set_dp_enable(!dp_coupling_off && !dp_ext_voltage_off);
}

void channel_set_dp_coupling_off(bool off) {
    dp_coupling_off = off;
    apply_dp_enable();
}

// at the output enable
static void dp_on_output_enable(void) {
    dp_ext_voltage_since_ms = 0;
    if (dp_ext_voltage_off) {
        dp_ext_voltage_off = false;
        apply_dp_enable();
    }
}

// after measure()
static void dp_tick(void) {
    if (is_hw_output_on() || dp_coupling_off || !channel_state.u_mon.measured) {
        dp_ext_voltage_since_ms = 0;
        return;
    }

    float u = channel_state.u_mon.avg;
    if (dp_ext_voltage_off) {
        if (u < DP_EXT_VOLTAGE_GONE_LEVEL) {
            dp_ext_voltage_off = false;
            apply_dp_enable();
        }
        return;
    }

    if (!(u > DP_EXT_VOLTAGE_LEVEL)) {
        dp_ext_voltage_since_ms = 0;
        return;
    }
    uint32_t now = hw_tick_ms();
    if (dp_ext_voltage_since_ms == 0) {
        dp_ext_voltage_since_ms = now ? now : 1;
    } else if (now - dp_ext_voltage_since_ms >= DP_EXT_VOLTAGE_DELAY_MS) {
        dp_ext_voltage_since_ms = 0;
        dp_ext_voltage_off = true;
        apply_dp_enable();
        channel_push_event(BB3_EVENT_TYPE_WARNING, "Down prog. off: ext. voltage");
    }
}

// Current range of the ADC reading seq, a reading taken and kept, and the
// first reading with the next range (*end_seq), if any (*has_end). The readings
// are compared by the readings taken since them: all the ranges but the first
// one are newer than the oldest reading kept (prune_range_history).
static uint8_t range_at(uint32_t seq, uint32_t *end_seq, bool *has_end) {
    *has_end = false;
    if (range_history_count == 0) {
        return CH_CURRENT_RANGE_HIGH;
    }
    uint32_t taken = hw_mon_readings_taken();
    uint32_t age = taken - seq;
    int i = range_history_count - 1;
    while (i > 0 && age > taken - range_history[i].seq) {
        i--;
    }
    if (i + 1 < range_history_count) {
        *end_seq = range_history[i + 1].seq;
        *has_end = true;
    }
    return range_history[i].range;
}

////////////////////////////////////////////////////////////////////////////////
// Calibration

bool channel_is_voltage_calibration_exists(void) {
    return channel_state.cal_conf.values[CH_CAL_VALUE_U].num_points > 1;
}

bool channel_is_current_calibration_exists(uint8_t range) {
    return channel_state.cal_conf.values[range == CH_CURRENT_RANGE_LOW ? CH_CAL_VALUE_I_LOW : CH_CAL_VALUE_I_HIGH].num_points > 1;
}

bool channel_is_calibration_exists(void) {
    return channel_is_voltage_calibration_exists() ||
        channel_is_current_calibration_exists(CH_CURRENT_RANGE_HIGH) ||
        channel_is_current_calibration_exists(CH_CURRENT_RANGE_LOW);
}

static bool is_voltage_calibration_enabled(void) {
    return channel_state.cal_enabled && channel_is_voltage_calibration_exists();
}

static bool is_current_calibration_enabled(uint8_t range) {
    return channel_state.cal_enabled && channel_is_current_calibration_exists(range);
}

static const channel_cal_value_t *current_cal_value(uint8_t range) {
    return &channel_state.cal_conf.values[range == CH_CURRENT_RANGE_LOW ? CH_CAL_VALUE_I_LOW : CH_CAL_VALUE_I_HIGH];
}

// set value to the value on the DAC scale
static float get_calibrated_voltage(float value) {
    if (is_voltage_calibration_enabled()) {
        value = cal_remap_value(value, &channel_state.cal_conf.values[CH_CAL_VALUE_U]);
    }
    return value + voltage_gnd_offset();
}

static float get_calibrated_current(float value, uint8_t range) {
    if (is_current_calibration_enabled(range)) {
        value = cal_remap_value(value, current_cal_value(range));
    }
    return value + range_gnd_offset(range);
}

// Same as measure() does with the averaged readings.
bool channel_get_mon_transform(uint8_t resource, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end) {
    const channel_cal_value_t *cal = NULL;
    if (resource == CH_RESOURCE_U) {
        *has_end = false;
        *scale = CH_U_MON_FULL_SCALE / CH_MON_RAW_MAX;
        *offset = -voltage_gnd_offset();
        if (is_voltage_calibration_enabled()) {
            cal = &channel_state.cal_conf.values[CH_CAL_VALUE_U];
        }
    } else {
        uint8_t range = range_at(seq, end_seq, has_end);
        *scale = channel_i_mon_full_scale(range) / CH_MON_RAW_MAX;
        *offset = -range_gnd_offset(range);
        if (is_current_calibration_enabled(range)) {
            cal = current_cal_value(range);
        }
    }

    if (cal) {
        // cal_remap_adc: the line through the first and the last point
        const channel_cal_point_t *p1 = &cal->points[0];
        const channel_cal_point_t *p2 = &cal->points[cal->num_points - 1];
        if (p1->adc != p2->adc) {
            float s = (p2->value - p1->value) / (p2->adc - p1->adc);
            *offset = p1->value + (*offset - p1->adc) * s;
            *scale *= s;
        }
    }

    coupling_mon_transform(resource, offset, scale);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Output

// the share of the module's own hardware of a coupled value (coupling.c)
float channel_voltage_to_dac(float value) {
    return channel_remap(get_calibrated_voltage(coupling_share_u(value)), 0.0f, 0.0f, CH_U_DAC_FULL_SCALE, CH_DAC_MAX);
}

float channel_current_to_dac(float value, uint8_t range) {
    return channel_remap(get_calibrated_current(coupling_share_i(value), range), 0.0f, 0.0f, channel_i_dac_full_scale(range), CH_DAC_MAX);
}

uint16_t channel_dac_clamp(float dac) {
    // also NAN to 0
    if (!(dac > 0.0f)) {
        return 0;
    }
    if (dac >= CH_DAC_MAX) {
        return (uint16_t)CH_DAC_MAX;
    }
    return (uint16_t)(dac + 0.5f);
}

// the DAC codes of the set values (of the module's share)
static uint16_t u_set_dac(void) {
    return to_dac(get_calibrated_voltage(coupling_set_share_u(channel_state.u_set)), CH_U_DAC_FULL_SCALE);
}

bool channel_is_u_dac_below_set(void) {
    return hw_get_u_dac() < u_set_dac();
}

static uint16_t i_set_dac(void) {
    return to_dac(get_calibrated_current(coupling_set_share_i(channel_state.i_set), channel_state.current_range), channel_i_dac_full_scale(channel_state.current_range));
}

// the I DAC code while the output is off
static uint16_t i_off_dac(void) {
    return to_dac(get_calibrated_current(CURRENT_WHEN_CHANNEL_IS_OFF, CH_CURRENT_RANGE_HIGH), CH_I_DAC_FULL_SCALE);
}

// the DACs while the output is off: the U DAC is 0, but the DAC of the value
// programmed remotely can be held at the set value (rprog_dac_tick)
static void set_output_off_dacs(void) {
    bool u_held = channel_state.rprog_dac_held && channel_state.rprog == CH_RPROG_VOLTAGE;
    bool i_held = channel_state.rprog_dac_held && channel_state.rprog == CH_RPROG_CURRENT;
    hw_set_u_dac(u_held ? u_set_dac() : 0);
    hw_set_i_dac(i_held ? i_set_dac() : i_off_dac());
}

void channel_write_dacs(void) {
    if (channel_state.output_enabled && !channel_state.inhibited) {
        // the off values until the ramp after the output enable starts
        if (!channel_state.transient_dac[CH_RESOURCE_U]) {
            hw_set_u_dac(channel_state.oe_ramp_pending ? 0 : u_set_dac());
        }
        if (!channel_state.transient_dac[CH_RESOURCE_I]) {
            hw_set_i_dac(channel_state.oe_ramp_pending ? i_off_dac() : i_set_dac());
        }
        set_hw_current_range(channel_state.current_range);
    } else {
        set_output_off_dacs();
    }
}

// Remote programming with the output off. The hardware switches the control
// loop to the input, and lights the LED of the switch, only while the DAC value is
// above the input. With the off values of the DACs the LED would come on only
// with the output, so the DAC of the programmed value is held at the set value.
// Not before the sync pulse latched the output off (both range switches are off
// then) and the output is discharged: the U DAC at 0 turns the output off at once,
// also when a protection trips, and holds it down.
static void rprog_dac_tick(void) {
    if (channel_state.rprog_dac_held || channel_state.rprog == CH_RPROG_OFF || is_hw_output_on() || hw_range_on) {
        return;
    }
    // the output can stay at about a diode drop, see DP_EXT_VOLTAGE_LEVEL
    if (!channel_state.u_mon.measured || !(channel_state.u_mon.avg < DP_EXT_VOLTAGE_LEVEL)) {
        return;
    }
    channel_state.rprog_dac_held = true;
    channel_write_dacs();
}

// Before the output enable and when the remote programming is turned off: the
// DACs at the off values, long enough for the control loop to follow. The wait
// is in the main loop: SYNC_ACK goes to BB3+ after it, so the output still turns
// on at the same sync pulse as the ones of the other modules.
static void release_rprog_dac(void) {
    if (!channel_state.rprog_dac_held) {
        return;
    }
    channel_state.rprog_dac_held = false;
    set_output_off_dacs();
    uint32_t start_us = hw_tick_us();
    while (hw_tick_us() - start_us < RPROG_DAC_RELEASE_US) {
    }
}

// the sync pulse that latches the output enable (do_output_enable)
static bb3_sync_action_t oe_ramp_sync;

// After the output enable: OE_RAMP_DELAY_US after the sync pulse the DACs ramp
// from 0 to the set values, except the ones a transient drives. A set value
// changed during the ramp is written at once (channel_write_dacs).
static void oe_ramp_tick(void) {
    if (channel_state.oe_ramp_settling) {
        if (hw_tick_us() - channel_state.oe_ramp_sync_us >= OE_RAMP_DELAY_US + OE_RAMP_DURATION_US + OE_RAMP_SETTLE_US) {
            channel_state.oe_ramp_settling = false;
        }
        return;
    }
    if (!channel_state.oe_ramp_pending) {
        return;
    }
    if (!channel_state.oe_ramp_synced) {
        if (!bb3_sync_action_take(&oe_ramp_sync)) {
            return;
        }
        channel_state.oe_ramp_synced = true;
        channel_state.oe_ramp_sync_us = hw_tick_us();
    }
    if (hw_tick_us() - channel_state.oe_ramp_sync_us < OE_RAMP_DELAY_US) {
        return;
    }
    channel_state.oe_ramp_pending = false;
    channel_state.oe_ramp_settling = true;
    if (!channel_state.transient_dac[CH_RESOURCE_U]) {
        hw_set_dac_ramp(CH_RESOURCE_U, 0.0f, OE_RAMP_DURATION_US / 1e6f, u_set_dac());
    }
    if (!channel_state.transient_dac[CH_RESOURCE_I]) {
        hw_set_dac_ramp(CH_RESOURCE_I, 0.0f, OE_RAMP_DURATION_US / 1e6f, i_set_dac());
    }
}

void channel_apply_dacs(void) {
    // the leader of a coupling changes its share at the sync pulse, together
    // with the follower
    if (channel_state.output_enabled && !channel_state.inhibited && coupling_defer_dacs()) {
        return;
    }
    channel_write_dacs();
}

static bool is_hw_ovp_enabled(void) {
    return channel_state.ovp.state && channel_state.ovp_type == CH_OVP_TYPE_HW && channel_state.rprog != CH_RPROG_VOLTAGE;
}

static bool is_over_hw_ovp_threshold(void) {
    return coupling_share_u(channel_state.u_set) > HW_OVP_VOLTAGE_THRESHOLD;
}

// The HW OVP comparator trips when U_MON is above U_SET as the DAC outputs it
// (U_MON * 10k/10.33k > U_SET). While the U DAC is 0 (the output is off, and
// after the output enable until the ramp starts), U_MON is at the GND offset,
// above U_SET: HW OVP is activated only after the DAC outputs a value above
// the threshold (as BB3 did with the DAC ramp value, without the
// calibration).
static bool is_dac_code_over_hw_ovp_threshold(uint16_t code) {
    return code * (CH_U_DAC_FULL_SCALE / CH_DAC_MAX) > HW_OVP_VOLTAGE_THRESHOLD + voltage_gnd_offset();
}

static void set_hw_ovp_active(bool active) {
    if (active != channel_state.hw_ovp_active) {
        channel_state.hw_ovp_active = active;
        hw_set_ovp_enable(active);
        if (active) {
            channel_state.hw_ovp_active_us = hw_tick_us();
        }
    }
}

// The set voltage is lowered: HW OVP is deactivated (and SW OVP doesn't trip) while the
// output discharges, until hw_ovp_tick sees that it did.
static void start_falling_edge(void) {
    channel_state.falling_edge = true;
    channel_state.falling_edge_prev_u_mon = channel_state.u_mon.last;
    bool hw_ovp = is_hw_ovp_enabled() && is_over_hw_ovp_threshold();
    channel_state.falling_edge_timeout_ms = hw_tick_ms() + (hw_ovp ? FALLING_EDGE_HW_OVP_DELAY_MS : FALLING_EDGE_SW_OVP_DELAY_MS);
    set_hw_ovp_active(false);
}

void channel_start_step_ramp(void) {
    set_hw_ovp_active(false);
    channel_state.step_ramp_running = true;
    channel_state.step_ramp_settling = false;
    channel_state.transient_dac[CH_RESOURCE_U] = true;
    hw_set_u_dac(0);
}

void channel_end_step_ramp(void) {
    channel_state.transient_dac[CH_RESOURCE_U] = false;
    if (channel_state.step_ramp_running) {
        channel_state.step_ramp_running = false;
        channel_state.step_ramp_settling = true;
        channel_state.step_ramp_end_us = hw_tick_us();
    }
}

void channel_start_waveform(void) {
    // the waveform can start below the voltage the output has now
    set_hw_ovp_active(false);
    channel_state.falling_edge = false;
    channel_state.waveform_running = true;
    channel_state.waveform_next_tick = hw_get_dac_waveform_tick();
    channel_state.waveform_last_code = 0;
    channel_state.waveform_hold = true;
    channel_state.waveform_hold_end = channel_state.waveform_next_tick + MS_TO_DAC_TICKS(FALLING_EDGE_HW_OVP_DELAY_MS);
}

void channel_end_waveform(void) {
    if (channel_state.waveform_running) {
        channel_state.waveform_running = false;
        if (channel_state.output_enabled) {
            // the set voltage can be below the waveform
            start_falling_edge();
        }
    }
}

static void hold_waveform(uint32_t end) {
    if (!channel_state.waveform_hold || (int32_t)(end - channel_state.waveform_hold_end) > 0) {
        channel_state.waveform_hold_end = end;
    }
    channel_state.waveform_hold = true;
}

// HW OVP has to be off for the waveform the U DAC outputs, see WAVEFORM_LOOK_AHEAD_MS.
static bool is_waveform_hold(void) {
    if (!channel_state.waveform_running) {
        return false;
    }

    const uint32_t fall_ticks = MS_TO_DAC_TICKS(FALLING_EDGE_HW_OVP_DELAY_MS);
    uint32_t tick = hw_get_dac_waveform_tick();
    if ((int32_t)(tick - channel_state.waveform_next_tick) > (int32_t)fall_ticks) {
        // not called for a while, e.g. the output was off: a fall before these ticks is over
        channel_state.waveform_next_tick = tick - fall_ticks;
        channel_state.waveform_last_code = 0;
    }

    uint32_t end = tick + MS_TO_DAC_TICKS(WAVEFORM_LOOK_AHEAD_MS);
    for (; (int32_t)(end - channel_state.waveform_next_tick) > 0; channel_state.waveform_next_tick++) {
        uint16_t code;
        if (!hw_get_dac_waveform_code(CH_RESOURCE_U, channel_state.waveform_next_tick, &code)) {
            return true;
        }
        const float factor = 1.0f + FALLING_EDGE_OVP_PERCENTAGE / 100.0f;
        bool falls = code * factor < channel_state.waveform_last_code;
        bool rises = channel_state.waveform_last_code * factor < code;
        if (falls) {
            hold_waveform(channel_state.waveform_next_tick + fall_ticks);
        } else if (!is_dac_code_over_hw_ovp_threshold(code) || (rises && coupling_is_parallel())) {
            hold_waveform(channel_state.waveform_next_tick + MS_TO_DAC_TICKS(WAVEFORM_RISE_SETTLE_MS));
        }
        channel_state.waveform_last_code = code;
    }

    if (channel_state.waveform_hold && (int32_t)(tick - channel_state.waveform_hold_end) >= 0) {
        // a large capacitor in the load needs more time
        float u;
        channel_state.waveform_hold =
            !hw_get_dac_waveform_value(CH_RESOURCE_U, &channel_state.funcgen[CH_RESOURCE_U], &u) ||
            channel_state.u_mon.last > coupling_share_u(u) * (1.0f + FALLING_EDGE_OVP_PERCENTAGE / 100.0f);
    }
    return channel_state.waveform_hold;
}

static void reset_mon(channel_mon_t *mon) {
    memset(mon, 0, sizeof(*mon));
}

static void set_cv_mode(bool cv) {
    if (cv != channel_state.cv_mode) {
        channel_state.cv_mode = cv;
        bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CV, cv);
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_CURR, cv);
    }
}

static void set_cc_mode(bool cc) {
    if (cc != channel_state.cc_mode) {
        channel_state.cc_mode = cc;
        bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CC, cc);
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_VOLT, cc);
    }
}

static void do_output_enable(bool enable) {
    if (enable) {
        release_rprog_dac();
        set_hw_ovp_active(false);
        channel_state.output_enabled = true;
        // the range switch is on before the sync pulse latches the output
        // enable, also on the leader of a coupling (its DACs wait for the
        // pulse, channel_apply_dacs)
        bb3_sync_action_cancel(&range_off_sync);
        set_hw_current_range(channel_state.current_range);
        dp_on_output_enable();
        hw_set_output_enable(true);
        channel_state.falling_edge = false;
        // the DACs stay at the off values until the ramp (oe_ramp_tick),
        // hw_ovp_tick activates HW OVP after it
        channel_state.oe_ramp_pending = true;
        channel_state.oe_ramp_synced = false;
        bb3_sync_action_request(&oe_ramp_sync);
        channel_apply_dacs();
    } else {
        // OVP has to be disabled before the OE deactivation
        set_hw_ovp_active(false);
        channel_state.output_enabled = false;
        channel_state.oe_ramp_pending = false;
        channel_state.oe_ramp_settling = false;
        bb3_sync_action_cancel(&oe_ramp_sync);
        channel_state.rprog_dac_held = false;
        set_output_off_dacs();
        hw_set_output_enable(false);
        // both range switches off once the sync pulse latched the output off
        // (range_off_tick): the output stays on until the pulse
        bb3_sync_action_request(&range_off_sync);

        reset_mon(&channel_state.u_mon);
        reset_mon(&channel_state.i_mon);

        set_cv_mode(false);
        set_cc_mode(false);
    }

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_OE_OFF, !enable);

    // the output enable is latched by the sync pulse
    bb3_sync_request();

    if (!enable) {
        cal_on_output_disabled();
        trigger_on_output_disabled();
    }
}

void channel_push_event(bb3_event_type_t type, const char *text) {
    bb3_status_push_event(type, 0, text);
}

// While inhibited, the output stays enabled (as in BB3, OUTPut? is 1) but the
// hardware output is off.
void channel_set_inhibited(bool inhibited) {
    if (inhibited == channel_state.inhibited) {
        return;
    }
    if (inhibited) {
        if (channel_state.output_enabled) {
            do_output_enable(false);
            channel_state.output_enabled = true;
        }
        channel_state.inhibited = true;
    } else {
        channel_state.inhibited = false;
        if (channel_state.output_enabled) {
            channel_state.output_enabled = false;
            if (channel_output_enable(true) != 0) {
                // e.g. tripped protection
                bb3_sync_request();
            }
        }
    }
}

void channel_all_outputs_off(void) {
    if (channel_state.inhibited) {
        channel_state.output_enabled = false;
        bb3_sync_request();
        return;
    }
    if (channel_state.output_enabled) {
        do_output_enable(false);
    }
}

void channel_set_coupling_role(bb3_coupling_role_t role, bb3_coupling_type_t type) {
    // the relays switch only while the output is off (the sync requested by
    // channel_all_outputs_off latches it)
    channel_all_outputs_off();
    hw_set_coupled_led(role != BB3_COUPLING_ROLE_NONE);
    coupling_set_role(role, type);
}

bool channel_is_ok(void) {
    return channel_state.power_ok && channel_state.test_ok;
}

// BB3 testOutputEnable, without the trigger (see channel_output_enable_command)
static bb3_scpi_error_t test_output_enable(bool enable) {
    if (enable == channel_state.output_enabled) {
        return 0;
    }

    if (enable) {
        // the calibration switches the output on with the value to calibrate
        if (cal_is_active() && cal_get_selected_value() == CAL_VALUE_NONE) {
            return CH_ERROR_CAL_OUTPUT_DISABLED;
        }

        if (!channel_is_ok()) {
            return CH_ERROR_CH1_FAULT_DETECTED;
        }

        if (channel_is_tripped()) {
            return BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
        }

        if (channel_state.u_mon.avg > CH_EXTERNAL_VOLTAGE_MAX) {
            return CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED;
        }
    }

    return 0;
}

bb3_scpi_error_t channel_output_enable(bool enable) {
    if (channel_state.inhibited) {
        // the hardware output is enabled when the inhibit is released
        if (enable && !channel_state.output_enabled) {
            bb3_scpi_error_t err = test_output_enable(true);
            if (err) {
                return err;
            }
        }
        channel_state.output_enabled = enable;
        return 0;
    }

    bb3_scpi_error_t err = test_output_enable(enable);
    if (err) {
        return err;
    }
    if (enable != channel_state.output_enabled) {
        do_output_enable(enable);
    }
    return 0;
}

bb3_scpi_error_t channel_output_enable_command(bool enable) {
    if (enable == channel_state.output_enabled || !trigger_is_armed_mode() || !bb3_trigger_is_locked()) {
        return channel_output_enable(enable);
    }

    bb3_scpi_error_t err = test_output_enable(enable);
    if (err) {
        return err;
    }
    // off: the abort stops the run if it is in progress (it disables the
    // output then)
    err = bb3_trigger_check_output_enable(true, enable);
    if (err) {
        return err;
    }
    return channel_output_enable(enable);
}

////////////////////////////////////////////////////////////////////////////////
// Set values and limits

static void do_set_voltage(float value) {
    float previous = channel_state.u_set;

    channel_state.u_set = value;

    if (channel_state.ovp.level < channel_state.u_set) {
        channel_state.ovp.level = channel_state.u_set;
    }

    if (channel_state.output_enabled) {
        if (value < previous) {
            start_falling_edge();
        } else if (!is_over_hw_ovp_threshold()) {
            set_hw_ovp_active(false);
        }
    }

    channel_apply_dacs();
}

void channel_set_voltage(float value) {
    if (!cal_is_active()) {
        value = channel_round_voltage(value);
    }
    do_set_voltage(value);
}

static void do_set_current(float value) {
    if (!cal_is_active()) {
        if (channel_state.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_USE_BOTH) {
            channel_state.current_range = coupling_share_i(value) > channel_params.I_LOW_RANGE_MAX ? CH_CURRENT_RANGE_HIGH : CH_CURRENT_RANGE_LOW;
        } else if (channel_state.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH) {
            channel_state.current_range = CH_CURRENT_RANGE_HIGH;
        } else {
            channel_state.current_range = CH_CURRENT_RANGE_LOW;
        }
    }

    channel_state.i_set = value;

    channel_apply_dacs();
}

void channel_set_current(float value) {
    if (!cal_is_active()) {
        value = channel_round_current(value);
    }
    do_set_current(value);
}

void channel_set_voltage_step(float step) {
    channel_state.u_step = step;
}

void channel_set_current_step(float step) {
    channel_state.i_step = step;
}

// Remote programming: the set value is the max of the input, it follows the
// limit (the DAC of the value at the full scale of the limit)
void channel_set_voltage_limit(float limit) {
    channel_state.u_limit = channel_round_voltage(limit);
    if (channel_state.u_set > channel_state.u_limit || channel_state.rprog == CH_RPROG_VOLTAGE) {
        channel_set_voltage(channel_state.u_limit);
    }
}

float channel_get_max_current_limit(void) {
    float limit = channel_state.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW ? channel_params.I_LOW_RANGE_MAX : channel_rating()->I_MAX;
    return channel_round_current(limit);
}

// The limit in use: the user's limit, at most the max of the range selection
static void apply_current_limit(void) {
    float max = channel_get_max_current_limit();
    channel_state.i_limit = channel_state.i_limit_user > max ? max : channel_state.i_limit_user;
    if (channel_state.i_set > channel_state.i_limit || channel_state.rprog == CH_RPROG_CURRENT) {
        channel_set_current(channel_state.i_limit);
    }
    // the voltage lowered to the power limit: the input can set any current
    // up to the set one
    if (channel_state.rprog == CH_RPROG_CURRENT && channel_state.u_set * channel_state.i_set > channel_state.p_limit) {
        channel_set_voltage(channel_state.p_limit / channel_state.i_set);
    }
}

// The user's limit can be above the max of the range selection (a profile
// recalled with the 50 mA range): the limit in use is then that max, and the
// user's limit is in use again when the range selection allows it
void channel_set_current_limit(float limit) {
    limit = channel_round_current(limit);
    float max = channel_round_current(channel_rating()->I_MAX);
    channel_state.i_limit_user = limit > max ? max : limit;
    apply_current_limit();
}

void channel_set_power_limit(float limit) {
    channel_state.p_limit = channel_round_power(limit);
    if (channel_state.u_set * channel_state.i_set > channel_state.p_limit) {
        channel_set_current(channel_state.p_limit / channel_state.u_set);
    }
}

bool channel_is_voltage_limit_exceeded(float u) {
    return channel_round_voltage(u) > channel_round_voltage(channel_state.u_limit);
}

bool channel_is_current_limit_exceeded(float i) {
    return channel_round_current(i) > channel_round_current(channel_state.i_limit);
}

bool channel_is_power_limit_exceeded(float u, float i) {
    return u * i > channel_state.p_limit;
}

////////////////////////////////////////////////////////////////////////////////
// Protections

void channel_set_ovp_state(bool state) {
    channel_state.ovp.state = state;
}

void channel_set_ovp_type(uint8_t type) {
    channel_state.ovp_type = type;
}

void channel_set_ovp_level(float level) {
    channel_state.ovp.level = channel_round_voltage(level);
}

void channel_set_ovp_delay(float delay) {
    channel_state.ovp.delay = delay;
}

void channel_set_ocp_state(bool state) {
    channel_state.ocp.state = state;
}

void channel_set_ocp_delay(float delay) {
    channel_state.ocp.delay = delay;
}

void channel_set_opp_state(bool state) {
    channel_state.opp.state = state;
}

void channel_set_opp_level(float level) {
    channel_state.opp.level = channel_round_power(level);
}

void channel_set_opp_delay(float delay) {
    channel_state.opp.delay = delay;
}

void channel_set_otp_state(bool state) {
    channel_state.otp.state = state;
}

void channel_set_otp_level(float level) {
    channel_state.otp.level = level;
}

void channel_set_otp_delay(float delay) {
    channel_state.otp.delay = delay;
}

float channel_get_u_max_ovp_level(void) {
    return channel_rating()->U_MAX;
}

bool channel_is_tripped(void) {
    return channel_state.ovp.tripped || channel_state.ocp.tripped || channel_state.opp.tripped || channel_state.otp.tripped;
}

static void clear_protection(channel_protection_t *protection, uint16_t ques_bit) {
    protection->tripped = false;
    protection->alarmed = false;
    bb3_status_set_ques(CHANNEL_POWER, ques_bit, false);
}

void channel_clear_protection(void) {
    clear_protection(&channel_state.ovp, BB3_QUES_OVP);
    clear_protection(&channel_state.ocp, BB3_QUES_OCP);
    clear_protection(&channel_state.opp, BB3_QUES_OPP);
    clear_protection(&channel_state.otp, BB3_QUES_TEMP);
    coupling_on_clear_protection();
}

void channel_clear_otp(void) {
    if (channel_state.ovp.tripped || channel_state.ocp.tripped || channel_state.opp.tripped) {
        clear_protection(&channel_state.otp, BB3_QUES_TEMP);
    } else {
        channel_clear_protection();
    }
}

// remote programming (CH_RPROG_...), see channel_set_remote_programming
static bb3_scpi_error_t set_rprog(uint8_t rprog);

// BB3 getITrip: 0.1% lower trip level than I_SET, at least 0.5 mA (high range)
// or 5 uA (low range) lower, so OCP trips despite the rounding.
static float get_i_trip(void) {
    float diff = (100.0f - channel_params.OCP_TRIP_LEVEL_PERCENT) / 100.0f * channel_state.i_set;
    float min_diff = channel_state.current_range == CH_CURRENT_RANGE_HIGH ?
        channel_params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE :
        channel_params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE;
    if (diff < min_diff) {
        diff = min_diff;
    }
    return channel_state.i_set - diff;
}

static void protection_enter(channel_protection_t *protection, uint16_t ques_bit) {
    do_output_enable(false);

    channel_push_event(BB3_EVENT_TYPE_FAULT, protection == &channel_state.ovp ? "OVP tripped" :
        protection == &channel_state.ocp ? "OCP tripped" : protection == &channel_state.opp ? "OPP tripped" : "OTP tripped");

    protection->tripped = true;
    bb3_status_set_ques(CHANNEL_POWER, ques_bit, true);

    if (protection == &channel_state.ovp && channel_state.rprog == CH_RPROG_VOLTAGE) {
        set_rprog(CH_RPROG_OFF);
    }

    // ~DIB_FAULT for the other module of a coupled pair
    coupling_on_trip();
}

void channel_trip(uint32_t status_bits) {
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OVP_TRIPPED) && !channel_state.ovp.tripped) {
        protection_enter(&channel_state.ovp, BB3_QUES_OVP);
    }
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OCP_TRIPPED) && !channel_state.ocp.tripped) {
        protection_enter(&channel_state.ocp, BB3_QUES_OCP);
    }
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OPP_TRIPPED) && !channel_state.opp.tripped) {
        protection_enter(&channel_state.opp, BB3_QUES_OPP);
    }
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OTP_TRIPPED) && !channel_state.otp.tripped) {
        protection_enter(&channel_state.otp, BB3_QUES_TEMP);
    }
}

static void protection_check(channel_protection_t *protection, uint16_t ques_bit, bool state, bool condition, float delay) {
    if (state && channel_state.output_enabled && !channel_state.inhibited && condition) {
        if (delay > 0) {
            if (protection->alarmed) {
                if (hw_tick_ms() - protection->alarm_start_ms >= (uint32_t)(delay * 1000.0f)) {
                    protection->alarmed = false;
                    protection_enter(protection, ques_bit);
                }
            } else {
                protection->alarmed = true;
                protection->alarm_start_ms = hw_tick_ms();
            }
        } else {
            protection_enter(protection, ques_bit);
        }
    } else {
        protection->alarmed = false;
    }
}

static void protections_check(void) {
    // SW OVP: with HW OVP type, the hardware does it (except in the remote
    // programming of the voltage)
    bool u_rprog = channel_state.rprog == CH_RPROG_VOLTAGE;
    bool ovp_state = (u_rprog || channel_state.ovp.state) && !(channel_state.ovp_type == CH_OVP_TYPE_HW && !u_rprog);
    // the leader of a coupling checks its own measurement against its share of
    // the levels of the coupled channel
    float u_factor = coupling_u_factor();
    float i_factor = coupling_i_factor();
    bool ovp_condition = !channel_state.falling_edge && channel_state.u_mon.last * u_factor > channel_state.ovp.level;
    protection_check(&channel_state.ovp, BB3_QUES_OVP, ovp_state, ovp_condition, channel_state.ovp.delay - PROT_DELAY_CORRECTION);

    protection_check(&channel_state.ocp, BB3_QUES_OCP, channel_state.ocp.state, channel_state.i_mon.last * i_factor >= get_i_trip(), channel_state.ocp.delay - PROT_DELAY_CORRECTION);

    protection_check(&channel_state.opp, BB3_QUES_OPP, channel_state.opp.state, channel_state.u_mon.last * channel_state.i_mon.last * u_factor * i_factor > channel_state.opp.level, channel_state.opp.delay);
}

// BB3 TempSensorTemperature::protection_check: the output doesn't have to be
// on, a module that doesn't measure the temperature (NAN) doesn't trip
static void otp_check(void) {
    channel_protection_t *otp = &channel_state.otp;
    if (otp->state && !otp->tripped && !isnan(channel_state.temperature) && channel_state.temperature >= otp->level) {
        if (otp->delay > 0) {
            if (otp->alarmed) {
                if (hw_tick_ms() - otp->alarm_start_ms >= (uint32_t)(otp->delay * 1000.0f)) {
                    otp->alarmed = false;
                    protection_enter(otp, BB3_QUES_TEMP);
                }
            } else {
                otp->alarmed = true;
                otp->alarm_start_ms = hw_tick_ms();
            }
        } else {
            protection_enter(otp, BB3_QUES_TEMP);
        }
    } else {
        otp->alarmed = false;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Remote sense and programming

void channel_set_remote_sense(bool enable) {
    if (enable && (!channel_is_ok() || !coupling_is_remote_sense_allowed())) {
        return;
    }
    channel_state.rsense_enabled = enable;
    hw_set_remote_sense(enable);
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_RSENS_ON, enable);
}

// What the switches select. Turning it on, the switch goes first, then the
// DAC goes to the full scale (the loop gets the lower of the two, so the set
// value is never exceeded), with the output off in rprog_dac_tick. Turning it
// off, the DAC goes to the min first and the switch follows in channel_tick
// (rprog_switch), when the DAC tick has written the min (the switch is written
// at once, the DAC at the next DAC tick).
static uint8_t rprog_hw;
static uint32_t rprog_off_ms;

static void rprog_switch(void) {
    if (rprog_hw != channel_state.rprog && hw_tick_ms() - rprog_off_ms >= 2) {
        rprog_hw = channel_state.rprog;
        hw_set_remote_programming(rprog_hw);
    }
}

static uint8_t resource_rprog(uint8_t resource) {
    return resource == CH_RESOURCE_U ? CH_RPROG_VOLTAGE : CH_RPROG_CURRENT;
}

bool channel_is_rprog(uint8_t resource) {
    return channel_state.rprog == resource_rprog(resource);
}

static bb3_scpi_error_t set_rprog(uint8_t rprog) {
    uint8_t previous = channel_state.rprog;
    if (rprog == previous) {
        return 0;
    }

    if (rprog != CH_RPROG_OFF) {
        // the calibration sets the levels itself
        if (previous != CH_RPROG_OFF || cal_is_active()) {
            return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
        }
        if (!channel_is_ok()) {
            return CH_ERROR_CH1_FAULT_DETECTED;
        }
    }

    // as BB3, the run can't go on with the other source of the set value
    if (trigger_is_armed_mode() && bb3_trigger_is_locked()) {
        bb3_trigger_abort();
    }

    // the output can be enabled right after it is turned off
    release_rprog_dac();

    channel_state.rprog = rprog;

    if (rprog == CH_RPROG_VOLTAGE) {
        rprog_hw = rprog;
        hw_set_remote_programming(rprog);
        // the voltage follows it
        channel_set_voltage_limit(channel_params.U_MAX);
        channel_set_ovp_level(channel_get_u_max_ovp_level());
        channel_set_ovp_state(true);
        channel_set_power_limit(channel_params.PTOT);
    } else if (rprog == CH_RPROG_CURRENT) {
        rprog_hw = rprog;
        hw_set_remote_programming(rprog);
        // the full scale of the fixed range, see
        // channel_set_current_range_selection_mode
        channel_set_current_range_selection_mode(channel_state.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW ?
            CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW : CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH);
        channel_set_ocp_state(false);
    } else {
        if (previous == CH_RPROG_VOLTAGE) {
            channel_set_voltage(channel_params.U_MIN);
        } else {
            channel_set_current(channel_params.I_MIN);
        }
        rprog_off_ms = hw_tick_ms();
    }

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_RPROG_ON, rprog != CH_RPROG_OFF);

    char text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH + 1];
    snprintf(text, sizeof(text), "Remote %s prog. %sabled",
        (rprog | previous) == CH_RPROG_VOLTAGE ? "voltage" : "current", rprog != CH_RPROG_OFF ? "en" : "dis");
    channel_push_event(BB3_EVENT_TYPE_INFO, text);

    return 0;
}

bb3_scpi_error_t channel_set_remote_programming(uint8_t resource, bool on) {
    if (!on && !channel_is_rprog(resource)) {
        // the other value stays programmed
        return 0;
    }
    return set_rprog(on ? resource_rprog(resource) : CH_RPROG_OFF);
}

////////////////////////////////////////////////////////////////////////////////
// Current range selection

void channel_set_current_range_selection_mode(uint8_t mode) {
    channel_state.current_range_selection_mode = mode;

    // the set current stays lowered when the range is left
    if (mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW && channel_state.i_set > channel_params.I_LOW_RANGE_MAX) {
        channel_state.i_set = channel_params.I_LOW_RANGE_MAX;
    }

    channel_set_current(channel_state.i_set);

    // remote programming of the current (a fixed range): the current limit
    // and the current to the max of the range, the power limit to max
    if (channel_state.rprog == CH_RPROG_CURRENT) {
        channel_set_power_limit(channel_params.PTOT);
        channel_set_current_limit(channel_get_max_current_limit());
    } else {
        // the user's limit: lowered to 50 mA with ALWAYS_LOW, back when the
        // range selection is changed again
        apply_current_limit();
    }
}

void channel_set_current_range(uint8_t range) {
    if (range != channel_state.current_range) {
        channel_state.current_range = range;
        channel_apply_dacs();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Calibration enable

void channel_set_calibration_enabled(bool enable) {
    channel_state.cal_enabled = enable;
    channel_set_voltage(channel_state.u_set);
    channel_set_current(channel_state.i_set);
}

////////////////////////////////////////////////////////////////////////////////
// Measurement

// BB3 PowerChannel::Value::addMonValue
static void add_mon_value(channel_mon_t *mon, float value, float prec) {
    mon->last = round_prec(value, prec);

    mon->values[mon->next_value] = value;
    mon->next_value = (mon->next_value + 1) % CH_MON_AVERAGING_VALUES;
    if (mon->num_values < CH_MON_AVERAGING_VALUES) {
        mon->num_values++;
    }

    float sum = 0;
    for (uint8_t i = 0; i < mon->num_values; i++) {
        sum += mon->values[i];
    }
    float avg = sum / mon->num_values;

    if (mon->measured) {
        if (fabsf(mon->avg_prev - avg) >= prec) {
            mon->avg = round_prec(avg, prec);
            mon->avg_prev = avg;
        }
    } else {
        mon->avg = mon->avg_prev = mon->last;
        mon->measured = true;
    }
}

static void measure(void) {
    uint32_t now = hw_tick_ms();
    if (now - channel_state.last_mon_ms < MON_INTERVAL_MS) {
        return;
    }

    float u_frac, i_frac;
    if (!hw_read_mon(&u_frac, &i_frac)) {
        return;
    }
    channel_state.last_mon_ms = now;

    uint8_t range = mon_range();

    float u = u_frac * CH_U_MON_FULL_SCALE - voltage_gnd_offset();
    channel_state.u_mon_adc = u;
    if (is_voltage_calibration_enabled()) {
        u = cal_remap_adc(u, &channel_state.cal_conf.values[CH_CAL_VALUE_U]);
    }
    add_mon_value(&channel_state.u_mon, u, channel_get_voltage_resolution());

    float i = i_frac * channel_i_mon_full_scale(range) - range_gnd_offset(range);
    channel_state.i_mon_adc = i;
    if (is_current_calibration_enabled(range)) {
        i = cal_remap_adc(i, current_cal_value(range));
    }
    add_mon_value(&channel_state.i_mon, i, channel_get_current_resolution_of_range());

    protections_check();
}

////////////////////////////////////////////////////////////////////////////////

// BB3 DCP405 HW OVP handling: activated above the threshold, deactivated
// while the output discharges after the set voltage is lowered or a waveform falls, and
// while the output of two modules in parallel rises.
static void hw_ovp_tick(void) {
    // taken in every tick, one seen while the output is off doesn't count
    bool fault = hw_take_ovp_fault();

    if (!channel_state.output_enabled || channel_state.inhibited) {
        return;
    }

    // The comparator fired, also a short pulse (except at its wake-up): the
    // hardware has cleared the output enable and fired the crowbar, the output
    // is off.
    bool waking_up = channel_state.hw_ovp_active && hw_tick_us() - channel_state.hw_ovp_active_us < HW_OVP_WAKE_UP_IGNORE_US;
    if (fault && is_hw_ovp_enabled() && !waking_up) {
        protection_enter(&channel_state.ovp, BB3_QUES_OVP);
        return;
    }

    if (channel_state.falling_edge) {
        channel_state.falling_edge =
            (int32_t)(channel_state.falling_edge_timeout_ms - hw_tick_ms()) > 0 ||
            channel_state.falling_edge_prev_u_mon > channel_state.u_mon.last ||
            channel_state.u_mon.last > coupling_share_u(channel_state.u_set) * (1.0f + FALLING_EDGE_OVP_PERCENTAGE / 100.0f);
        if (channel_state.falling_edge) {
            channel_state.falling_edge_prev_u_mon = channel_state.u_mon.last;
        }
    }

    if (channel_state.step_ramp_settling && hw_tick_us() - channel_state.step_ramp_end_us >= STEP_RAMP_SETTLE_US) {
        channel_state.step_ramp_settling = false;
    }

    bool waveform_hold = is_waveform_hold();

    if (coupling_is_u_rise_ahead()) {
        channel_state.pair_rise_hold = true;
        channel_state.pair_rise_us = hw_tick_us();
    } else if (channel_state.pair_rise_hold && hw_tick_us() - channel_state.pair_rise_us >= PAIR_RISE_SETTLE_US) {
        channel_state.pair_rise_hold = false;
    }

    if (!channel_state.falling_edge && !waveform_hold && !channel_state.pair_rise_hold && is_hw_ovp_enabled() && is_over_hw_ovp_threshold()) {
        // after the ramp of the output enable or of a STEP
        bool ramp = channel_state.oe_ramp_pending || channel_state.oe_ramp_settling || channel_state.step_ramp_running || channel_state.step_ramp_settling;
        if (!channel_state.hw_ovp_active && !ramp && is_dac_code_over_hw_ovp_threshold(hw_get_u_dac())) {
            set_hw_ovp_active(true);
        }
    } else {
        set_hw_ovp_active(false);
    }
}

void channel_tick(void) {
    prune_range_history();
    range_off_tick();

    // the module test is made again at every power-up of the isolated side
    channel_state.test_ok = hw_is_test_ok();

    bool power_ok = hw_is_power_good();
    if (power_ok != channel_state.power_ok) {
        channel_state.power_ok = power_ok;
        // BB3+ reports the fault from the QUES bit (-260 Fault detected)
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_FAULT, !power_ok);
    }
    rprog_switch();
    if (!channel_is_ok()) {
        if (channel_state.output_enabled) {
            do_output_enable(false);
        }
        // turned on again by the user after the fault, as the output
        set_rprog(CH_RPROG_OFF);
        return;
    }

    float temperature;
    channel_state.temperature = hw_read_temperature(&temperature) ? temperature : NAN;
    otp_check();

    measure();
    dp_tick();
    rprog_dac_tick();

    bool rpol = hw_is_rsense_error();
    if (rpol != channel_state.rpol) {
        channel_state.rpol = rpol;
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_RPOL, rpol);
    }
    if (rpol && channel_state.output_enabled) {
        do_output_enable(false);
        channel_push_event(BB3_EVENT_TYPE_ERROR, "Remote sense reverse polarity detected");
    }

    if (channel_state.output_enabled && !channel_state.inhibited) {
        set_cv_mode(hw_is_cv_active());
        set_cc_mode(hw_is_cc_active());
    }

    hw_ovp_tick();

    coupling_tick();

    // after coupling_tick: the DACs the leader of a coupling writes at the same
    // sync pulse stay at the off values
    oe_ramp_tick();

    trigger_tick();
}

////////////////////////////////////////////////////////////////////////////////
// ADC rates

// the ADS131A04 OSR values, slowest rate first
static const uint16_t mon_osr_values[CH_MON_NUM_RATES] = { 4096, 2048, 1024, 800, 768, 512, 400, 384, 256, 200, 192, 128, 96, 64, 48, 32 };
// the slowest rate is the default (streams.c chooses the rates from it up)
_Static_assert(CH_MON_READING_RATE_DEFAULT == CH_MON_F_MOD / 4096, "the default ADC rate is the slowest one");

uint32_t channel_mon_rate(uint8_t index) {
    return CH_MON_F_MOD / mon_osr_values[index];
}

double channel_mon_exact_rate(uint32_t rate) {
    for (uint8_t i = 0; i < CH_MON_NUM_RATES; i++) {
        if (channel_mon_rate(i) == rate) {
            return (double)CH_MON_F_MOD / mon_osr_values[i];
        }
    }
    return 0;
}

////////////////////////////////////////////////////////////////////////////////

const char *channel_get_mode_str(void) {
    if (channel_state.cv_mode) {
        return "CV";
    }
    if (channel_state.cc_mode) {
        return "CC";
    }
    return "UR";
}

////////////////////////////////////////////////////////////////////////////////

void channel_reset(void) {
    cal_stop();
    if (channel_state.output_enabled) {
        do_output_enable(false);
    }

    channel_clear_protection();

    channel_set_remote_sense(false);
    set_rprog(CH_RPROG_OFF);

    channel_state.ovp.state = channel_params.OVP_DEFAULT_STATE;
    channel_state.ovp_type = CH_OVP_TYPE_HW;
    channel_state.ovp.delay = channel_params.OVP_DEFAULT_DELAY;
    channel_state.ovp.level = channel_params.U_MAX;
    channel_state.ocp.state = channel_params.OCP_DEFAULT_STATE;
    channel_state.ocp.delay = channel_params.OCP_DEFAULT_DELAY;
    channel_state.opp.state = channel_params.OPP_DEFAULT_STATE;
    channel_state.opp.delay = channel_params.OPP_DEFAULT_DELAY;
    channel_state.opp.level = channel_params.OPP_DEFAULT_LEVEL;
    channel_state.otp.state = CH_OTP_DEFAULT_STATE;
    channel_state.otp.delay = CH_OTP_DEFAULT_DELAY;
    channel_state.otp.level = CH_OTP_DEFAULT_LEVEL;

    channel_state.current_range = CH_CURRENT_RANGE_HIGH;
    channel_state.current_range_selection_mode = CH_CURRENT_RANGE_SELECTION_USE_BOTH;

    channel_state.u_step = channel_params.U_DEF_STEP;
    channel_state.i_step = channel_params.I_DEF_STEP;
    channel_state.u_limit = channel_params.U_MAX;
    channel_state.i_limit = channel_params.I_MAX;
    channel_state.i_limit_user = channel_params.I_MAX;
    channel_state.p_limit = channel_round_power(channel_params.PTOT);

    // CAL:STAT ON if the calibration data exists
    channel_state.cal_enabled = channel_is_calibration_exists();

    channel_set_voltage(channel_params.U_MIN);
    channel_set_current(channel_params.I_MIN);

    trigger_reset();

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_OE_OFF, true);
}

void channel_init(void) {
    memset(&channel_state, 0, sizeof(channel_state));
    channel_state.temperature = NAN;
    channel_state.test_ok = hw_is_test_ok();
    channel_state.power_ok = hw_is_power_good();
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_FAULT, !channel_state.power_ok);

    bool cal_enabled = cal_init();

    // the trigger is set up (trigger_init in protocol_init), channel_reset aborts it
    channel_reset();

    // the calibration enabled flag saved with the calibration (CAL:STATe)
    if (channel_state.cal_enabled && !cal_enabled) {
        channel_set_calibration_enabled(false);
    }
}
