#include "dcp405.h"

#include <math.h>
#include <string.h>

#include "module_assets.h"
#include "channel.h"
#include "hw.h"
#include "module_fields.h"
#include "module_scpi.h"
#include "streams.h"

////////////////////////////////////////////////////////////////////////////////
// Comm protocol with BB3+: the frames and the module fields are handled by the
// shared runtime (bb3-module.c), this file provides what is specific to the
// module: the fields received from BB3+ are applied to the channel
// (on_field_set), the module actions of the GUI pages are run (on_action) and
// the channel state is copied to the fields (update_fields). The rest (state,
// lists) is SCPI, see scpi.c. The runtime
// answers the status and trigger commands of BB3+ itself, with the callbacks
// below and the trigger callbacks of transient.c.

// the default of the field yt_view_rate (the YT view of the module pages)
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

// The status field, for the module GUI pages: the flags of the enum
// Channel_status of the project.
static uint32_t status_flags(void) {
    return
        (ch.output_enabled ? MODULE_ENUM_CHANNEL_STATUS_OUTPUT_ENABLED : 0) |
        (ch.cv_mode ? MODULE_ENUM_CHANNEL_STATUS_CV : 0) |
        (ch.cc_mode ? MODULE_ENUM_CHANNEL_STATUS_CC : 0) |
        (ch.ovp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OVP_TRIPPED : 0) |
        (ch.ocp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OCP_TRIPPED : 0) |
        (ch.opp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OPP_TRIPPED : 0) |
        (ch.current_range == CH_CURRENT_RANGE_LOW ? MODULE_ENUM_CHANNEL_STATUS_CURRENT_RANGE_LOW : 0) |
        (ch.rpol ? MODULE_ENUM_CHANNEL_STATUS_RPOL : 0) |
        (ch.power_ok ? MODULE_ENUM_CHANNEL_STATUS_POWER_OK : 0) |
        (ch.test_ok ? MODULE_ENUM_CHANNEL_STATUS_TEST_OK : 0) |
        (cal_is_active() ? MODULE_ENUM_CHANNEL_STATUS_CALIBRATING : 0) |
        (ch_is_voltage_calibration_exists() ? MODULE_ENUM_CHANNEL_STATUS_UCAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_HIGH) ? MODULE_ENUM_CHANNEL_STATUS_ICAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_LOW) ? MODULE_ENUM_CHANNEL_STATUS_ILOW_CAL_EXISTS : 0) |
        (ch.inhibited ? MODULE_ENUM_CHANNEL_STATUS_INHIBITED : 0) |
        (!isnan(ch.temperature) ? MODULE_ENUM_CHANNEL_STATUS_TEMPERATURE_VALID : 0) |
        (ch.otp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OTP_TRIPPED : 0);
}

////////////////////////////////////////////////////////////////////////////////
// Fields received from BB3+ (the input-output fields, from the module GUI
// pages and the profiles). The declared ranges are already applied, the
// limits that depend on the channel state are here. The value stored in the
// field is the one the channel took (the runtime sends it back to BB3+ if it
// differs from the received one). The display view fields (dv,
// yt_view_rate) are only stored, they have no case.
//
// The field path doesn't make all the checks of the SCPI commands: for U and
// I the power limit and the trigger state (308) are checked by the module
// page (the max of the U and I inputs, the values shown read-only while the
// trigger runs). A power limit check here would also refuse a profile recall,
// which writes the fields one by one. The current range is refused here too
// while a transient mode runs (tr_is_current_range_locked): a profile recall
// aborts the trigger before it writes the fields.

// The function generator parameters of the resource (u.funcgen, i.funcgen,
// the position of the member in the structure funcgen), set directly, the
// waveform values are checked by INITiate.
static bool on_funcgen_field(uint8_t resource, uint16_t member, bb3_field_value_t *value) {
    bb3_waveform_params_t *params = &ch.funcgen[resource];
    switch (member) {
    case MODULE_FUNCGEN_WAVEFORM:
        params->waveform = (bb3_waveform_shape_t)value->i32;
        break;
    case MODULE_FUNCGEN_FREQUENCY:
        params->frequency = value->f;
        break;
    case MODULE_FUNCGEN_PHASE_SHIFT:
        params->phase_shift = value->f;
        break;
    case MODULE_FUNCGEN_AMPLITUDE:
        params->amplitude = value->f;
        break;
    case MODULE_FUNCGEN_OFFSET:
        params->offset = value->f;
        break;
    case MODULE_FUNCGEN_DUTY:
        params->duty = value->f;
        break;
    }
    tr_funcgen_changed(resource);
    return true;
}

