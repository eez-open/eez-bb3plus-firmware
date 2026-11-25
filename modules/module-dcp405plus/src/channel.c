#include "channel.h"
#include "hw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "module_fields.h"

////////////////////////////////////////////////////////////////////////////////
// Parameters: the DCP405+ ratings and defaults, see channel.h

const ch_params_t ch_params = {
    .U_MIN = 0.0f, .U_DEF = 0.0f, .U_MAX = 40.0f,
    .U_MIN_STEP = 0.01f, .U_DEF_STEP = 0.1f, .U_MAX_STEP = 5.0f,

    .I_MIN = 0.0f, .I_DEF = 0.0f, .I_MAX = 5.0f,
    .I_MIN_STEP = 0.01f, .I_DEF_STEP = 0.01f, .I_MAX_STEP = 1.0f,

    .I_LOW_RANGE_MAX = 0.05f,

    .U_CAL_NUM_POINTS = 2,
    .U_CAL_POINTS = { 0.3f, 38.0f },
    .U_CAL_I_SET = 0.1f,

    .I_CAL_NUM_POINTS = 2,
    .I_CAL_POINTS = { 0.05f, 4.8f },
    .I_CAL_U_SET = 30.0f,

    .I_LOW_RANGE_CAL_NUM_POINTS = 2,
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
    .CURRENT_GND_OFFSET = 0.1042f,

    .CALIBRATION_DATA_TOLERANCE_PERCENT = 15.0f,

    .OCP_TRIP_LEVEL_PERCENT = 99.9f,
    .OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE = 0.0005f,
    .OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE = 0.000005f,
};

ch_t ch;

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

// The protections are checked once per measurement window, this is subtracted
// from the OVP and OCP delays to correct the error (BB3 PROT_DELAY_CORRECTION).
// The simulator adds 2 ms instead, the value BB3 has for its simulator
// (conf_advanced.h in modular-psu-firmware doesn't say why).
#ifndef DCP405_SIMULATOR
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

float ch_remap(float x, float x1, float y1, float x2, float y2) {
    return y1 + (x - x1) * (y2 - y1) / (x2 - x1);
}

// the DAC code of the value on the DAC scale 0 .. max, clamped
static uint16_t to_dac(float value, float max) {
    return ch_dac_clamp(ch_remap(value, 0.0f, 0.0f, max, CH_DAC_MAX));
}

////////////////////////////////////////////////////////////////////////////////
// Resolution

float ch_get_voltage_resolution(void) {
    return cal_is_active() ? ch_params.U_RESOLUTION_DURING_CALIBRATION : ch_params.U_RESOLUTION;
}

static bool is_micro_amper_allowed(void) {
    return ch.current_range_selection_mode != CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH;
}

float ch_get_current_resolution(float value) {
    bool calibrating = cal_is_active();
    float prec = calibrating ? ch_params.I_RESOLUTION_DURING_CALIBRATION : ch_params.I_RESOLUTION;
    if (!isnan(value) && value <= ch_params.I_LOW_RANGE_MAX && is_micro_amper_allowed()) {
        prec = calibrating ? ch_params.I_LOW_RESOLUTION_DURING_CALIBRATION : ch_params.I_LOW_RESOLUTION;
    }
    return prec;
}

float ch_get_current_resolution_of_range(void) {
    bool calibrating = cal_is_active();
    if (ch.current_range == CH_CURRENT_RANGE_LOW) {
        return calibrating ? ch_params.I_LOW_RESOLUTION_DURING_CALIBRATION : ch_params.I_LOW_RESOLUTION;
    }
    return calibrating ? ch_params.I_RESOLUTION_DURING_CALIBRATION : ch_params.I_RESOLUTION;
}

float ch_round_voltage(float value) {
    return round_prec(value, ch_get_voltage_resolution());
}

float ch_round_current(float value) {
    return round_prec(value, ch_get_current_resolution(value));
}

float ch_round_power(float value) {
    return round_prec(value, ch_params.P_RESOLUTION);
}

////////////////////////////////////////////////////////////////////////////////
// Current range

// the hardware output is on: enabled and not inhibited
static bool is_hw_output_on(void) {
    return ch.output_enabled && !ch.inhibited;
}

float ch_i_dac_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_DAC_FULL_SCALE / CH_I_LOW_RANGE_DIVIDER : CH_I_DAC_FULL_SCALE;
}

float ch_i_mon_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_MON_FULL_SCALE / CH_I_LOW_RANGE_DIVIDER : CH_I_MON_FULL_SCALE;
}

static float range_gnd_offset(uint8_t range) {
#ifndef DCP405_SIMULATOR
    return range == CH_CURRENT_RANGE_LOW ? ch_params.CURRENT_GND_OFFSET / CH_I_LOW_RANGE_DIVIDER : ch_params.CURRENT_GND_OFFSET;
#else
    (void)range;
    return 0.0f;
#endif
}

static float voltage_gnd_offset(void) {
#ifndef DCP405_SIMULATOR
    return ch_params.VOLTAGE_GND_OFFSET;
#else
    return 0.0f;
#endif
}

// The current ranges set on the hardware, the newest last, each with the
// first ADC reading taken with it: the raw readings of the field sample
// streams are converted (ch_get_mon_transform) a few ms after they are taken.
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

