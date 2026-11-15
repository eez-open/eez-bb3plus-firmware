#include "dcp405.h"

#include <math.h>
#include <string.h>

#include "module_assets.h"
#include "channel.h"
#include "module_fields.h"
#include "module_scpi.h"
#include "streams.h"

////////////////////////////////////////////////////////////////////////////////
// Comm protocol with BB3+: the frames and the module fields are handled by the
// shared runtime (bb3-module.c), this file provides what is specific to the
// module: the fields received from BB3+ are applied to the channel
// (on_field_set) and the channel state is copied to the fields
// (update_fields). The rest (state, events, trigger, lists) is SCPI, see
// scpi.c and the status registers in the runtime.

// the default of the field ch_yt_view_rate (the YT view of the module pages)
#define YT_VIEW_RATE_DEFAULT 0.1f

static float clamp(float value, float min, float max) {
    if (isnan(value) || value < min) {
        return min;
    }
    if (value > max) {
        return max;
    }
    return value;
}

// Set value reported to BB3+: the value on the DAC while the function
// generator runs
static float reported_set_value(uint8_t resource) {
    float value;
    if (tr_get_funcgen_value(resource, &value)) {
        return value;
    }
    return resource == CH_RESOURCE_U ? ch.u_set : ch.i_set;
}

// ch_status, for the module GUI pages
static uint32_t status_flags(void) {
    return
        (ch.output_enabled ? CH_STATUS_OUTPUT_ENABLED : 0) |
        (ch.cv_mode ? CH_STATUS_CV : 0) |
        (ch.cc_mode ? CH_STATUS_CC : 0) |
        (ch.ovp.tripped ? CH_STATUS_OVP_TRIPPED : 0) |
        (ch.ocp.tripped ? CH_STATUS_OCP_TRIPPED : 0) |
        (ch.opp.tripped ? CH_STATUS_OPP_TRIPPED : 0) |
        (ch.current_range == CH_CURRENT_RANGE_LOW ? CH_STATUS_CURRENT_RANGE_LOW : 0) |
        (ch.rpol ? CH_STATUS_RPOL : 0) |
        (ch.power_ok ? CH_STATUS_POWER_OK : 0) |
        (ch.test_ok ? CH_STATUS_TEST_OK : 0) |
        (cal_is_active() ? CH_STATUS_CALIBRATING : 0) |
        (ch_is_voltage_calibration_exists() ? CH_STATUS_U_CAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_HIGH) ? CH_STATUS_I_CAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_LOW) ? CH_STATUS_I_LOW_CAL_EXISTS : 0) |
        (ch.inhibited ? CH_STATUS_INHIBITED : 0) |
        (!isnan(ch.temperature) ? CH_STATUS_TEMPERATURE_VALID : 0) |
        (ch.otp.tripped ? CH_STATUS_OTP_TRIPPED : 0);
}

////////////////////////////////////////////////////////////////////////////////
// Fields received from BB3+ (the input-output fields, from the module GUI
// pages and the profiles). The declared ranges are already applied, the
// limits that depend on the channel state are here. The value stored in the
// field is the one the channel took (the runtime sends it back to BB3+ if it
// differs from the received one). The display view fields (ch_dv*,
// ch_yt_view_rate) are only stored, they have no case.
//
// The field path doesn't make all the checks of the SCPI commands: for U and
// I the power limit and the trigger state (308) are checked by the module
// page (the max of the U and I inputs, the values shown read-only while the
// trigger runs). A power limit check here would also refuse a profile recall,
// which writes the fields one by one. The current range is refused here too
// while a transient mode runs (tr_is_current_range_locked): a profile recall
// aborts the trigger before it writes the fields.

// The function generator parameters of the resource, set directly, the
// waveform values are checked by INITiate.
static bool on_funcgen_field(uint8_t resource, uint16_t index, bb3_field_value_t *value) {
    bb3_waveform_params_t *params = &ch.funcgen[resource];
    switch (index) {
    case MODULE_FIELD_CH_U_FUNC_WAVEFORM:
    case MODULE_FIELD_CH_I_FUNC_WAVEFORM:
        params->waveform = (bb3_waveform_shape_t)value->i32;
        break;
    case MODULE_FIELD_CH_U_FUNC_FREQUENCY:
    case MODULE_FIELD_CH_I_FUNC_FREQUENCY:
        params->frequency = value->f;
        break;
    case MODULE_FIELD_CH_U_FUNC_PHASE_SHIFT:
    case MODULE_FIELD_CH_I_FUNC_PHASE_SHIFT:
        params->phase_shift = value->f;
        break;
    case MODULE_FIELD_CH_U_FUNC_AMPLITUDE:
    case MODULE_FIELD_CH_I_FUNC_AMPLITUDE:
        params->amplitude = value->f;
        break;
    case MODULE_FIELD_CH_U_FUNC_OFFSET:
    case MODULE_FIELD_CH_I_FUNC_OFFSET:
        params->offset = value->f;
        break;
    case MODULE_FIELD_CH_U_FUNC_DUTY:
    case MODULE_FIELD_CH_I_FUNC_DUTY:
        params->duty = value->f;
        break;
    }
    tr_funcgen_changed(resource);
    return true;
}