#define U_FUNCGEN_FIRST MODULE_FIELD_U(MODULE_U_FUNCGEN(0))
#define I_FUNCGEN_FIRST MODULE_FIELD_I(MODULE_I_FUNCGEN(0))

static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    if (index >= MODULE_FIELD_COUPLING_FIRST && index <= MODULE_FIELD_COUPLING_LAST) {
        return cpl_on_coupling_field(index, value);
    }
    if (index >= U_FUNCGEN_FIRST && index < U_FUNCGEN_FIRST + MODULE_FUNCGEN_NUM_FIELDS) {
        return on_funcgen_field(CH_RESOURCE_U, index - U_FUNCGEN_FIRST, value);
    }
    if (index >= I_FUNCGEN_FIRST && index < I_FUNCGEN_FIRST + MODULE_FUNCGEN_NUM_FIELDS) {
        return on_funcgen_field(CH_RESOURCE_I, index - I_FUNCGEN_FIRST, value);
    }

    switch (index) {
    case MODULE_FIELD_U(MODULE_U_SET):
        if (ch_is_rprog(CH_RESOURCE_U)) {
            return false;
        }
        ch_set_voltage(clamp(value->f, ch_rating()->U_MIN, ch.u_limit));
        value->f = ch.u_set;
        return true;
    case MODULE_FIELD_I(MODULE_I_SET):
        if (ch_is_rprog(CH_RESOURCE_I)) {
            return false;
        }
        ch_set_current(clamp(value->f, ch_rating()->I_MIN, ch.i_limit));
        value->f = ch.i_set;
        return true;
    case MODULE_FIELD_U(MODULE_U_STEP):
        ch_set_voltage_step(clamp(value->f, ch_params.U_MIN_STEP, ch_params.U_MAX_STEP));
        value->f = ch.u_step;
        return true;
    case MODULE_FIELD_I(MODULE_I_STEP):
        ch_set_current_step(clamp(value->f, ch_params.I_MIN_STEP, ch_params.I_MAX_STEP));
        value->f = ch.i_step;
        return true;
    case MODULE_FIELD_U(MODULE_U_LIMIT):
        ch_set_voltage_limit(clamp(value->f, ch_rating()->U_MIN, ch_rating()->U_MAX));
        value->f = ch.u_limit;
        return true;
    // the limit the user set, saved in the profile: a recall can set it above
    // the max of the range selection (50 mA with the low range)
    case MODULE_FIELD_I(MODULE_I_LIMIT):
        ch_set_current_limit(clamp(value->f, ch_rating()->I_MIN, ch_rating()->I_MAX));
        value->f = ch.i_limit_user;
        return true;
    // the GUI shows and edits the limit in use, setting it sets the user's
    // limit
    case MODULE_FIELD_I(MODULE_I_LIMIT_IN_USE):
        ch_set_current_limit(clamp(value->f, ch_rating()->I_MIN, ch_get_max_current_limit()));
        value->f = ch.i_limit;
        return true;
    case MODULE_FIELD_P(MODULE_P_LIMIT):
        if (ch.rprog != CH_RPROG_OFF) {
            return false;
        }
        ch_set_power_limit(clamp(value->f, 0, ch_rating()->PTOT));
        value->f = ch.p_limit;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_STATE):
        ch_set_ovp_state(value->b);
        value->b = ch.ovp.state;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_TYPE):
        ch_set_ovp_type(value->i32 ? CH_OVP_TYPE_HW : CH_OVP_TYPE_SW);
        value->i32 = ch.ovp_type;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_LEVEL):
        ch_set_ovp_level(clamp(value->f, ch.u_set, ch_rating()->U_MAX));
        value->f = ch.ovp.level;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_DELAY):
        ch_set_ovp_delay(clamp(value->f, ch_params.OVP_MIN_DELAY, ch_params.OVP_MAX_DELAY));
        value->f = ch.ovp.delay;
        return true;
    case MODULE_FIELD_OCP(MODULE_OCP_STATE):
        ch_set_ocp_state(value->b);
        value->b = ch.ocp.state;
        return true;
    case MODULE_FIELD_OCP(MODULE_OCP_DELAY):
        ch_set_ocp_delay(clamp(value->f, ch_params.OCP_MIN_DELAY, ch_params.OCP_MAX_DELAY));
        value->f = ch.ocp.delay;
        return true;
    case MODULE_FIELD_OPP(MODULE_OPP_STATE):
        ch_set_opp_state(value->b);
        value->b = ch.opp.state;
        return true;
    case MODULE_FIELD_OPP(MODULE_OPP_LEVEL):
        ch_set_opp_level(clamp(value->f, ch_rating()->OPP_MIN_LEVEL, ch_rating()->PTOT));
        value->f = ch.opp.level;
        return true;
    case MODULE_FIELD_OPP(MODULE_OPP_DELAY):
        ch_set_opp_delay(clamp(value->f, ch_params.OPP_MIN_DELAY, ch_params.OPP_MAX_DELAY));
        value->f = ch.opp.delay;
        return true;
    case MODULE_FIELD_OTP(MODULE_OTP_STATE):
        ch_set_otp_state(value->b);
        value->b = ch.otp.state;
        return true;
    case MODULE_FIELD_OTP(MODULE_OTP_LEVEL):
        ch_set_otp_level(clamp(value->f, CH_OTP_MIN_LEVEL, CH_OTP_MAX_LEVEL));
        value->f = ch.otp.level;
        return true;
    case MODULE_FIELD_OTP(MODULE_OTP_DELAY):
        ch_set_otp_delay(clamp(value->f, CH_OTP_MIN_DELAY, CH_OTP_MAX_DELAY));
        value->f = ch.otp.delay;
        return true;
    case MODULE_FIELD_OUTPUT_ENABLE:
        // not changed on error (e.g. tripped protection), BB3+ gets the
        // state back
        ch_output_enable(value->b);
        value->b = ch.output_enabled;
        return true;
    case MODULE_FIELD_RSENSE:
        ch_set_remote_sense(value->b);
        value->b = ch.rsense_enabled;
        return true;
    // not changed on error (the other one is on), BB3+ gets the state back
    case MODULE_FIELD_RPROG:
        ch_set_remote_programming(CH_RESOURCE_U, value->b);
        value->b = ch_is_rprog(CH_RESOURCE_U);
        return true;
    case MODULE_FIELD_IPROG:
        ch_set_remote_programming(CH_RESOURCE_I, value->b);
        value->b = ch_is_rprog(CH_RESOURCE_I);
        return true;
    case MODULE_FIELD_CURRENT_RANGE_SELECTION:
        // remote programming of the current: one of the fixed ranges, the
        // input is scaled to it. Only a profile recall changes it (after
        // iprog), the page shows it read-only and SCPI refuses it.
        if (ch_is_rprog(CH_RESOURCE_I) && value->i32 == CH_CURRENT_RANGE_SELECTION_USE_BOTH) {
            return false;
        }
        if (tr_is_current_range_locked()) {
            return false;
        }
        ch_set_current_range_selection_mode((uint8_t)value->i32);
        value->i32 = ch.current_range_selection_mode;
        return true;
    case MODULE_FIELD_CAL_ENABLED:
        if (value->b != ch.cal_enabled) {
            cal_set_state(value->b);
        }
        value->b = ch.cal_enabled;
        return true;
    // transient settings, the trigger modes can be changed only while the
    // trigger is idle (error 308 in the SCPI commands, see "Trigger" in
    // docs/module_protocol.md)
    case MODULE_FIELD_U(MODULE_U_TRIGGER_MODE):
        tr_set_trigger_mode(CH_RESOURCE_U, (bb3_trigger_mode_t)value->i32);
        value->i32 = ch.trigger_mode[CH_RESOURCE_U];
        return true;
    case MODULE_FIELD_I(MODULE_I_TRIGGER_MODE):
        tr_set_trigger_mode(CH_RESOURCE_I, (bb3_trigger_mode_t)value->i32);
        value->i32 = ch.trigger_mode[CH_RESOURCE_I];
        return true;
    case MODULE_FIELD_U(MODULE_U_TRIGGER_LEVEL):
        ch.trigger_level[CH_RESOURCE_U] = value->f = clamp(value->f, ch_rating()->U_MIN, ch_rating()->U_MAX);
        return true;
    case MODULE_FIELD_I(MODULE_I_TRIGGER_LEVEL):
        ch.trigger_level[CH_RESOURCE_I] = value->f = clamp(value->f, ch_rating()->I_MIN, ch_rating()->I_MAX);
        return true;
    case MODULE_FIELD_U(MODULE_U_RAMP_DURATION):
        ch.ramp_duration[CH_RESOURCE_U] = value->f;
        return true;
    case MODULE_FIELD_I(MODULE_I_RAMP_DURATION):
        ch.ramp_duration[CH_RESOURCE_I] = value->f;
        return true;
    case MODULE_FIELD_OUTPUT_DELAY:
        ch.output_delay = value->f;
        return true;
    case MODULE_FIELD_TRIGGER_OUTPUT_STATE:
        ch.trigger_output_state = value->b;
        return true;
    case MODULE_FIELD_TRIGGER_ON_LIST_STOP:
        // as TRIGger:SEQuence:EXIT:CONDition
        if (bb3_trigger_is_locked()) {
            return false;
        }
        ch.trigger_on_list_stop = (bb3_list_stop_t)value->i32;
        return true;
    case MODULE_FIELD_DV(0, MODULE_DV_RANGE):
    case MODULE_FIELD_DV(1, MODULE_DV_RANGE):
        return value->f > 0;
    default:
        return true;
    }
}

