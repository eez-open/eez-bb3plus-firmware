#include "dcp405.h"

#include <math.h>
#include <string.h>

#include "assets.h"
#include "channel.h"
#include "dib_fields.h"
#include "dib_scpi.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Comm protocol with BB3+: the frames and the custom fields are handled by the
// shared runtime (bb3p-dib-link.h, included at the end), this file provides
// what is specific to the module: the fields received from BB3+ are applied
// to the channel as the SCPI commands do (on_field_set), the channel state is
// copied to the fields (update_fields) and the power channel fields are put
// in every frame (put_fields).

// DCP405 has only one power channel
#define CHANNEL_INDEX 0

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

static uint32_t power_state_flags(void) {
    return
        (ch.output_enabled ? BB3P_POWER_STATE_OUTPUT_ENABLED : 0) |
        (ch.cv_mode ? BB3P_POWER_STATE_CV : 0) |
        (ch.cc_mode ? BB3P_POWER_STATE_CC : 0) |
        (ch.ovp.tripped ? BB3P_POWER_STATE_OVP_TRIPPED : 0) |
        (ch.ocp.tripped ? BB3P_POWER_STATE_OCP_TRIPPED : 0) |
        (ch.opp.tripped ? BB3P_POWER_STATE_OPP_TRIPPED : 0) |
        (ch.current_range == CH_CURRENT_RANGE_LOW ? BB3P_POWER_STATE_CURRENT_RANGE_LOW : 0) |
        (ch.rpol ? BB3P_POWER_STATE_RPOL : 0) |
        (ch.power_ok ? BB3P_POWER_STATE_POWER_OK : 0) |
        (ch.test_ok ? BB3P_POWER_STATE_TEST_OK : 0) |
        (cal_is_calibrating() ? BB3P_POWER_STATE_CALIBRATING : 0) |
        (ch_is_voltage_calibration_exists() ? BB3P_POWER_STATE_U_CAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_HIGH) ? BB3P_POWER_STATE_I_CAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_LOW) ? BB3P_POWER_STATE_I_LOW_CAL_EXISTS : 0) |
        (ch.inhibited ? BB3P_POWER_STATE_INHIBITED : 0) |
        (!isnan(ch.temperature) ? BB3P_POWER_STATE_TEMPERATURE_VALID : 0);
}

////////////////////////////////////////////////////////////////////////////////
// Fields received from BB3+ (the input-output fields, e.g. from the module
// GUI pages), applied as the SCPI commands do. The declared ranges are
// already applied, the limits that depend on the channel state are here.
// The value stored in the field is the one the channel took (the runtime
// sends it back to BB3+ if it differs from the received one). The display
// view fields (ch_dv*, ch_yt_view_rate) are only stored, they have no case.

static bool on_funcgen_field(uint16_t index, bb3p_field_value_t *value) {
    // the parameters are set directly (they come from the module, e.g. from
    // a profile), the waveform values are checked by INITiate
    uint8_t resource = index >= DIB_FIELD_CH_I_FUNC_WAVEFORM ? CH_RESOURCE_I : CH_RESOURCE_U;
    ch_funcgen_t *params = &ch.funcgen[resource];
    switch (index - (resource == CH_RESOURCE_I ? DIB_FIELD_CH_I_FUNC_WAVEFORM : DIB_FIELD_CH_U_FUNC_WAVEFORM)) {
    case 0: params->waveform = (uint8_t)value->i32; break;
    case 1: params->frequency = value->f; break;
    case 2: params->phase_shift = value->f; break;
    case 3: params->amplitude = value->f; break;
    case 4: params->offset = value->f; break;
    case 5: params->duty = value->f; break;
    }
    tr_funcgen_changed(resource);
    return true;
}

