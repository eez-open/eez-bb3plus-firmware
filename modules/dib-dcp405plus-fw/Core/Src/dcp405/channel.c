#include "channel.h"
#include "dib_fields.h"

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-dib-module.h"

#include "field_stream.h"

#include <math.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Parameters, from the Power channel in the module metadata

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

// DAC full scale
#define DAC_MAX 65535.0f

// measurement window, the ADC samples are averaged over it
#define MON_INTERVAL_MS 1

// the current set when the output is off, to prevent both CC and CV LEDs on
#define CURRENT_WHEN_CHANNEL_IS_OFF 0.002f

#define CURRENT_AUTO_RANGE_SWITCHING_DELAY_MS 5

// error (BB3 EXTERNAL_VOLTAGE_ON_CHn_DETECTED) if the output is enabled with
// this voltage on it
#define ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF 40.0f

// HW OVP is activated only above this set voltage
#define HW_OVP_VOLTAGE_THRESHOLD 1.0f

// after the set voltage is lowered, HW OVP is deactivated (and SW OVP doesn't
// trip) while the output discharges
#define FALLING_EDGE_OVP_PERCENTAGE 2.0f
#define FALLING_EDGE_HW_OVP_DELAY_MS 2
#define FALLING_EDGE_SW_OVP_DELAY_MS 5

// The protections are checked once per measurement window, this is subtracted
// from the OVP and OCP delays to correct the error (BB3 PROT_DELAY_CORRECTION).
#ifndef DCP405_SIMULATOR
#define PROT_DELAY_CORRECTION 0.002f
#else
#define PROT_DELAY_CORRECTION -0.002f
#endif

////////////////////////////////////////////////////////////////////////////////

static float round_prec(float value, float prec) {
    return roundf(value / prec) * prec;
}

static float remap(float x, float x1, float y1, float x2, float y2) {
    return y1 + (x - x1) * (y2 - y1) / (x2 - x1);
}

static uint16_t to_dac(float value, float max) {
    float dac = remap(value, 0.0f, 0.0f, max, DAC_MAX);
    if (dac < 0.0f) {
        return 0;
    }
    if (dac > DAC_MAX) {
        return (uint16_t)DAC_MAX;
    }
    return (uint16_t)(dac + 0.5f);
}

void ch_set_ques_bits(uint16_t mask, bool on) {
    bb3p_status_set_ques(0, mask, on);
}

void ch_set_oper_bits(uint16_t mask, bool on) {
    bb3p_status_set_oper(0, mask, on);
}

#define set_ques_bits ch_set_ques_bits
#define set_oper_bits ch_set_oper_bits

////////////////////////////////////////////////////////////////////////////////
// Resolution

float ch_get_voltage_resolution(void) {
    return cal_is_calibrating() ? ch_params.U_RESOLUTION_DURING_CALIBRATION : ch_params.U_RESOLUTION;
}

static bool is_micro_amper_allowed(void) {
    return ch.current_range_selection_mode != CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH;
}

float ch_get_current_resolution(float value) {
    bool calibrating = cal_is_calibrating();
    float prec = calibrating ? ch_params.I_RESOLUTION_DURING_CALIBRATION : ch_params.I_RESOLUTION;
    if (!isnan(value) && value <= ch_params.I_LOW_RANGE_MAX && is_micro_amper_allowed()) {
        prec = calibrating ? ch_params.I_LOW_RESOLUTION_DURING_CALIBRATION : ch_params.I_LOW_RESOLUTION;
    }
    return prec;
}

float ch_get_current_resolution_of_range(void) {
    bool calibrating = cal_is_calibrating();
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

// current range set on the hardware: the selected one while the output is
// enabled, the high range while it is off
static uint8_t hw_current_range(void) {
    return ch.output_enabled ? ch.current_range : CH_CURRENT_RANGE_HIGH;
}

static float range_max(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? ch_params.I_LOW_RANGE_MAX : ch_params.I_MAX;
}

static float range_dac_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_DAC_FULL_SCALE / 100.0f : CH_I_DAC_FULL_SCALE;
}

static float range_mon_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_MON_FULL_SCALE / 100.0f : CH_I_MON_FULL_SCALE;
}