// After the sync pulse that latched the output off. ch_tick calls it also in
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
// (it would sink the current of the leader, ch_set_dp_coupling_off) and while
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

void ch_set_dp_coupling_off(bool off) {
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
    if (is_hw_output_on() || dp_coupling_off || !ch.u_mon.measured) {
        dp_ext_voltage_since_ms = 0;
        return;
    }

    float u = ch.u_mon.avg;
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
        ch_push_event(BB3_EVENT_TYPE_WARNING, "Down prog. off: ext. voltage");
    }
}

// Current range of the ADC reading seq and the first reading with the next
// range (*end_seq), if any (*has_end).
static uint8_t range_at(uint32_t seq, uint32_t *end_seq, bool *has_end) {
    *has_end = false;
    if (range_history_count == 0) {
        return CH_CURRENT_RANGE_HIGH;
    }
    int i = range_history_count - 1;
    while (i > 0 && (int32_t)(seq - range_history[i].seq) < 0) {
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

bool ch_is_voltage_calibration_exists(void) {
    return ch.cal_conf.values[CH_CAL_VALUE_U].num_points > 1;
}

bool ch_is_current_calibration_exists(uint8_t range) {
    return ch.cal_conf.values[range == CH_CURRENT_RANGE_LOW ? CH_CAL_VALUE_I_LOW : CH_CAL_VALUE_I_HIGH].num_points > 1;
}

bool ch_is_calibration_exists(void) {
    return ch_is_current_calibration_exists(ch.current_range) || ch_is_voltage_calibration_exists();
}

static bool is_voltage_calibration_enabled(void) {
    return ch.cal_enabled && ch_is_voltage_calibration_exists();
}

static bool is_current_calibration_enabled(uint8_t range) {
    return ch.cal_enabled && ch_is_current_calibration_exists(range);
}

static const ch_cal_value_t *current_cal_value(uint8_t range) {
    return &ch.cal_conf.values[range == CH_CURRENT_RANGE_LOW ? CH_CAL_VALUE_I_LOW : CH_CAL_VALUE_I_HIGH];
}

// set value to the value on the DAC scale
static float get_calibrated_voltage(float value) {
    if (is_voltage_calibration_enabled()) {
        value = cal_remap_value(value, &ch.cal_conf.values[CH_CAL_VALUE_U]);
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
bool ch_get_mon_transform(uint8_t resource, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end) {
    const ch_cal_value_t *cal = NULL;
    if (resource == CH_RESOURCE_U) {
        *has_end = false;
        *scale = CH_U_MON_FULL_SCALE / CH_MON_RAW_MAX;
        *offset = -voltage_gnd_offset();
        if (is_voltage_calibration_enabled()) {
            cal = &ch.cal_conf.values[CH_CAL_VALUE_U];
        }
    } else {
        uint8_t range = range_at(seq, end_seq, has_end);
        *scale = ch_i_mon_full_scale(range) / CH_MON_RAW_MAX;
        *offset = -range_gnd_offset(range);
        if (is_current_calibration_enabled(range)) {
            cal = current_cal_value(range);
        }
    }

    if (cal) {
        // cal_remap_adc: the line through the first and the last point
        const ch_cal_point_t *p1 = &cal->points[0];
        const ch_cal_point_t *p2 = &cal->points[cal->num_points - 1];
        if (p1->adc != p2->adc) {
            float s = (p2->value - p1->value) / (p2->adc - p1->adc);
            *offset = p1->value + (*offset - p1->adc) * s;
            *scale *= s;
        }
    }

    cpl_mon_transform(resource, offset, scale);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Output

// the share of the module's own hardware of a coupled value (coupling.c)
float ch_voltage_to_dac(float value) {
    return ch_remap(get_calibrated_voltage(cpl_share_u(value)), 0.0f, 0.0f, CH_U_DAC_FULL_SCALE, CH_DAC_MAX);
}

float ch_current_to_dac(float value, uint8_t range) {
    return ch_remap(get_calibrated_current(cpl_share_i(value), range), 0.0f, 0.0f, ch_i_dac_full_scale(range), CH_DAC_MAX);
}

uint16_t ch_dac_clamp(float dac) {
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
    return to_dac(get_calibrated_voltage(cpl_set_share_u(ch.u_set)), CH_U_DAC_FULL_SCALE);
}

static uint16_t i_set_dac(void) {
    return to_dac(get_calibrated_current(cpl_set_share_i(ch.i_set), ch.current_range), ch_i_dac_full_scale(ch.current_range));
}

// the I DAC code while the output is off (the U DAC is 0)
static uint16_t i_off_dac(void) {
    return to_dac(get_calibrated_current(CURRENT_WHEN_CHANNEL_IS_OFF, CH_CURRENT_RANGE_HIGH), CH_I_DAC_FULL_SCALE);
}

// the DACs while the output is off
static void set_output_off_dacs(void) {
    hw_set_u_dac(0);
    hw_set_i_dac(i_off_dac());
}

void ch_write_dacs(void) {
    if (ch.output_enabled && !ch.inhibited) {
        // the off values until the ramp after the output enable starts
        if (!ch.transient_dac[CH_RESOURCE_U]) {
            hw_set_u_dac(ch.oe_ramp_pending ? 0 : u_set_dac());
        }
        if (!ch.transient_dac[CH_RESOURCE_I]) {
            hw_set_i_dac(ch.oe_ramp_pending ? i_off_dac() : i_set_dac());
        }
        set_hw_current_range(ch.current_range);
    } else {
        set_output_off_dacs();
    }
}

// the sync pulse that latches the output enable (do_output_enable)
static bb3_sync_action_t oe_ramp_sync;

// After the output enable: OE_RAMP_DELAY_US after the sync pulse the DACs ramp
// from 0 to the set values, except the ones a transient drives. A set value
// changed during the ramp is written at once (ch_write_dacs).
static void oe_ramp_tick(void) {
    if (ch.oe_ramp_settling) {
        if (hw_tick_us() - ch.oe_ramp_sync_us >= OE_RAMP_DELAY_US + OE_RAMP_DURATION_US + OE_RAMP_SETTLE_US) {
            ch.oe_ramp_settling = false;
        }
        return;
    }
    if (!ch.oe_ramp_pending) {
        return;
    }
    if (!ch.oe_ramp_synced) {
        if (!bb3_sync_action_take(&oe_ramp_sync)) {
            return;
        }
        ch.oe_ramp_synced = true;
        ch.oe_ramp_sync_us = hw_tick_us();
    }
    if (hw_tick_us() - ch.oe_ramp_sync_us < OE_RAMP_DELAY_US) {
        return;
    }
    ch.oe_ramp_pending = false;
    ch.oe_ramp_settling = true;
    if (!ch.transient_dac[CH_RESOURCE_U]) {
        hw_set_dac_ramp(CH_RESOURCE_U, 0.0f, OE_RAMP_DURATION_US / 1e6f, u_set_dac());
    }
    if (!ch.transient_dac[CH_RESOURCE_I]) {
        hw_set_dac_ramp(CH_RESOURCE_I, 0.0f, OE_RAMP_DURATION_US / 1e6f, i_set_dac());
    }
}

void ch_apply_dacs(void) {
    // the leader of a coupling changes its share at the sync pulse, together
    // with the follower
    if (ch.output_enabled && !ch.inhibited && cpl_defer_dacs()) {
        return;
    }
    ch_write_dacs();
}

static bool is_hw_ovp_enabled(void) {
    return ch.ovp.state && ch.ovp_type == CH_OVP_TYPE_HW && ch.rprog != CH_RPROG_VOLTAGE;
}

static bool is_over_hw_ovp_threshold(void) {
    return cpl_share_u(ch.u_set) > HW_OVP_VOLTAGE_THRESHOLD;
}

// The HW OVP comparator trips when U_MON is above U_SET as the DAC outputs it
// (U_MON * 10k/10.33k > U_SET). While the U DAC is 0 (the output is off, and
// after the output enable until the ramp starts), U_MON is at the GND offset,
// above U_SET: HW OVP is activated only after the DAC outputs a value above
// the threshold (as BB3 did with the DAC ramp value, without the
// calibration).
static bool is_u_dac_over_hw_ovp_threshold(void) {
    return hw_get_u_dac() * (CH_U_DAC_FULL_SCALE / CH_DAC_MAX) > HW_OVP_VOLTAGE_THRESHOLD + voltage_gnd_offset();
}

static void set_hw_ovp_active(bool active) {
    if (active != ch.hw_ovp_active) {
        ch.hw_ovp_active = active;
        hw_set_ovp_enable(active);
        if (active) {
            ch.hw_ovp_active_us = hw_tick_us();
        }
    }
}

static void reset_mon(ch_mon_t *mon) {
    memset(mon, 0, sizeof(*mon));
}

static void set_cv_mode(bool cv) {
    if (cv != ch.cv_mode) {
        ch.cv_mode = cv;
        bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CV, cv);
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_CURR, cv);
    }
}

static void set_cc_mode(bool cc) {
    if (cc != ch.cc_mode) {
        ch.cc_mode = cc;
        bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CC, cc);
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_VOLT, cc);
    }
}

static void do_output_enable(bool enable) {
    if (enable) {
        set_hw_ovp_active(false);
        ch.output_enabled = true;
        // the range switch is on before the sync pulse latches the output
        // enable, also on the leader of a coupling (its DACs wait for the
        // pulse, ch_apply_dacs)
        bb3_sync_action_cancel(&range_off_sync);
        set_hw_current_range(ch.current_range);
        dp_on_output_enable();
        hw_set_output_enable(true);
        ch.falling_edge = false;
        // the DACs stay at the off values until the ramp (oe_ramp_tick),
        // hw_ovp_tick activates HW OVP after it
        ch.oe_ramp_pending = true;
        ch.oe_ramp_synced = false;
        bb3_sync_action_request(&oe_ramp_sync);
        ch_apply_dacs();
    } else {
        // OVP has to be disabled before the OE deactivation
        set_hw_ovp_active(false);
        ch.output_enabled = false;
        ch.oe_ramp_pending = false;
        ch.oe_ramp_settling = false;
        bb3_sync_action_cancel(&oe_ramp_sync);
        set_output_off_dacs();
        hw_set_output_enable(false);
        // both range switches off once the sync pulse latched the output off
        // (range_off_tick): the output stays on until the pulse
        bb3_sync_action_request(&range_off_sync);

        reset_mon(&ch.u_mon);
        reset_mon(&ch.i_mon);

        set_cv_mode(false);
        set_cc_mode(false);
    }

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_OE_OFF, !enable);

    // the output enable is latched by the sync pulse
    bb3_sync_request();

    if (!enable) {
        // the calibration procedure needs the output on
        cal_stop();
        tr_on_output_disabled();
    }
}