static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    if (index >= MODULE_FIELD_LINK_U_SET && index <= MODULE_FIELD_LINK_STATUS) {
        return cpl_on_link_field(index, value);
    }

    switch (index) {
    case MODULE_FIELD_CH_U_SET:
        if (ch_is_rprog(CH_RESOURCE_U)) {
            return false;
        }
        ch_set_voltage(clamp(value->f, ch_rating()->U_MIN, ch.u_limit));
        value->f = ch.u_set;
        return true;
    case MODULE_FIELD_CH_I_SET:
        if (ch_is_rprog(CH_RESOURCE_I)) {
            return false;
        }
        ch_set_current(clamp(value->f, ch_rating()->I_MIN, ch.i_limit));
        value->f = ch.i_set;
        return true;
    case MODULE_FIELD_CH_U_STEP:
        ch_set_voltage_step(clamp(value->f, ch_params.U_MIN_STEP, ch_params.U_MAX_STEP));
        value->f = ch.u_step;
        return true;
    case MODULE_FIELD_CH_I_STEP:
        ch_set_current_step(clamp(value->f, ch_params.I_MIN_STEP, ch_params.I_MAX_STEP));
        value->f = ch.i_step;
        return true;
    case MODULE_FIELD_CH_U_LIMIT:
        ch_set_voltage_limit(clamp(value->f, ch_rating()->U_MIN, ch_rating()->U_MAX));
        value->f = ch.u_limit;
        return true;
    // the limit the user set, saved in the profile: a recall can set it above
    // the max of the range selection (50 mA with the low range)
    case MODULE_FIELD_CH_I_LIMIT:
        ch_set_current_limit(clamp(value->f, ch_rating()->I_MIN, ch_rating()->I_MAX));
        value->f = ch.i_limit_user;
        return true;
    // the GUI shows and edits the limit in use, setting it sets the user's
    // limit
    case MODULE_FIELD_CH_I_LIMIT_IN_USE:
        ch_set_current_limit(clamp(value->f, ch_rating()->I_MIN, ch_get_max_current_limit()));
        value->f = ch.i_limit;
        return true;
    case MODULE_FIELD_CH_P_LIMIT:
        if (ch.rprog != CH_RPROG_OFF) {
            return false;
        }
        ch_set_power_limit(clamp(value->f, 0, ch_rating()->PTOT));
        value->f = ch.p_limit;
        return true;
    case MODULE_FIELD_CH_OVP_STATE:
        ch_set_ovp_state(value->b);
        value->b = ch.ovp.state;
        return true;
    case MODULE_FIELD_CH_OVP_TYPE:
        ch_set_ovp_type(value->i32 ? CH_OVP_TYPE_HW : CH_OVP_TYPE_SW);
        value->i32 = ch.ovp_type;
        return true;
    case MODULE_FIELD_CH_OVP_LEVEL:
        ch_set_ovp_level(clamp(value->f, ch.u_set, ch_rating()->U_MAX));
        value->f = ch.ovp.level;
        return true;
    case MODULE_FIELD_CH_OVP_DELAY:
        ch_set_ovp_delay(clamp(value->f, ch_params.OVP_MIN_DELAY, ch_params.OVP_MAX_DELAY));
        value->f = ch.ovp.delay;
        return true;
    case MODULE_FIELD_CH_OCP_STATE:
        ch_set_ocp_state(value->b);
        value->b = ch.ocp.state;
        return true;
    case MODULE_FIELD_CH_OCP_DELAY:
        ch_set_ocp_delay(clamp(value->f, ch_params.OCP_MIN_DELAY, ch_params.OCP_MAX_DELAY));
        value->f = ch.ocp.delay;
        return true;
    case MODULE_FIELD_CH_OPP_STATE:
        ch_set_opp_state(value->b);
        value->b = ch.opp.state;
        return true;
    case MODULE_FIELD_CH_OPP_LEVEL:
        ch_set_opp_level(clamp(value->f, ch_rating()->OPP_MIN_LEVEL, ch_rating()->PTOT));
        value->f = ch.opp.level;
        return true;
    case MODULE_FIELD_CH_OPP_DELAY:
        ch_set_opp_delay(clamp(value->f, ch_params.OPP_MIN_DELAY, ch_params.OPP_MAX_DELAY));
        value->f = ch.opp.delay;
        return true;
    case MODULE_FIELD_CH_OTP_STATE:
        ch_set_otp_state(value->b);
        value->b = ch.otp.state;
        return true;
    case MODULE_FIELD_CH_OTP_LEVEL:
        ch_set_otp_level(clamp(value->f, CH_OTP_MIN_LEVEL, CH_OTP_MAX_LEVEL));
        value->f = ch.otp.level;
        return true;
    case MODULE_FIELD_CH_OTP_DELAY:
        ch_set_otp_delay(clamp(value->f, CH_OTP_MIN_DELAY, CH_OTP_MAX_DELAY));
        value->f = ch.otp.delay;
        return true;
    case MODULE_FIELD_CH_OUTPUT_ENABLE:
        // not changed on error (e.g. tripped protection), BB3+ gets the
        // state back
        ch_output_enable(value->b);
        value->b = ch.output_enabled;
        return true;
    case MODULE_FIELD_CH_RSENSE:
        ch_set_remote_sense(value->b);
        value->b = ch.rsense_enabled;
        return true;
    // not changed on error (the other one is on), BB3+ gets the state back
    case MODULE_FIELD_CH_RPROG:
        ch_set_remote_programming(CH_RESOURCE_U, value->b);
        value->b = ch_is_rprog(CH_RESOURCE_U);
        return true;
    case MODULE_FIELD_CH_IPROG:
        ch_set_remote_programming(CH_RESOURCE_I, value->b);
        value->b = ch_is_rprog(CH_RESOURCE_I);
        return true;
    case MODULE_FIELD_CH_CURRENT_RANGE_SELECTION:
        // remote programming of the current: one of the fixed ranges, the
        // input is scaled to it. Only a profile recall changes it (after
        // ch_iprog), the page shows it read-only and SCPI refuses it.
        if (ch_is_rprog(CH_RESOURCE_I) && value->i32 == CH_CURRENT_RANGE_SELECTION_USE_BOTH) {
            return false;
        }
        if (tr_is_current_range_locked()) {
            return false;
        }
        ch_set_current_range_selection_mode((uint8_t)value->i32);
        value->i32 = ch.current_range_selection_mode;
        return true;
    case MODULE_FIELD_CH_CAL_ENABLED:
        if (value->b != ch.cal_enabled) {
            cal_set_state(value->b);
        }
        value->b = ch.cal_enabled;
        return true;
    case MODULE_FIELD_CH_CLEAR_PROTECTION:
        // a command: the field stays 0
        if (value->b) {
            ch_clear_protection();
        }
        value->b = false;
        return true;
    // transient settings, the trigger modes can be changed only while the
    // trigger is idle (error 308 in the SCPI commands, see "Trigger" in
    // docs/module_protocol.md)
    case MODULE_FIELD_CH_U_TRIGGER_MODE:
        tr_set_trigger_mode(CH_RESOURCE_U, (bb3_trigger_mode_t)value->i32);
        value->i32 = ch.trigger_mode[CH_RESOURCE_U];
        return true;
    case MODULE_FIELD_CH_I_TRIGGER_MODE:
        tr_set_trigger_mode(CH_RESOURCE_I, (bb3_trigger_mode_t)value->i32);
        value->i32 = ch.trigger_mode[CH_RESOURCE_I];
        return true;
    case MODULE_FIELD_CH_U_TRIGGER_LEVEL:
        ch.trigger_level[CH_RESOURCE_U] = value->f = clamp(value->f, ch_rating()->U_MIN, ch_rating()->U_MAX);
        return true;
    case MODULE_FIELD_CH_I_TRIGGER_LEVEL:
        ch.trigger_level[CH_RESOURCE_I] = value->f = clamp(value->f, ch_rating()->I_MIN, ch_rating()->I_MAX);
        return true;
    case MODULE_FIELD_CH_U_RAMP_DURATION:
        ch.ramp_duration[CH_RESOURCE_U] = value->f;
        return true;
    case MODULE_FIELD_CH_I_RAMP_DURATION:
        ch.ramp_duration[CH_RESOURCE_I] = value->f;
        return true;
    case MODULE_FIELD_CH_OUTPUT_DELAY:
        ch.output_delay = value->f;
        return true;
    case MODULE_FIELD_CH_TRIGGER_OUTPUT_STATE:
        ch.trigger_output_state = value->b;
        return true;
    case MODULE_FIELD_CH_TRIGGER_ON_LIST_STOP:
        // as TRIGger:SEQuence:EXIT:CONDition
        if (bb3_trigger_is_locked()) {
            return false;
        }
        ch.trigger_on_list_stop = (bb3_list_stop_t)value->i32;
        return true;
    case MODULE_FIELD_CH_U_FUNC_WAVEFORM:
    case MODULE_FIELD_CH_U_FUNC_FREQUENCY:
    case MODULE_FIELD_CH_U_FUNC_PHASE_SHIFT:
    case MODULE_FIELD_CH_U_FUNC_AMPLITUDE:
    case MODULE_FIELD_CH_U_FUNC_OFFSET:
    case MODULE_FIELD_CH_U_FUNC_DUTY:
        return on_funcgen_field(CH_RESOURCE_U, index, value);
    case MODULE_FIELD_CH_I_FUNC_WAVEFORM:
    case MODULE_FIELD_CH_I_FUNC_FREQUENCY:
    case MODULE_FIELD_CH_I_FUNC_PHASE_SHIFT:
    case MODULE_FIELD_CH_I_FUNC_AMPLITUDE:
    case MODULE_FIELD_CH_I_FUNC_OFFSET:
    case MODULE_FIELD_CH_I_FUNC_DUTY:
        return on_funcgen_field(CH_RESOURCE_I, index, value);
    case MODULE_FIELD_CH_DV1_RANGE:
    case MODULE_FIELD_CH_DV2_RANGE:
        return value->f > 0;
    default:
        return true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The channel state in the fields, before the runtime compares them with the
// values sent to BB3+

static void update_fields(void) {
    module_fields.ch_u_set = reported_set_value(CH_RESOURCE_U);
    module_fields.ch_i_set = reported_set_value(CH_RESOURCE_I);
    module_fields.ch_u_step = ch.u_step;
    module_fields.ch_i_step = ch.i_step;
    module_fields.ch_u_limit = ch.u_limit;
    module_fields.ch_i_limit = ch.i_limit_user;
    module_fields.ch_i_limit_in_use = ch.i_limit;
    module_fields.ch_p_limit = ch.p_limit;
    module_fields.ch_ovp_state = ch.ovp.state;
    module_fields.ch_ovp_type = ch.ovp_type;
    module_fields.ch_ovp_level = ch.ovp.level;
    module_fields.ch_ovp_delay = ch.ovp.delay;
    module_fields.ch_ocp_state = ch.ocp.state;
    module_fields.ch_ocp_delay = ch.ocp.delay;
    module_fields.ch_opp_state = ch.opp.state;
    module_fields.ch_opp_level = ch.opp.level;
    module_fields.ch_opp_delay = ch.opp.delay;
    module_fields.ch_otp_state = ch.otp.state;
    module_fields.ch_otp_level = ch.otp.level;
    module_fields.ch_otp_delay = ch.otp.delay;
    module_fields.ch_output_enable = ch.output_enabled;
    module_fields.ch_rsense = ch.rsense_enabled;
    module_fields.ch_rprog = ch_is_rprog(CH_RESOURCE_U);
    module_fields.ch_iprog = ch_is_rprog(CH_RESOURCE_I);
    module_fields.ch_current_range_selection = ch.current_range_selection_mode;
    module_fields.ch_cal_enabled = ch.cal_enabled;

    module_fields.ch_u_trigger_mode = ch.trigger_mode[CH_RESOURCE_U];
    module_fields.ch_i_trigger_mode = ch.trigger_mode[CH_RESOURCE_I];
    module_fields.ch_u_trigger_level = ch.trigger_level[CH_RESOURCE_U];
    module_fields.ch_i_trigger_level = ch.trigger_level[CH_RESOURCE_I];
    module_fields.ch_u_ramp_duration = ch.ramp_duration[CH_RESOURCE_U];
    module_fields.ch_i_ramp_duration = ch.ramp_duration[CH_RESOURCE_I];
    module_fields.ch_output_delay = ch.output_delay;
    module_fields.ch_trigger_output_state = ch.trigger_output_state;
    module_fields.ch_trigger_on_list_stop = ch.trigger_on_list_stop;

    module_fields.ch_u_func_waveform = ch.funcgen[CH_RESOURCE_U].waveform;
    module_fields.ch_u_func_frequency = ch.funcgen[CH_RESOURCE_U].frequency;
    module_fields.ch_u_func_phase_shift = ch.funcgen[CH_RESOURCE_U].phase_shift;
    module_fields.ch_u_func_amplitude = ch.funcgen[CH_RESOURCE_U].amplitude;
    module_fields.ch_u_func_offset = ch.funcgen[CH_RESOURCE_U].offset;
    module_fields.ch_u_func_duty = ch.funcgen[CH_RESOURCE_U].duty;
    module_fields.ch_i_func_waveform = ch.funcgen[CH_RESOURCE_I].waveform;
    module_fields.ch_i_func_frequency = ch.funcgen[CH_RESOURCE_I].frequency;
    module_fields.ch_i_func_phase_shift = ch.funcgen[CH_RESOURCE_I].phase_shift;
    module_fields.ch_i_func_amplitude = ch.funcgen[CH_RESOURCE_I].amplitude;
    module_fields.ch_i_func_offset = ch.funcgen[CH_RESOURCE_I].offset;
    module_fields.ch_i_func_duty = ch.funcgen[CH_RESOURCE_I].duty;

    // output fields
    module_fields.ch_status = (int32_t)status_flags();
    // the coupled channel on the leader of a coupling
    module_fields.ch_u_mon = cpl_u_mon(ch.u_mon.avg);
    module_fields.ch_i_mon = cpl_i_mon(ch.i_mon.avg);
    module_fields.ch_p_mon = module_fields.ch_u_mon * module_fields.ch_i_mon;
    module_fields.ch_temperature = ch.temperature;
    module_fields.ch_i_max_limit = ch_get_max_current_limit();
    // the ranges of the page inputs: the coupled channel on the leader
    module_fields.ch_u_max = ch_rating()->U_MAX;
    module_fields.ch_p_max = ch_rating()->PTOT;
    // function generator frequency limit (BB3+ function generator page)
    module_fields.ch_u_func_freq_max = tr_get_frequency_max();
    module_fields.ch_i_func_freq_max = tr_get_frequency_max();
}

////////////////////////////////////////////////////////////////////////////////

static const bb3_firmware_info_t firmware_info = BB3_FIRMWARE_INFO_INIT();

static BB3_FIELDS_STORAGE(module_fields_t, MODULE_NUM_FIELDS) fields_storage;
static uint8_t scpi_request_buf[MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint8_t scpi_response_buf[MODULE_SCPI_MAX_MESSAGE_SIZE];
static bb3_channel_status_t status_channels[DCP405_NUM_CHANNELS];
static bb3_status_event_t status_events[BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE];

static const bb3_callbacks_t callbacks = {
    .tick_ms = hw_tick_ms,
    .on_field_set = on_field_set,
    .update_fields = update_fields,
    .on_inhibit = ch_set_inhibited,
    .on_all_outputs_off = ch_all_outputs_off,
    .on_coupling = ch_set_coupling_role,
};

void protocol_init(void) {
    const bb3_config_t config = {
        .callbacks = &callbacks,
        .firmware_info = &firmware_info,
        .assets = assets,
        .assets_size = sizeof(assets),
        BB3_FIELDS_CONFIG(fields_storage),
    };
    bb3_init(&config);

    const bb3_scpi_config_t scpi_config = {
        .dispatch = module_scpi_dispatch,
        .request_buf = scpi_request_buf,
        .response_buf = scpi_response_buf,
        .max_message_size = MODULE_SCPI_MAX_MESSAGE_SIZE,
    };
    bb3_scpi_init(&scpi_config);

    bb3_status_init(status_channels, DCP405_NUM_CHANNELS, status_events, BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE);
    streams_init();

    // the display view settings of the module pages, only stored (not changed
    // by *RST)
    module_fields.ch_dv1_type = CH_DISPLAY_VALUE_VOLTAGE;
    module_fields.ch_dv1_scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    module_fields.ch_dv1_range = ch_params.U_MAX;
    module_fields.ch_dv2_type = CH_DISPLAY_VALUE_CURRENT;
    module_fields.ch_dv2_scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    module_fields.ch_dv2_range = ch_params.I_MAX;
    module_fields.ch_yt_view_rate = YT_VIEW_RATE_DEFAULT;
}