static float range_gnd_offset(uint8_t range) {
#ifndef DCP405_SIMULATOR
    return range == CH_CURRENT_RANGE_LOW ? ch_params.CURRENT_GND_OFFSET / 100.0f : ch_params.CURRENT_GND_OFFSET;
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

static void set_hw_current_range(uint8_t range) {
    hw_set_current_range(range);

    if (range_history_count > 0 && range_history[range_history_count - 1].range == range) {
        return;
    }
    if (range_history_count == RANGE_HISTORY_SIZE) {
        memmove(range_history, range_history + 1, (RANGE_HISTORY_SIZE - 1) * sizeof(range_history[0]));
        range_history_count--;
    }
    range_history[range_history_count].seq = hw_mon_write_seq();
    range_history[range_history_count].range = range;
    range_history_count++;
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

float ch_get_dual_range_max(void) {
    return range_max(ch.current_range);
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
#ifndef DCP405_SIMULATOR
    value += ch_params.VOLTAGE_GND_OFFSET;
#endif
    return value;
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
        *scale = range_mon_full_scale(range) / CH_MON_RAW_MAX;
        *offset = -range_gnd_offset(range);
        if (is_current_calibration_enabled(range)) {
            cal = current_cal_value(range);
        }
    }

    if (cal) {
        if (cal->num_points > 2) {
            // cal_remap_adc is piecewise linear
            return false;
        }
        // cal_remap_adc with two points
        const ch_cal_point_t *p1 = &cal->points[0];
        const ch_cal_point_t *p2 = &cal->points[1];
        if (p1->adc != p2->adc) {
            float s = (p2->value - p1->value) / (p2->adc - p1->adc);
            *offset = p1->value + (*offset - p1->adc) * s;
            *scale *= s;
        }
    }

    return true;
}

float ch_mon_raw_to_value(uint8_t resource, uint32_t seq, float raw) {
    if (resource == CH_RESOURCE_U) {
        float u = raw * CH_U_MON_FULL_SCALE / CH_MON_RAW_MAX - voltage_gnd_offset();
        if (is_voltage_calibration_enabled()) {
            u = cal_remap_adc(u, &ch.cal_conf.values[CH_CAL_VALUE_U]);
        }
        return u;
    }

    uint32_t end_seq;
    bool has_end;
    uint8_t range = range_at(seq, &end_seq, &has_end);
    float i = raw * range_mon_full_scale(range) / CH_MON_RAW_MAX - range_gnd_offset(range);
    if (is_current_calibration_enabled(range)) {
        i = cal_remap_adc(i, current_cal_value(range));
    }
    return i;
}

////////////////////////////////////////////////////////////////////////////////
// Output

float ch_voltage_to_dac(float value) {
    return remap(get_calibrated_voltage(value), 0.0f, 0.0f, CH_U_DAC_FULL_SCALE, DAC_MAX);
}

float ch_current_to_dac(float value, uint8_t range) {
    return remap(get_calibrated_current(value, range), 0.0f, 0.0f, range_dac_full_scale(range), DAC_MAX);
}

uint16_t ch_dac_clamp(float dac) {
    if (dac < 0.0f) {
        return 0;
    }
    if (dac > DAC_MAX) {
        return (uint16_t)DAC_MAX;
    }
    return (uint16_t)(dac + 0.5f);
}

void ch_apply_dacs(void) {
    if (ch.output_enabled && !ch.inhibited) {
        if (!ch.transient_dac[CH_RESOURCE_U]) {
            hw_set_u_dac(to_dac(get_calibrated_voltage(ch.u_set), CH_U_DAC_FULL_SCALE));
        }
        if (!ch.transient_dac[CH_RESOURCE_I]) {
            hw_set_i_dac(to_dac(get_calibrated_current(ch.i_set, ch.current_range), range_dac_full_scale(ch.current_range)));
        }
    } else {
        hw_set_u_dac(0);
        hw_set_i_dac(to_dac(get_calibrated_current(CURRENT_WHEN_CHANNEL_IS_OFF, CH_CURRENT_RANGE_HIGH), CH_I_DAC_FULL_SCALE));
    }
    set_hw_current_range(hw_current_range());
}

static bool is_hw_ovp_enabled(void) {
    return ch.ovp.state && ch.ovp_type == CH_OVP_TYPE_HW && !ch.rprog_enabled;
}

static bool is_over_hw_ovp_threshold(void) {
    return ch.u_set > HW_OVP_VOLTAGE_THRESHOLD;
}

static void set_hw_ovp_active(bool active) {
    if (active != ch.hw_ovp_active) {
        ch.hw_ovp_active = active;
        hw_set_ovp_enable(active);
    }
}

static void reset_mon(ch_mon_t *mon) {
    memset(mon, 0, sizeof(*mon));
}

static void set_cv_mode(bool cv) {
    if (cv != ch.cv_mode) {
        ch.cv_mode = cv;
        set_oper_bits(CH_OPER_CV, cv);
        set_ques_bits(CH_QUES_CURR, cv);
    }
}

static void set_cc_mode(bool cc) {
    if (cc != ch.cc_mode) {
        ch.cc_mode = cc;
        set_oper_bits(CH_OPER_CC, cc);
        set_ques_bits(CH_QUES_VOLT, cc);
    }
}

static void do_output_enable(bool enable) {
    if (enable) {
        set_hw_ovp_active(false);
        ch.output_enabled = true;
        hw_set_output_enable(true);
        ch.falling_edge = false;
        ch_apply_dacs();
        if (is_hw_ovp_enabled() && is_over_hw_ovp_threshold()) {
            // OVP has to be enabled after the OE activation
            set_hw_ovp_active(true);
        }
    } else {
        // OVP has to be disabled before the OE deactivation
        set_hw_ovp_active(false);
        ch.output_enabled = false;
        hw_set_u_dac(0);
        hw_set_i_dac(to_dac(get_calibrated_current(CURRENT_WHEN_CHANNEL_IS_OFF, CH_CURRENT_RANGE_HIGH), CH_I_DAC_FULL_SCALE));
        hw_set_output_enable(false);
        set_hw_current_range(CH_CURRENT_RANGE_HIGH);

        reset_mon(&ch.u_mon);
        reset_mon(&ch.i_mon);

        set_cv_mode(false);
        set_cc_mode(false);
    }

    set_oper_bits(CH_OPER_OE_OFF, !enable);

    // the output enable is latched by the DIB SYNC pulse
    ch.dib_sync_request = true;

    if (!enable) {
        cal_on_output_disabled();
        tr_on_output_disabled();
    }
}

void ch_push_event(uint8_t type, const char *text) {
    bb3p_status_push_event(type, 0, text);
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
                ch.dib_sync_request = true;
            }
        }
    }
}