void ch_push_event(bb3_event_type_t type, const char *text) {
    bb3_status_push_event(type, 0, text);
}

// While inhibited, the output stays enabled (as in BB3, OUTPut? is 1) but the
// hardware output is off.
void ch_set_inhibited(bool inhibited) {
    if (inhibited == ch.inhibited) {
        return;
    }
    if (inhibited) {
        if (ch.output_enabled) {
            do_output_enable(false);
            ch.output_enabled = true;
        }
        ch.inhibited = true;
    } else {
        ch.inhibited = false;
        if (ch.output_enabled) {
            ch.output_enabled = false;
            if (ch_output_enable(true) != 0) {
                // e.g. tripped protection
                bb3_sync_request();
            }
        }
    }
}

void ch_all_outputs_off(void) {
    if (ch.inhibited) {
        ch.output_enabled = false;
        bb3_sync_request();
        return;
    }
    if (ch.output_enabled) {
        do_output_enable(false);
    }
}

void ch_set_coupling_role(bb3_coupling_role_t role, bb3_coupling_type_t type) {
    // the relays switch only while the output is off (the sync requested by
    // ch_all_outputs_off latches it)
    ch_all_outputs_off();
    hw_set_coupled_led(role != BB3_COUPLING_ROLE_NONE);
    cpl_set_role(role, type);
}