// The module actions (the native actions of the project), from the module GUI
// pages: the Clear buttons of the protection pages, as
// OUTPut:PROTection:CLEar.
static void on_action(uint16_t action, int32_t index) {
    switch (action) {
    case MODULE_ACTION_CLEAR_PROTECTION:
        ch_clear_protection();
        break;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The channel state in the fields, before the runtime compares them with the
// values sent to BB3+

static void update_funcgen_fields(module_funcgen_t *fields, uint8_t resource) {
    const bb3_waveform_params_t *params = &ch.funcgen[resource];
    fields->waveform = params->waveform;
    fields->frequency = params->frequency;
    fields->phase_shift = params->phase_shift;
    fields->amplitude = params->amplitude;
    fields->offset = params->offset;
    fields->duty = params->duty;
    // the frequency limit of the BB3+ function generator page
    fields->freq_max = tr_get_frequency_max();
}

static void update_fields(void) {
    module_fields.u.set = reported_set_value(CH_RESOURCE_U);
    module_fields.i.set = reported_set_value(CH_RESOURCE_I);
    module_fields.u.step = ch.u_step;
    module_fields.i.step = ch.i_step;
    module_fields.u.limit = ch.u_limit;
    module_fields.i.limit = ch.i_limit_user;
    module_fields.i.limit_in_use = ch.i_limit;
    module_fields.p.limit = ch.p_limit;
    module_fields.ovp.state = ch.ovp.state;
    module_fields.ovp.type = ch.ovp_type;
    module_fields.ovp.level = ch.ovp.level;
    module_fields.ovp.delay = ch.ovp.delay;
    module_fields.ocp.state = ch.ocp.state;
    module_fields.ocp.delay = ch.ocp.delay;
    module_fields.opp.state = ch.opp.state;
    module_fields.opp.level = ch.opp.level;
    module_fields.opp.delay = ch.opp.delay;
    module_fields.otp.state = ch.otp.state;
    module_fields.otp.level = ch.otp.level;
    module_fields.otp.delay = ch.otp.delay;
    module_fields.output_enable = ch.output_enabled;
    module_fields.rsense = ch.rsense_enabled;
    module_fields.rprog = ch_is_rprog(CH_RESOURCE_U);
    module_fields.iprog = ch_is_rprog(CH_RESOURCE_I);
    module_fields.current_range_selection = ch.current_range_selection_mode;
    module_fields.cal_enabled = ch.cal_enabled;

    module_fields.u.trigger_mode = ch.trigger_mode[CH_RESOURCE_U];
    module_fields.i.trigger_mode = ch.trigger_mode[CH_RESOURCE_I];
    module_fields.u.trigger_level = ch.trigger_level[CH_RESOURCE_U];
    module_fields.i.trigger_level = ch.trigger_level[CH_RESOURCE_I];
    module_fields.u.ramp_duration = ch.ramp_duration[CH_RESOURCE_U];
    module_fields.i.ramp_duration = ch.ramp_duration[CH_RESOURCE_I];
    module_fields.output_delay = ch.output_delay;
    module_fields.trigger_output_state = ch.trigger_output_state;
    module_fields.trigger_on_list_stop = ch.trigger_on_list_stop;

    update_funcgen_fields(&module_fields.u.funcgen, CH_RESOURCE_U);
    update_funcgen_fields(&module_fields.i.funcgen, CH_RESOURCE_I);

    // output fields
    module_fields.status = (int32_t)status_flags();
    // the coupled channel on the leader of a coupling
    module_fields.u.mon = cpl_u_mon(ch.u_mon.avg);
    module_fields.i.mon = cpl_i_mon(ch.i_mon.avg);
    module_fields.p.mon = module_fields.u.mon * module_fields.i.mon;
    module_fields.temperature = ch.temperature;
    module_fields.i.max_limit = ch_get_max_current_limit();
    // the ranges of the page inputs: the coupled channel on the leader
    module_fields.u.max = ch_rating()->U_MAX;
    module_fields.p.max = ch_rating()->PTOT;
}

////////////////////////////////////////////////////////////////////////////////
// The runtime events, done by the channel (channel.c)

static void on_inhibit(bool inhibited) {
    ch_set_inhibited(inhibited);
}

static void on_all_outputs_off(void) {
    ch_all_outputs_off();
}

static void on_coupling(bb3_coupling_role_t role, bb3_coupling_type_t type) {
    ch_set_coupling_role(role, type);
}

static void on_reset(void) {
    ch_reset();
}

////////////////////////////////////////////////////////////////////////////////

static const bb3_channel_type_t channel_types[DCP405_NUM_CHANNELS] = {
    [CHANNEL_POWER] = BB3_CHANNEL_TYPE_POWER,
};

static BB3_FIELDS_STORAGE(module_fields_t, MODULE_NUM_FIELDS) fields_storage;
static uint8_t scpi_request_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint8_t scpi_response_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static bb3_channel_status_t status_channels[DCP405_NUM_CHANNELS];
static bb3_status_event_t status_events[BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE];

static const bb3_callbacks_t callbacks = {
    .tick_ms = hw_tick_ms,
    .on_field_set = on_field_set,
    .update_fields = update_fields,
    .on_action = on_action,
    .on_inhibit = on_inhibit,
    .on_all_outputs_off = on_all_outputs_off,
    .on_coupling = on_coupling,
    .on_reset = on_reset,
    .get_unique_id = hw_get_unique_id,
};

bool protocol_init(void) {
    const bb3_config_t config = {
        .callbacks = &callbacks,
        MODULE_PROJECT_CONFIG(fields_storage),
        .channel_types = channel_types,
        .status_channels = status_channels,
        .num_channels = DCP405_NUM_CHANNELS,
        .status_events = status_events,
        .status_event_queue_size = BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE,
        .scpi_request = scpi_request_buffer,
        .scpi_response = scpi_response_buffer,
    };
    if (!bb3_init(&config)) {
        return false;
    }

    streams_init();
    tr_init();

    // the display view settings of the module pages, only stored (not changed
    // by *RST)
    module_fields.dv[0].type = CH_DISPLAY_VALUE_VOLTAGE;
    module_fields.dv[0].scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    module_fields.dv[0].range = ch_params.U_MAX;
    module_fields.dv[1].type = CH_DISPLAY_VALUE_CURRENT;
    module_fields.dv[1].scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    module_fields.dv[1].range = ch_params.I_MAX;
    module_fields.yt_view_rate = YT_VIEW_RATE_DEFAULT;

    return true;
}