void ch_all_outputs_off(void) {
    if (ch.inhibited) {
        ch.output_enabled = false;
        ch.dib_sync_request = true;
        return;
    }
    if (ch.output_enabled) {
        do_output_enable(false);
    }
}

bool ch_is_ok(void) {
    return ch.power_ok && ch.test_ok;
}

int ch_test_output_enable(bool enable) {
    if (enable == ch.output_enabled) {
        return 0;
    }

    if (ch.output_enabled) {
        if (cal_is_calibrating()) {
            return CH_ERROR_CAL_OUTPUT_DISABLED;
        }
    } else {
        if (!ch_is_ok()) {
            return CH_ERROR_CH1_FAULT_DETECTED;
        }

        if (ch_is_tripped()) {
            return CH_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
        }

        if (ch.u_mon.avg > ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF) {
            return CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED;
        }

        // BB3 aborts the initiated trigger, the trigger in progress can't be
        // changed
        if (
            (ch.trigger_mode[CH_RESOURCE_U] != CH_TRIGGER_MODE_FIXED || ch.trigger_mode[CH_RESOURCE_I] != CH_TRIGGER_MODE_FIXED) &&
            ch.trigger_state == CH_TRIGGER_STATE_EXECUTING &&
            !tr_is_running()
        ) {
            return CH_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
        }
    }

    return 0;
}

int ch_output_enable(bool enable) {
    if (ch.inhibited) {
        // the hardware output is enabled when the inhibit is released
        if (enable && !ch.output_enabled) {
            int err = ch_test_output_enable(true);
            if (err) {
                return err;
            }
        }
        ch.output_enabled = enable;
        return 0;
    }

    int err = ch_test_output_enable(enable);
    if (err) {
        return err;
    }
    if (enable != ch.output_enabled) {
        do_output_enable(enable);
    }
    return 0;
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
    if (!cal_is_calibrating()) {
        value = ch_round_voltage(value);
    }
    do_set_voltage(value);
}