bool ch_is_ok(void) {
    return ch.power_ok && ch.test_ok;
}

// BB3 testOutputEnable, without the trigger (see ch_output_enable_command)
static bb3_scpi_error_t test_output_enable(bool enable) {
    if (enable == ch.output_enabled) {
        return 0;
    }

    if (ch.output_enabled) {
        if (cal_is_active()) {
            return CH_ERROR_CAL_OUTPUT_DISABLED;
        }
    } else {
        if (!ch_is_ok()) {
            return CH_ERROR_CH1_FAULT_DETECTED;
        }

        if (ch_is_tripped()) {
            return BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
        }

        if (ch.u_mon.avg > CH_EXTERNAL_VOLTAGE_MAX) {
            return CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED;
        }
    }

    return 0;
}

bb3_scpi_error_t ch_output_enable(bool enable) {
    if (ch.inhibited) {
        // the hardware output is enabled when the inhibit is released
        if (enable && !ch.output_enabled) {
            bb3_scpi_error_t err = test_output_enable(true);
            if (err) {
                return err;
            }
        }
        ch.output_enabled = enable;
        return 0;
    }

    bb3_scpi_error_t err = test_output_enable(enable);
    if (err) {
        return err;
    }
    if (enable != ch.output_enabled) {
        do_output_enable(enable);
    }
    return 0;
}