static bool on_field_set(uint16_t index, bb3p_field_value_t *value) {
    switch (index) {
    case DIB_FIELD_CH_U_SET:
        if (ch.rprog_enabled) {
            return false;
        }
        ch_set_voltage(clamp(value->f, ch_params.U_MIN, ch.u_limit));
        value->f = ch.u_set;
        return true;
    case DIB_FIELD_CH_I_SET:
        ch_set_current(clamp(value->f, ch_params.I_MIN, ch.i_limit));
        value->f = ch.i_set;
        return true;
    case DIB_FIELD_CH_U_STEP:
        ch_set_voltage_step(clamp(value->f, ch_params.U_MIN_STEP, ch_params.U_MAX_STEP));
        value->f = ch.u_step;
        return true;
    case DIB_FIELD_CH_I_STEP:
        ch_set_current_step(clamp(value->f, ch_params.I_MIN_STEP, ch_params.I_MAX_STEP));
        value->f = ch.i_step;
        return true;
    case DIB_FIELD_CH_U_LIMIT:
        ch_set_voltage_limit(clamp(value->f, ch_params.U_MIN, ch_params.U_MAX));
        value->f = ch.u_limit;
        return true;
    case DIB_FIELD_CH_I_LIMIT:
        ch_set_current_limit(clamp(value->f, ch_params.I_MIN, ch_get_max_current_limit()));
        value->f = ch.i_limit;
        return true;
    case DIB_FIELD_CH_P_LIMIT:
        if (ch.rprog_enabled) {
            return false;
        }
        ch_set_power_limit(clamp(value->f, 0, ch_params.PTOT));
        value->f = ch.p_limit;
        return true;
    case DIB_FIELD_CH_OVP_STATE:
        ch_set_ovp_state(value->b);
        value->b = ch.ovp.state;
        return true;
    case DIB_FIELD_CH_OVP_TYPE:
        ch_set_ovp_type(value->i32 ? CH_OVP_TYPE_HW : CH_OVP_TYPE_SW);
        value->i32 = ch.ovp_type;
        return true;
    case DIB_FIELD_CH_OVP_LEVEL:
        ch_set_ovp_level(clamp(value->f, ch.u_set, ch_params.U_MAX));
        value->f = ch.ovp.level;
        return true;
    case DIB_FIELD_CH_OVP_DELAY:
        ch_set_ovp_delay(clamp(value->f, ch_params.OVP_MIN_DELAY, ch_params.OVP_MAX_DELAY));
        value->f = ch.ovp.delay;
        return true;
    case DIB_FIELD_CH_OCP_STATE:
        ch_set_ocp_state(value->b);
        value->b = ch.ocp.state;
        return true;
    case DIB_FIELD_CH_OCP_DELAY:
        ch_set_ocp_delay(clamp(value->f, ch_params.OCP_MIN_DELAY, ch_params.OCP_MAX_DELAY));
        value->f = ch.ocp.delay;
        return true;
    case DIB_FIELD_CH_OPP_STATE:
        ch_set_opp_state(value->b);
        value->b = ch.opp.state;
        return true;
    case DIB_FIELD_CH_OPP_LEVEL:
        ch_set_opp_level(clamp(value->f, ch_params.OPP_MIN_LEVEL, ch_params.PTOT));
        value->f = ch.opp.level;
        return true;
    case DIB_FIELD_CH_OPP_DELAY:
        ch_set_opp_delay(clamp(value->f, ch_params.OPP_MIN_DELAY, ch_params.OPP_MAX_DELAY));
        value->f = ch.opp.delay;
        return true;
    case DIB_FIELD_CH_OUTPUT_ENABLE:
        // not changed on error (e.g. tripped protection), BB3+ gets the
        // state back
        ch_output_enable(value->b);
        value->b = ch.output_enabled;
        return true;
    case DIB_FIELD_CH_RSENSE:
        ch_set_remote_sense(value->b);
        value->b = ch.rsense_enabled;
        return true;
    case DIB_FIELD_CH_RPROG:
        ch_set_remote_programming(value->b);
        value->b = ch.rprog_enabled;
        return true;
    case DIB_FIELD_CH_CURRENT_RANGE_SELECTION:
        ch_set_current_range_selection_mode((uint8_t)value->i32);
        value->i32 = ch.current_range_selection_mode;
        return true;
    case DIB_FIELD_CH_AUTO_RANGE:
        ch_set_auto_select_current_range(value->b);
        value->b = ch.auto_select_current_range;
        return true;
    case DIB_FIELD_CH_CAL_ENABLED:
        if (value->b != ch.cal_enabled) {
            cal_set_state(value->b);
        }
        value->b = ch.cal_enabled;
        return true;
    case DIB_FIELD_CH_CLEAR_PROTECTION:
        // a command: the field stays 0
        if (value->b) {
            ch_clear_protection();
        }
        value->b = false;
        return true;
    // transient settings, the trigger modes can be changed only while the
    // trigger is idle (BB3 error 308 in the SCPI commands)
    case DIB_FIELD_CH_U_TRIGGER_MODE:
        tr_set_trigger_mode(CH_RESOURCE_U, (uint8_t)value->i32);
        value->i32 = ch.trigger_mode[CH_RESOURCE_U];
        return true;
    case DIB_FIELD_CH_I_TRIGGER_MODE:
        tr_set_trigger_mode(CH_RESOURCE_I, (uint8_t)value->i32);
        value->i32 = ch.trigger_mode[CH_RESOURCE_I];
        return true;
    case DIB_FIELD_CH_U_TRIGGER_LEVEL:
        ch.trigger_level[CH_RESOURCE_U] = value->f = clamp(value->f, ch_params.U_MIN, ch_params.U_MAX);
        return true;
    case DIB_FIELD_CH_I_TRIGGER_LEVEL:
        ch.trigger_level[CH_RESOURCE_I] = value->f = clamp(value->f, ch_params.I_MIN, ch_params.I_MAX);
        return true;
    case DIB_FIELD_CH_U_RAMP_DURATION:
        ch.ramp_duration[CH_RESOURCE_U] = value->f;
        return true;
    case DIB_FIELD_CH_I_RAMP_DURATION:
        ch.ramp_duration[CH_RESOURCE_I] = value->f;
        return true;
    case DIB_FIELD_CH_OUTPUT_DELAY:
        ch.output_delay = value->f;
        return true;
    case DIB_FIELD_CH_TRIGGER_OUTPUT_STATE:
        ch.trigger_output_state = value->b;
        return true;
    case DIB_FIELD_CH_TRIGGER_ON_LIST_STOP:
        ch.trigger_on_list_stop = (uint8_t)value->i32;
        return true;
    case DIB_FIELD_CH_DV1_RANGE:
    case DIB_FIELD_CH_DV2_RANGE:
        return value->f > 0;
    default:
        if (index >= DIB_FIELD_CH_U_FUNC_WAVEFORM && index <= DIB_FIELD_CH_I_FUNC_DUTY) {
            return on_funcgen_field(index, value);
        }
        return true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The channel state in the fields, before the runtime compares them with the
// values sent to BB3+

static void update_fields(void) {
    dib_fields.ch_u_set = reported_set_value(CH_RESOURCE_U);
    dib_fields.ch_i_set = reported_set_value(CH_RESOURCE_I);
    dib_fields.ch_u_step = ch.u_step;
    dib_fields.ch_i_step = ch.i_step;
    dib_fields.ch_u_limit = ch.u_limit;
    dib_fields.ch_i_limit = ch.i_limit;
    dib_fields.ch_p_limit = ch.p_limit;
    dib_fields.ch_ovp_state = ch.ovp.state;
    dib_fields.ch_ovp_type = ch.ovp_type;
    dib_fields.ch_ovp_level = ch.ovp.level;
    dib_fields.ch_ovp_delay = ch.ovp.delay;
    dib_fields.ch_ocp_state = ch.ocp.state;
    dib_fields.ch_ocp_delay = ch.ocp.delay;
    dib_fields.ch_opp_state = ch.opp.state;
    dib_fields.ch_opp_level = ch.opp.level;
    dib_fields.ch_opp_delay = ch.opp.delay;
    dib_fields.ch_output_enable = ch.output_enabled;
    dib_fields.ch_rsense = ch.rsense_enabled;
    dib_fields.ch_rprog = ch.rprog_enabled;
    dib_fields.ch_current_range_selection = ch.current_range_selection_mode;
    dib_fields.ch_auto_range = ch.auto_select_current_range;
    dib_fields.ch_cal_enabled = ch.cal_enabled;

    dib_fields.ch_u_trigger_mode = ch.trigger_mode[CH_RESOURCE_U];
    dib_fields.ch_i_trigger_mode = ch.trigger_mode[CH_RESOURCE_I];
    dib_fields.ch_u_trigger_level = ch.trigger_level[CH_RESOURCE_U];
    dib_fields.ch_i_trigger_level = ch.trigger_level[CH_RESOURCE_I];
    dib_fields.ch_u_ramp_duration = ch.ramp_duration[CH_RESOURCE_U];
    dib_fields.ch_i_ramp_duration = ch.ramp_duration[CH_RESOURCE_I];
    dib_fields.ch_output_delay = ch.output_delay;
    dib_fields.ch_trigger_output_state = ch.trigger_output_state;
    dib_fields.ch_trigger_on_list_stop = ch.trigger_on_list_stop;

    dib_fields.ch_u_func_waveform = ch.funcgen[CH_RESOURCE_U].waveform;
    dib_fields.ch_u_func_frequency = ch.funcgen[CH_RESOURCE_U].frequency;
    dib_fields.ch_u_func_phase_shift = ch.funcgen[CH_RESOURCE_U].phase_shift;
    dib_fields.ch_u_func_amplitude = ch.funcgen[CH_RESOURCE_U].amplitude;
    dib_fields.ch_u_func_offset = ch.funcgen[CH_RESOURCE_U].offset;
    dib_fields.ch_u_func_duty = ch.funcgen[CH_RESOURCE_U].duty;
    dib_fields.ch_i_func_waveform = ch.funcgen[CH_RESOURCE_I].waveform;
    dib_fields.ch_i_func_frequency = ch.funcgen[CH_RESOURCE_I].frequency;
    dib_fields.ch_i_func_phase_shift = ch.funcgen[CH_RESOURCE_I].phase_shift;
    dib_fields.ch_i_func_amplitude = ch.funcgen[CH_RESOURCE_I].amplitude;
    dib_fields.ch_i_func_offset = ch.funcgen[CH_RESOURCE_I].offset;
    dib_fields.ch_i_func_duty = ch.funcgen[CH_RESOURCE_I].duty;

    // output fields
    dib_fields.ch_status = (int32_t)power_state_flags();
    dib_fields.ch_u_mon = ch.u_mon.avg;
    dib_fields.ch_i_mon = ch.i_mon.avg;
    dib_fields.ch_p_mon = ch.u_mon.avg * ch.i_mon.avg;
    dib_fields.ch_temperature = ch.temperature;
    dib_fields.ch_i_max_limit = ch_get_max_current_limit();
    dib_fields.ch_channel_number = ch.abs_index + 1;
    // function generator frequency limit (BB3+ function generator page)
    dib_fields.ch_u_func_freq_max = tr_get_frequency_max();
    dib_fields.ch_i_func_freq_max = tr_get_frequency_max();
}

////////////////////////////////////////////////////////////////////////////////
// The power channel state and the trigger fields, in every frame

static void put_fields(bb3p_writer_t *writer, bb3p_link_t *link) {
    (void)link;

    BB3P_PowerState state;
    state.u_set = reported_set_value(CH_RESOURCE_U);
    state.i_set = reported_set_value(CH_RESOURCE_I);
    state.u_mon = ch.u_mon.avg;
    state.i_mon = ch.i_mon.avg;
    state.u_mon_last = ch.u_mon.last;
    state.i_mon_last = ch.i_mon.last;
    state.temperature = ch.temperature;
    state.flags = power_state_flags();
    state.ques_bits = ch.ques_bits;
    state.oper_bits = ch.oper_bits;
    bb3p_put_channel_field(writer, BB3P_FIELD_TAG_POWER_STATE, CHANNEL_INDEX, &state, sizeof(state));

    // trigger
    uint8_t trigger_flags = tr_is_armed() ? BB3P_TRIGGER_ARMED : 0;
    bb3p_put_field(writer, BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS, &trigger_flags, sizeof(trigger_flags));
    uint32_t finished = tr_get_finished_execution();
    bb3p_put_field(writer, BB3P_FIELD_TAG_TRIGGER_FINISHED, &finished, sizeof(finished));
    int16_t trigger_error = (int16_t)tr_get_init_error();
    bb3p_put_field(writer, BB3P_FIELD_TAG_TRIGGER_ERROR, &trigger_error, sizeof(trigger_error));

    uint32_t list_first_step;
    uint8_t list_num_points;
    if (tr_get_list_request(&list_first_step, &list_num_points)) {
        uint8_t request[sizeof(uint32_t) + sizeof(uint8_t)];
        memcpy(request, &list_first_step, sizeof(list_first_step));
        request[sizeof(uint32_t)] = list_num_points;
        bb3p_put_channel_field(writer, BB3P_FIELD_TAG_POWER_LIST_REQUEST, CHANNEL_INDEX, request, sizeof(request));
    }

    if (ch.dib_sync_request && bb3p_put_field(writer, BB3P_FIELD_TAG_DIB_SYNC_REQUEST, NULL, 0)) {
        ch.dib_sync_request = false;
    }

    uint16_t event;
    while (writer->pos + BB3P_FIELD_HEADER_SIZE + sizeof(uint8_t) + sizeof(event) <= writer->size && ch_pop_event(&event)) {
        bb3p_put_channel_field(writer, BB3P_FIELD_TAG_POWER_EVENT, CHANNEL_INDEX, &event, sizeof(event));
    }

    bb3p_put_field(writer, BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE, &global_vars.adc_sps_rate, sizeof(global_vars.adc_sps_rate));
}

////////////////////////////////////////////////////////////////////////////////
// The fields BB3+ sends to the module

static void on_power_channel_index(uint8_t channel, uint8_t abs_index) {
    if (channel == CHANNEL_INDEX) {
        ch.abs_index = abs_index;
    }
}

static void on_power_list_points(uint8_t channel, const uint8_t *points, uint32_t length) {
    if (channel == CHANNEL_INDEX) {
        tr_on_list_points(points, length);
    }
}

static const bb3p_link_callbacks_t callbacks = {
    .tick_ms = hw_tick_ms,
    .on_field_set = on_field_set,
    .update_fields = update_fields,
    .put_fields = put_fields,
    .on_reset = ch_reset,
    .on_inhibit = ch_set_inhibited,
    .on_all_outputs_off = ch_all_outputs_off,
    .on_datetime = datetime_set,
    .on_trigger_state = tr_set_trigger_state,
    .on_trigger_execution = tr_set_trigger_execution,
    .on_power_channel_index = on_power_channel_index,
    .on_power_list_points = on_power_list_points,
    // the ADC rate for the streams, before DIB_SYNC_ACK goes out in the next
    // frame: the streams armed by the frame start at the following pulse
    .on_streams_changed = fs_update_rate,
};

void protocol_init(void) {
    bb3p_link_init(&callbacks, assets, sizeof(assets));
}

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-dib-link.c"