static void do_set_current(float value) {
    if (!cal_is_calibrating()) {
        if (ch.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_USE_BOTH) {
            ch.current_range = value > ch_params.I_LOW_RANGE_MAX ? CH_CURRENT_RANGE_HIGH : CH_CURRENT_RANGE_LOW;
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
    if (!cal_is_calibrating()) {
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

void ch_set_voltage_limit(float limit) {
    ch.u_limit = ch_round_voltage(limit);
    if (ch.u_set > ch.u_limit) {
        ch_set_voltage(ch.u_limit);
    }
}

float ch_get_max_current_limit(void) {
    float limit = ch.current_range_selection_mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW ? ch_params.I_LOW_RANGE_MAX : ch_params.I_MAX;
    return ch_round_current(limit);
}

void ch_set_current_limit(float limit) {
    limit = ch_round_current(limit);
    if (limit > ch_get_max_current_limit()) {
        limit = ch_get_max_current_limit();
    }
    ch.i_limit = limit;
    if (ch.i_set > ch.i_limit) {
        ch_set_current(ch.i_limit);
    }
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

float ch_get_u_max_ovp_level(void) {
    return ch_params.U_MAX;
}

bool ch_is_tripped(void) {
    return ch.ovp.tripped || ch.ocp.tripped || ch.opp.tripped;
}

static void clear_protection(ch_protection_t *protection, uint16_t ques_bit) {
    protection->tripped = false;
    protection->alarmed = false;
    set_ques_bits(ques_bit, false);
}

void ch_clear_protection(void) {
    clear_protection(&ch.ovp, CH_QUES_OVP);
    clear_protection(&ch.ocp, CH_QUES_OCP);
    clear_protection(&ch.opp, CH_QUES_OPP);
}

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

    ch_push_event(BB3P_EVENT_TYPE_ERROR, protection == &ch.ovp ? "OVP tripped" :
        protection == &ch.ocp ? "OCP tripped" : "OPP tripped");

    protection->tripped = true;
    set_ques_bits(ques_bit, true);

    if (protection == &ch.ovp && ch.rprog_enabled) {
        ch.rprog_enabled = false;
        hw_set_remote_programming(false);
        set_oper_bits(CH_OPER_RPROG_ON, false);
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
    // programming)
    bool ovp_state = (ch.rprog_enabled || ch.ovp.state) && !(ch.ovp_type == CH_OVP_TYPE_HW && !ch.rprog_enabled);
    bool ovp_condition = !ch.falling_edge && ch.u_mon.last > ch.ovp.level;
    protection_check(&ch.ovp, CH_QUES_OVP, ovp_state, ovp_condition, ch.ovp.delay - PROT_DELAY_CORRECTION);

    protection_check(&ch.ocp, CH_QUES_OCP, ch.ocp.state, ch.i_mon.last >= get_i_trip(), ch.ocp.delay - PROT_DELAY_CORRECTION);

    protection_check(&ch.opp, CH_QUES_OPP, ch.opp.state, ch.u_mon.last * ch.i_mon.last > ch.opp.level, ch.opp.delay);
}

////////////////////////////////////////////////////////////////////////////////
// Remote sense and programming

void ch_set_remote_sense(bool enable) {
    if (enable && !ch_is_ok()) {
        return;
    }
    ch.rsense_enabled = enable;
    hw_set_remote_sense(enable);
    set_oper_bits(CH_OPER_RSENS_ON, enable);
}

void ch_set_remote_programming(bool enable) {
    if (enable == ch.rprog_enabled) {
        return;
    }

    if (enable && !ch_is_ok()) {
        return;
    }

    ch.rprog_enabled = enable;

    if (enable) {
        ch_set_voltage_limit(ch_params.U_MAX);
        ch_set_voltage(ch_params.U_MAX);
        ch_set_ovp_level(ch_get_u_max_ovp_level());
        ch_set_ovp_state(true);
        ch_set_power_limit(ch_params.PTOT);
    }

    hw_set_remote_programming(enable);
    set_oper_bits(CH_OPER_RPROG_ON, enable);

    if (!enable) {
        ch_set_voltage(ch_params.U_MIN);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Current range selection

void ch_set_current_range_selection_mode(uint8_t mode) {
    ch.current_range_selection_mode = mode;

    if (mode == CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW) {
        if (ch.i_set > ch_params.I_LOW_RANGE_MAX) {
            ch.i_set = ch_params.I_LOW_RANGE_MAX;
        }
        if (ch.i_limit > ch_params.I_LOW_RANGE_MAX) {
            ch.i_limit = ch_params.I_LOW_RANGE_MAX;
        }
    }

    ch_set_current(ch.i_set);
}

void ch_set_auto_select_current_range(bool enable) {
    ch.auto_select_current_range = enable;
    if (!enable) {
        ch_set_current(ch.i_set);
    }
}

void ch_set_current_range(uint8_t range) {
    if (range != ch.current_range) {
        ch.current_range = range;
        ch_apply_dacs();
    }
}

static void auto_select_current_range(void) {
    if (cal_is_calibrating() || !ch.output_enabled || ch.inhibited || tr_is_running()) {
        ch.auto_range_check_ms = 0;
        return;
    }

    uint32_t now = hw_tick_ms();
    if (ch.auto_range_check_ms == 0) {
        ch.auto_range_check_ms = now;
        return;
    }

    if (now - ch.auto_range_check_ms <= CURRENT_AUTO_RANGE_SWITCHING_DELAY_MS) {
        return;
    }
    ch.auto_range_check_ms = now;

    if (!ch.auto_select_current_range || ch.current_range_selection_mode != CH_CURRENT_RANGE_SELECTION_USE_BOTH) {
        return;
    }

    if (ch.current_range == CH_CURRENT_RANGE_LOW) {
        if (ch.i_set > ch_params.I_LOW_RANGE_MAX && ch.cc_mode) {
            do_set_current(ch.i_set);
        }
    } else if (ch.i_mon.measured && ch.i_mon.last < ch_params.I_LOW_RANGE_MAX) {
        // the low range at its max current (I_SET is above it)
        ch.current_range = CH_CURRENT_RANGE_LOW;
        set_hw_current_range(CH_CURRENT_RANGE_LOW);
        hw_set_i_dac((uint16_t)DAC_MAX);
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

// force: the window ends now, not after MON_INTERVAL_MS
static void measure(bool force) {
    uint32_t now = hw_tick_ms();
    if (!force && now - ch.last_mon_ms < MON_INTERVAL_MS) {
        return;
    }

    float u_frac, i_frac;
    uint32_t num_samples;
    uint32_t end_seq;
    if (!hw_read_mon(&u_frac, &i_frac, &num_samples, &end_seq)) {
        return;
    }
    ch.last_mon_ms = now;

    uint8_t range = hw_current_range();

    float u = u_frac * CH_U_MON_FULL_SCALE - voltage_gnd_offset();
    ch.u_mon_adc = u;
    if (is_voltage_calibration_enabled()) {
        u = cal_remap_adc(u, &ch.cal_conf.values[CH_CAL_VALUE_U]);
    }
    add_mon_value(&ch.u_mon, u, ch_get_voltage_resolution());

    float i = i_frac * range_mon_full_scale(range) - range_gnd_offset(range);
    ch.i_mon_adc = i;
    if (is_current_calibration_enabled(range)) {
        i = cal_remap_adc(i, current_cal_value(range));
    }
    add_mon_value(&ch.i_mon, i, ch_get_current_resolution_of_range());

    // not rounded to the resolution
    fs_on_measurement(u, i, num_samples, end_seq);

    protections_check();
}

////////////////////////////////////////////////////////////////////////////////

// BB3 DCP405 HW OVP handling: activated above the threshold, deactivated
// while the output discharges after the set voltage is lowered.
static void hw_ovp_tick(void) {
    if (!ch.output_enabled || ch.inhibited) {
        return;
    }

    if (ch.falling_edge) {
        ch.falling_edge =
            (int32_t)(ch.falling_edge_timeout_ms - hw_tick_ms()) > 0 ||
            ch.falling_edge_prev_u_mon > ch.u_mon.last ||
            ch.u_mon.last > ch.u_set * (1.0f + FALLING_EDGE_OVP_PERCENTAGE / 100.0f);
        if (ch.falling_edge) {
            ch.falling_edge_prev_u_mon = ch.u_mon.last;
        }
    }

    if (!ch.falling_edge && is_hw_ovp_enabled() && is_over_hw_ovp_threshold()) {
        set_hw_ovp_active(true);
    } else {
        set_hw_ovp_active(false);
    }

    if (ch.hw_ovp_active && hw_is_ovp_fault()) {
        protection_enter(&ch.ovp, CH_QUES_OVP);
    }
}

void ch_tick(void) {
    bool power_ok = hw_is_power_good();
    if (power_ok != ch.power_ok) {
        ch.power_ok = power_ok;
        set_ques_bits(CH_QUES_FAULT, !power_ok);
        if (!power_ok) {
            ch_push_event(BB3P_EVENT_TYPE_ERROR, "Fault detected");
        }
    }
    if (!ch_is_ok()) {
        if (ch.output_enabled) {
            do_output_enable(false);
        }
        return;
    }

    float temperature;
    ch.temperature = hw_read_temperature(&temperature) ? temperature : NAN;

    measure(false);

    bool rpol = hw_is_rsense_error();
    if (rpol != ch.rpol) {
        ch.rpol = rpol;
        set_ques_bits(CH_QUES_RPOL, rpol);
    }
    if (rpol && ch.output_enabled) {
        do_output_enable(false);
        ch_push_event(BB3P_EVENT_TYPE_ERROR, "Remote sense reverse polarity detected");
    }

    if (ch.output_enabled && !ch.inhibited) {
        set_cv_mode(hw_is_cv_active());
        set_cc_mode(hw_is_cc_active());
    }

    hw_ovp_tick();

    auto_select_current_range();

    tr_tick();
}

void ch_measure_now(void) {
    if (ch_is_ok()) {
        measure(true);
    }
}

////////////////////////////////////////////////////////////////////////////////

float ch_get_power(void) {
    return ch_round_power(ch.u_mon.avg * ch.i_mon.avg);
}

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
    ch_set_remote_programming(false);

    ch.ovp.state = ch_params.OVP_DEFAULT_STATE;
    ch.ovp_type = CH_OVP_TYPE_HW;
    ch.ovp.delay = ch_params.OVP_DEFAULT_DELAY;
    ch.ovp.level = ch_params.U_MAX;
    ch.ocp.state = ch_params.OCP_DEFAULT_STATE;
    ch.ocp.delay = ch_params.OCP_DEFAULT_DELAY;
    ch.opp.state = ch_params.OPP_DEFAULT_STATE;
    ch.opp.delay = ch_params.OPP_DEFAULT_DELAY;
    ch.opp.level = ch_params.OPP_DEFAULT_LEVEL;

    ch.current_range = CH_CURRENT_RANGE_HIGH;
    ch.current_range_selection_mode = CH_CURRENT_RANGE_SELECTION_USE_BOTH;
    ch.auto_select_current_range = false;

    ch.u_step = ch_params.U_DEF_STEP;
    ch.i_step = ch_params.I_DEF_STEP;
    ch.u_limit = ch_params.U_MAX;
    ch.i_limit = ch_params.I_MAX;
    ch.p_limit = ch_round_power(ch_params.PTOT);

    // CAL:STAT ON if the calibration data exists
    ch.cal_enabled = ch_is_calibration_exists();

    ch_set_voltage(ch_params.U_MIN);
    ch_set_current(ch_params.I_MIN);

    tr_reset();

    set_oper_bits(CH_OPER_OE_OFF, true);
}

void ch_init(void) {
    memset(&ch, 0, sizeof(ch));
    ch.temperature = NAN;
    ch.test_ok = true;
    ch.power_ok = hw_is_power_good();
    set_ques_bits(CH_QUES_FAULT, !ch.power_ok);

    bool cal_enabled = cal_init();

    // GUI display view settings, only stored (not changed by *RST)
    dib_fields.ch_dv1_type = CH_DISPLAY_VALUE_VOLTAGE;
    dib_fields.ch_dv1_scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    dib_fields.ch_dv1_range = ch_params.U_MAX;
    dib_fields.ch_dv2_type = CH_DISPLAY_VALUE_CURRENT;
    dib_fields.ch_dv2_scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    dib_fields.ch_dv2_range = ch_params.I_MAX;
    dib_fields.ch_yt_view_rate = 0.1f;

    tr_init();

    fs_init();

    ch_reset();

    // the calibration enabled flag saved with the calibration (CAL:STATe)
    if (ch.cal_enabled && !cal_enabled) {
        ch_set_calibration_enabled(false);
    }
}