bb3_scpi_error_t ch_output_enable_command(bool enable) {
    if (enable == ch.output_enabled || !tr_is_armed_mode() || !bb3_trigger_is_locked()) {
        return ch_output_enable(enable);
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
    return ch_output_enable(enable);
}

////////////////////////////////////////////////////////////////////////////////
// Set values and limits

static void do_set_voltage(float value) {
    float previous = ch.u_set;

    ch.u_set = value;

    if (ch.ovp.level < ch.u_set) {
        ch.ovp.level = ch.u_set;
    }

    if (ch.output_enabled) {
        if (value < previous) {
            ch.falling_edge = true;
            ch.falling_edge_prev_u_mon = ch.u_mon.last;
            bool hw_ovp = is_hw_ovp_enabled() && is_over_hw_ovp_threshold();
            ch.falling_edge_timeout_ms = hw_tick_ms() + (hw_ovp ? FALLING_EDGE_HW_OVP_DELAY_MS : FALLING_EDGE_SW_OVP_DELAY_MS);
            set_hw_ovp_active(false);
        } else if (!is_over_hw_ovp_threshold()) {
            set_hw_ovp_active(false);
        }
    }

    ch_apply_dacs();
}

void ch_set_voltage(float value) {
    if (!cal_is_active()) {
        value = ch_round_voltage(value);
    }
    do_set_voltage(value);
}

static void do_set_current(float value) {
    if (!cal_is_active()) {
        if (ch.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_USE_BOTH) {
            ch.current_range = cpl_share_i(value) > ch_params.I_LOW_RANGE_MAX ? CH_CURRENT_RANGE_HIGH : CH_CURRENT_RANGE_LOW;
        } else if (ch.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH) {
            ch.current_range = CH_CURRENT_RANGE_HIGH;
        } else {
            ch.current_range = CH_CURRENT_RANGE_LOW;
        }
    }

    ch.i_set = value;

    ch_apply_dacs();
}

void ch_set_current(float value) {
    if (!cal_is_active()) {
        value = ch_round_current(value);
    }
    do_set_current(value);
}

void ch_set_voltage_step(float step) {
    ch.u_step = step;
}

void ch_set_current_step(float step) {
    ch.i_step = step;
}

// Remote programming: the set value is the max of the input, it follows the
// limit (the DAC of the value at the full scale of the limit)
void ch_set_voltage_limit(float limit) {
    ch.u_limit = ch_round_voltage(limit);
    if (ch.u_set > ch.u_limit || ch.rprog == CH_RPROG_VOLTAGE) {
        ch_set_voltage(ch.u_limit);
    }
}

float ch_get_max_current_limit(void) {
    float limit = ch.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW ? ch_params.I_LOW_RANGE_MAX : ch_rating()->I_MAX;
    return ch_round_current(limit);
}

// The limit in use: the user's limit, at most the max of the range selection
static void apply_current_limit(void) {
    float max = ch_get_max_current_limit();
    ch.i_limit = ch.i_limit_user > max ? max : ch.i_limit_user;
    if (ch.i_set > ch.i_limit || ch.rprog == CH_RPROG_CURRENT) {
        ch_set_current(ch.i_limit);
    }
    // the voltage lowered to the power limit: the input can set any current
    // up to the set one
    if (ch.rprog == CH_RPROG_CURRENT && ch.u_set * ch.i_set > ch.p_limit) {
        ch_set_voltage(ch.p_limit / ch.i_set);
    }
}

// The user's limit can be above the max of the range selection (a profile
// recalled with the 50 mA range): the limit in use is then that max, and the
// user's limit is in use again when the range selection allows it
void ch_set_current_limit(float limit) {
    limit = ch_round_current(limit);
    float max = ch_round_current(ch_rating()->I_MAX);
    ch.i_limit_user = limit > max ? max : limit;
    apply_current_limit();
}

void ch_set_power_limit(float limit) {
    ch.p_limit = ch_round_power(limit);
    if (ch.u_set * ch.i_set > ch.p_limit) {
        ch_set_current(ch.p_limit / ch.u_set);
    }
}

bool ch_is_voltage_limit_exceeded(float u) {
    return ch_round_voltage(u) > ch_round_voltage(ch.u_limit);
}

bool ch_is_current_limit_exceeded(float i) {
    return ch_round_current(i) > ch_round_current(ch.i_limit);
}

bool ch_is_power_limit_exceeded(float u, float i) {
    return u * i > ch.p_limit;
}

////////////////////////////////////////////////////////////////////////////////
// Protections

void ch_set_ovp_state(bool state) {
    ch.ovp.state = state;
}

void ch_set_ovp_type(uint8_t type) {
    ch.ovp_type = type;
}

void ch_set_ovp_level(float level) {
    ch.ovp.level = ch_round_voltage(level);
}

void ch_set_ovp_delay(float delay) {
    ch.ovp.delay = delay;
}

void ch_set_ocp_state(bool state) {
    ch.ocp.state = state;
}

void ch_set_ocp_delay(float delay) {
    ch.ocp.delay = delay;
}

void ch_set_opp_state(bool state) {
    ch.opp.state = state;
}

void ch_set_opp_level(float level) {
    ch.opp.level = ch_round_power(level);
}

void ch_set_opp_delay(float delay) {
    ch.opp.delay = delay;
}

void ch_set_otp_state(bool state) {
    ch.otp.state = state;
}

void ch_set_otp_level(float level) {
    ch.otp.level = level;
}

void ch_set_otp_delay(float delay) {
    ch.otp.delay = delay;
}

float ch_get_u_max_ovp_level(void) {
    return ch_rating()->U_MAX;
}

bool ch_is_tripped(void) {
    return ch.ovp.tripped || ch.ocp.tripped || ch.opp.tripped || ch.otp.tripped;
}

static void clear_protection(ch_protection_t *protection, uint16_t ques_bit) {
    protection->tripped = false;
    protection->alarmed = false;
    bb3_status_set_ques(CHANNEL_POWER, ques_bit, false);
}

void ch_clear_protection(void) {
    clear_protection(&ch.ovp, BB3_QUES_OVP);
    clear_protection(&ch.ocp, BB3_QUES_OCP);
    clear_protection(&ch.opp, BB3_QUES_OPP);
    clear_protection(&ch.otp, BB3_QUES_TEMP);
    cpl_on_clear_protection();
}

void ch_clear_otp(void) {
    if (ch.ovp.tripped || ch.ocp.tripped || ch.opp.tripped) {
        clear_protection(&ch.otp, BB3_QUES_TEMP);
    } else {
        ch_clear_protection();
    }
}

// remote programming (CH_RPROG_...), see ch_set_remote_programming
static bb3_scpi_error_t set_rprog(uint8_t rprog);

// BB3 getITrip: 0.1% lower trip level than I_SET, at least 0.5 mA (high range)
// or 5 uA (low range) lower, so OCP trips despite the rounding.
static float get_i_trip(void) {
    float diff = (100.0f - ch_params.OCP_TRIP_LEVEL_PERCENT) / 100.0f * ch.i_set;
    float min_diff = ch.current_range == CH_CURRENT_RANGE_HIGH ?
        ch_params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE :
        ch_params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE;
    if (diff < min_diff) {
        diff = min_diff;
    }
    return ch.i_set - diff;
}

static void protection_enter(ch_protection_t *protection, uint16_t ques_bit) {
    do_output_enable(false);

    ch_push_event(BB3_EVENT_TYPE_ERROR, protection == &ch.ovp ? "OVP tripped" :
        protection == &ch.ocp ? "OCP tripped" : protection == &ch.opp ? "OPP tripped" : "OTP tripped");

    protection->tripped = true;
    bb3_status_set_ques(CHANNEL_POWER, ques_bit, true);

    if (protection == &ch.ovp && ch.rprog == CH_RPROG_VOLTAGE) {
        set_rprog(CH_RPROG_OFF);
    }

    // ~DIB_FAULT for the other module of a coupled pair
    cpl_on_trip();
}

void ch_trip(uint32_t status_bits) {
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OVP_TRIPPED) && !ch.ovp.tripped) {
        protection_enter(&ch.ovp, BB3_QUES_OVP);
    }
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OCP_TRIPPED) && !ch.ocp.tripped) {
        protection_enter(&ch.ocp, BB3_QUES_OCP);
    }
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OPP_TRIPPED) && !ch.opp.tripped) {
        protection_enter(&ch.opp, BB3_QUES_OPP);
    }
    if ((status_bits & MODULE_ENUM_CHANNEL_STATUS_OTP_TRIPPED) && !ch.otp.tripped) {
        protection_enter(&ch.otp, BB3_QUES_TEMP);
    }
}

static void protection_check(ch_protection_t *protection, uint16_t ques_bit, bool state, bool condition, float delay) {
    if (state && ch.output_enabled && !ch.inhibited && condition) {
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
    bool u_rprog = ch.rprog == CH_RPROG_VOLTAGE;
    bool ovp_state = (u_rprog || ch.ovp.state) && !(ch.ovp_type == CH_OVP_TYPE_HW && !u_rprog);
    // the leader of a coupling checks its own measurement against its share of
    // the levels of the coupled channel
    float u_factor = cpl_u_factor();
    float i_factor = cpl_i_factor();
    bool ovp_condition = !ch.falling_edge && ch.u_mon.last * u_factor > ch.ovp.level;
    protection_check(&ch.ovp, BB3_QUES_OVP, ovp_state, ovp_condition, ch.ovp.delay - PROT_DELAY_CORRECTION);

    protection_check(&ch.ocp, BB3_QUES_OCP, ch.ocp.state, ch.i_mon.last * i_factor >= get_i_trip(), ch.ocp.delay - PROT_DELAY_CORRECTION);

    protection_check(&ch.opp, BB3_QUES_OPP, ch.opp.state, ch.u_mon.last * ch.i_mon.last * u_factor * i_factor > ch.opp.level, ch.opp.delay);
}

// BB3 TempSensorTemperature::protection_check: the output doesn't have to be
// on, a module that doesn't measure the temperature (NAN) doesn't trip
static void otp_check(void) {
    ch_protection_t *otp = &ch.otp;
    if (otp->state && !otp->tripped && !isnan(ch.temperature) && ch.temperature >= otp->level) {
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

void ch_set_remote_sense(bool enable) {
    if (enable && (!ch_is_ok() || !cpl_is_remote_sense_allowed())) {
        return;
    }
    ch.rsense_enabled = enable;
    hw_set_remote_sense(enable);
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_RSENS_ON, enable);
}

// What the switches select. Turning it on, the switch goes first, then the
// DAC goes to the full scale (the loop gets the lower of the two, so the set
// value is never exceeded). Turning it off, the DAC goes to the min first and
// the switch follows in ch_tick (rprog_switch), when the DAC tick has written
// the min (the switch is written at once, the DAC at the next DAC tick).
static uint8_t rprog_hw;
static uint32_t rprog_off_ms;

static void rprog_switch(void) {
    if (rprog_hw != ch.rprog && hw_tick_ms() - rprog_off_ms >= 2) {
        rprog_hw = ch.rprog;
        hw_set_remote_programming(rprog_hw);
    }
}

static uint8_t resource_rprog(uint8_t resource) {
    return resource == CH_RESOURCE_U ? CH_RPROG_VOLTAGE : CH_RPROG_CURRENT;
}

bool ch_is_rprog(uint8_t resource) {
    return ch.rprog == resource_rprog(resource);
}

static bb3_scpi_error_t set_rprog(uint8_t rprog) {
    uint8_t previous = ch.rprog;
    if (rprog == previous) {
        return 0;
    }

    if (rprog != CH_RPROG_OFF) {
        // the calibration sets the levels itself
        if (previous != CH_RPROG_OFF || cal_is_active()) {
            return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
        }
        if (!ch_is_ok()) {
            return CH_ERROR_CH1_FAULT_DETECTED;
        }
    }

    // as BB3, the run can't go on with the other source of the set value
    if (tr_is_armed_mode() && bb3_trigger_is_locked()) {
        bb3_trigger_abort();
    }

    ch.rprog = rprog;

    if (rprog == CH_RPROG_VOLTAGE) {
        rprog_hw = rprog;
        hw_set_remote_programming(rprog);
        // the voltage follows it
        ch_set_voltage_limit(ch_params.U_MAX);
        ch_set_ovp_level(ch_get_u_max_ovp_level());
        ch_set_ovp_state(true);
        ch_set_power_limit(ch_params.PTOT);
    } else if (rprog == CH_RPROG_CURRENT) {
        rprog_hw = rprog;
        hw_set_remote_programming(rprog);
        // the full scale of the fixed range, see ch_set_current_range_selection_mode
        ch_set_current_range_selection_mode(ch.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW ?
            CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW : CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH);
        ch_set_ocp_state(false);
    } else {
        if (previous == CH_RPROG_VOLTAGE) {
            ch_set_voltage(ch_params.U_MIN);
        } else {
            ch_set_current(ch_params.I_MIN);
        }
        rprog_off_ms = hw_tick_ms();
    }

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_RPROG_ON, rprog != CH_RPROG_OFF);

    char text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH + 1];
    snprintf(text, sizeof(text), "Remote %s prog. %sabled",
        (rprog | previous) == CH_RPROG_VOLTAGE ? "voltage" : "current", rprog != CH_RPROG_OFF ? "en" : "dis");
    ch_push_event(BB3_EVENT_TYPE_INFO, text);

    return 0;
}

bb3_scpi_error_t ch_set_remote_programming(uint8_t resource, bool on) {
    if (!on && !ch_is_rprog(resource)) {
        // the other value stays programmed
        return 0;
    }
    return set_rprog(on ? resource_rprog(resource) : CH_RPROG_OFF);
}

////////////////////////////////////////////////////////////////////////////////
// Current range selection

void ch_set_current_range_selection_mode(uint8_t mode) {
    ch.current_range_selection_mode = mode;

    // the set current stays lowered when the range is left
    if (mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW && ch.i_set > ch_params.I_LOW_RANGE_MAX) {
        ch.i_set = ch_params.I_LOW_RANGE_MAX;
    }

    ch_set_current(ch.i_set);

    // remote programming of the current (a fixed range): the current limit
    // and the current to the max of the range, the power limit to max
    if (ch.rprog == CH_RPROG_CURRENT) {
        ch_set_power_limit(ch_params.PTOT);
        ch_set_current_limit(ch_get_max_current_limit());
    } else {
        // the user's limit: lowered to 50 mA with ALWAYS_LOW, back when the
        // range selection is changed again
        apply_current_limit();
    }
}

void ch_set_current_range(uint8_t range) {
    if (range != ch.current_range) {
        ch.current_range = range;
        ch_apply_dacs();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Calibration enable

void ch_set_calibration_enabled(bool enable) {
    ch.cal_enabled = enable;
    ch_set_voltage(ch.u_set);
    ch_set_current(ch.i_set);
}

////////////////////////////////////////////////////////////////////////////////
// Measurement

// BB3 PowerChannel::Value::addMonValue
static void add_mon_value(ch_mon_t *mon, float value, float prec) {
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
    if (now - ch.last_mon_ms < MON_INTERVAL_MS) {
        return;
    }

    float u_frac, i_frac;
    if (!hw_read_mon(&u_frac, &i_frac)) {
        return;
    }
    ch.last_mon_ms = now;

    uint8_t range = mon_range();

    float u = u_frac * CH_U_MON_FULL_SCALE - voltage_gnd_offset();
    ch.u_mon_adc = u;
    if (is_voltage_calibration_enabled()) {
        u = cal_remap_adc(u, &ch.cal_conf.values[CH_CAL_VALUE_U]);
    }
    add_mon_value(&ch.u_mon, u, ch_get_voltage_resolution());

    float i = i_frac * ch_i_mon_full_scale(range) - range_gnd_offset(range);
    ch.i_mon_adc = i;
    if (is_current_calibration_enabled(range)) {
        i = cal_remap_adc(i, current_cal_value(range));
    }
    add_mon_value(&ch.i_mon, i, ch_get_current_resolution_of_range());

    protections_check();
}

////////////////////////////////////////////////////////////////////////////////

// BB3 DCP405 HW OVP handling: activated above the threshold, deactivated
// while the output discharges after the set voltage is lowered.
static void hw_ovp_tick(void) {
    // taken in every tick, one seen while the output is off doesn't count
    bool fault = hw_take_ovp_fault();

    if (!ch.output_enabled || ch.inhibited) {
        return;
    }

    // The comparator fired, also a short pulse (except at its wake-up): the
    // hardware has cleared the output enable and fired the crowbar, the output
    // is off.
    bool waking_up = ch.hw_ovp_active && hw_tick_us() - ch.hw_ovp_active_us < HW_OVP_WAKE_UP_IGNORE_US;
    if (fault && is_hw_ovp_enabled() && !waking_up) {
        protection_enter(&ch.ovp, BB3_QUES_OVP);
        return;
    }

    if (ch.falling_edge) {
        ch.falling_edge =
            (int32_t)(ch.falling_edge_timeout_ms - hw_tick_ms()) > 0 ||
            ch.falling_edge_prev_u_mon > ch.u_mon.last ||
            ch.u_mon.last > cpl_share_u(ch.u_set) * (1.0f + FALLING_EDGE_OVP_PERCENTAGE / 100.0f);
        if (ch.falling_edge) {
            ch.falling_edge_prev_u_mon = ch.u_mon.last;
        }
    }

    if (!ch.falling_edge && is_hw_ovp_enabled() && is_over_hw_ovp_threshold()) {
        // after the ramp of the output enable
        if (!ch.hw_ovp_active && !ch.oe_ramp_pending && !ch.oe_ramp_settling && is_u_dac_over_hw_ovp_threshold()) {
            set_hw_ovp_active(true);
        }
    } else {
        set_hw_ovp_active(false);
    }
}

void ch_tick(void) {
    range_off_tick();

    bool power_ok = hw_is_power_good();
    if (power_ok != ch.power_ok) {
        ch.power_ok = power_ok;
        // BB3+ reports the fault from the QUES bit (-260 Fault detected)
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_FAULT, !power_ok);
    }
    rprog_switch();
    if (!ch_is_ok()) {
        if (ch.output_enabled) {
            do_output_enable(false);
        }
        // turned on again by the user after the fault, as the output
        set_rprog(CH_RPROG_OFF);
        return;
    }

    float temperature;
    ch.temperature = hw_read_temperature(&temperature) ? temperature : NAN;
    otp_check();

    measure();
    dp_tick();

    bool rpol = hw_is_rsense_error();
    if (rpol != ch.rpol) {
        ch.rpol = rpol;
        bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_RPOL, rpol);
    }
    if (rpol && ch.output_enabled) {
        do_output_enable(false);
        ch_push_event(BB3_EVENT_TYPE_ERROR, "Remote sense reverse polarity detected");
    }

    if (ch.output_enabled && !ch.inhibited) {
        set_cv_mode(hw_is_cv_active());
        set_cc_mode(hw_is_cc_active());
    }

    hw_ovp_tick();

    cpl_tick();

    // after cpl_tick: the DACs the leader of a coupling writes at the same
    // sync pulse stay at the off values
    oe_ramp_tick();

    tr_tick();
}

////////////////////////////////////////////////////////////////////////////////
// ADC rates

// the ADS131A04 OSR values, slowest rate first
static const uint16_t mon_osr_values[CH_MON_NUM_RATES] = { 4096, 2048, 1024, 800, 768, 512, 400, 384, 256, 200, 192, 128, 96, 64, 48, 32 };
// the slowest rate is the default (streams.c chooses the rates from it up)
_Static_assert(CH_MON_READING_RATE_DEFAULT == CH_MON_F_MOD / 4096, "the default ADC rate is the slowest one");

uint32_t ch_mon_rate(uint8_t index) {
    return CH_MON_F_MOD / mon_osr_values[index];
}

double ch_mon_exact_rate(uint32_t rate) {
    for (uint8_t i = 0; i < CH_MON_NUM_RATES; i++) {
        if (ch_mon_rate(i) == rate) {
            return (double)CH_MON_F_MOD / mon_osr_values[i];
        }
    }
    return 0;
}

////////////////////////////////////////////////////////////////////////////////

const char *ch_get_mode_str(void) {
    if (ch.cv_mode) {
        return "CV";
    }
    if (ch.cc_mode) {
        return "CC";
    }
    return "UR";
}

////////////////////////////////////////////////////////////////////////////////

void ch_reset(void) {
    if (ch.output_enabled) {
        do_output_enable(false);
    }

    ch_clear_protection();

    ch_set_remote_sense(false);
    set_rprog(CH_RPROG_OFF);

    ch.ovp.state = ch_params.OVP_DEFAULT_STATE;
    ch.ovp_type = CH_OVP_TYPE_HW;
    ch.ovp.delay = ch_params.OVP_DEFAULT_DELAY;
    ch.ovp.level = ch_params.U_MAX;
    ch.ocp.state = ch_params.OCP_DEFAULT_STATE;
    ch.ocp.delay = ch_params.OCP_DEFAULT_DELAY;
    ch.opp.state = ch_params.OPP_DEFAULT_STATE;
    ch.opp.delay = ch_params.OPP_DEFAULT_DELAY;
    ch.opp.level = ch_params.OPP_DEFAULT_LEVEL;
    ch.otp.state = CH_OTP_DEFAULT_STATE;
    ch.otp.delay = CH_OTP_DEFAULT_DELAY;
    ch.otp.level = CH_OTP_DEFAULT_LEVEL;

    ch.current_range = CH_CURRENT_RANGE_HIGH;
    ch.current_range_selection_mode = CH_CURRENT_RANGE_SELECTION_USE_BOTH;

    ch.u_step = ch_params.U_DEF_STEP;
    ch.i_step = ch_params.I_DEF_STEP;
    ch.u_limit = ch_params.U_MAX;
    ch.i_limit = ch_params.I_MAX;
    ch.i_limit_user = ch_params.I_MAX;
    ch.p_limit = ch_round_power(ch_params.PTOT);

    // CAL:STAT ON if the calibration data exists
    ch.cal_enabled = ch_is_calibration_exists();

    ch_set_voltage(ch_params.U_MIN);
    ch_set_current(ch_params.I_MIN);

    tr_reset();

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_OE_OFF, true);
}

void ch_init(void) {
    memset(&ch, 0, sizeof(ch));
    ch.temperature = NAN;
    ch.test_ok = hw_is_test_ok();
    ch.power_ok = hw_is_power_good();
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_FAULT, !ch.power_ok);

    bool cal_enabled = cal_init();

    // the trigger is set up (tr_init in protocol_init), ch_reset aborts it
    ch_reset();

    // the calibration enabled flag saved with the calibration (CAL:STATe)
    if (ch.cal_enabled && !cal_enabled) {
        ch_set_calibration_enabled(false);
    }
}
