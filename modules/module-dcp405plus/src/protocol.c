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
// below and the trigger callbacks of trigger.c.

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
static float get_reported_set_value(uint8_t resource) {
    float value;
    if (trigger_get_funcgen_value(resource, &value)) {
        return value;
    }
    return resource == CH_RESOURCE_U ? channel_state.u_set : channel_state.i_set;
}

// The status field, for the module GUI pages: the flags of the enum
// Channel_status of the project.
static uint32_t get_status_flags(void) {
    return
        (channel_state.output_enabled ? MODULE_ENUM_CHANNEL_STATUS_OUTPUT_ENABLED : 0) |
        (channel_state.cv_mode ? MODULE_ENUM_CHANNEL_STATUS_CV : 0) |
        (channel_state.cc_mode ? MODULE_ENUM_CHANNEL_STATUS_CC : 0) |
        (channel_state.ovp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OVP_TRIPPED : 0) |
        (channel_state.ocp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OCP_TRIPPED : 0) |
        (channel_state.opp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OPP_TRIPPED : 0) |
        (channel_state.current_range == CH_CURRENT_RANGE_LOW ? MODULE_ENUM_CHANNEL_STATUS_CURRENT_RANGE_LOW : 0) |
        (channel_state.rpol ? MODULE_ENUM_CHANNEL_STATUS_RPOL : 0) |
        (channel_state.power_ok ? MODULE_ENUM_CHANNEL_STATUS_POWER_OK : 0) |
        (channel_state.test_ok ? MODULE_ENUM_CHANNEL_STATUS_TEST_OK : 0) |
        (cal_is_active() ? MODULE_ENUM_CHANNEL_STATUS_CALIBRATING : 0) |
        (channel_is_voltage_calibration_exists() ? MODULE_ENUM_CHANNEL_STATUS_UCAL_EXISTS : 0) |
        (channel_is_current_calibration_exists(CH_CURRENT_RANGE_HIGH) ? MODULE_ENUM_CHANNEL_STATUS_ICAL_EXISTS : 0) |
        (channel_is_current_calibration_exists(CH_CURRENT_RANGE_LOW) ? MODULE_ENUM_CHANNEL_STATUS_ILOW_CAL_EXISTS : 0) |
        (channel_state.inhibited ? MODULE_ENUM_CHANNEL_STATUS_INHIBITED : 0) |
        (!isnan(channel_state.temperature) ? MODULE_ENUM_CHANNEL_STATUS_TEMPERATURE_VALID : 0) |
        (channel_state.otp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OTP_TRIPPED : 0);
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
// while a transient mode runs (trigger_is_current_range_locked): a profile recall
// aborts the trigger before it writes the fields.

// The function generator parameters of the resource (u.funcgen, i.funcgen,
// the position of the member in the structure funcgen), set directly, the
// waveform values are checked by INITiate.
static bool on_funcgen_field(uint8_t resource, uint16_t member, bb3_field_value_t *value) {
    bb3_waveform_params_t *params = &channel_state.funcgen[resource];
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
    trigger_funcgen_changed(resource);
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
        if (channel_is_rprog(CH_RESOURCE_U)) {
            return false;
        }
        channel_set_voltage(clamp(value->f, channel_rating()->U_MIN, channel_state.u_limit));
        value->f = channel_state.u_set;
        return true;
    case MODULE_FIELD_I(MODULE_I_SET):
        if (channel_is_rprog(CH_RESOURCE_I)) {
            return false;
        }
        channel_set_current(clamp(value->f, channel_rating()->I_MIN, channel_state.i_limit));
        value->f = channel_state.i_set;
        return true;
    case MODULE_FIELD_U(MODULE_U_STEP):
        channel_set_voltage_step(clamp(value->f, channel_params.U_MIN_STEP, channel_params.U_MAX_STEP));
        value->f = channel_state.u_step;
        return true;
    case MODULE_FIELD_I(MODULE_I_STEP):
        channel_set_current_step(clamp(value->f, channel_params.I_MIN_STEP, channel_params.I_MAX_STEP));
        value->f = channel_state.i_step;
        return true;
    case MODULE_FIELD_U(MODULE_U_LIMIT):
        channel_set_voltage_limit(clamp(value->f, channel_rating()->U_MIN, channel_rating()->U_MAX));
        value->f = channel_state.u_limit;
        return true;
    // the limit the user set, saved in the profile: a recall can set it above
    // the max of the range selection (50 mA with the low range)
    case MODULE_FIELD_I(MODULE_I_LIMIT):
        channel_set_current_limit(clamp(value->f, channel_rating()->I_MIN, channel_rating()->I_MAX));
        value->f = channel_state.i_limit_user;
        return true;
    // the GUI shows and edits the limit in use, setting it sets the user's
    // limit
    case MODULE_FIELD_I(MODULE_I_LIMIT_IN_USE):
        channel_set_current_limit(clamp(value->f, channel_rating()->I_MIN, channel_get_max_current_limit()));
        value->f = channel_state.i_limit;
        return true;
    case MODULE_FIELD_P(MODULE_P_LIMIT):
        if (channel_state.rprog != CH_RPROG_OFF) {
            return false;
        }
        channel_set_power_limit(clamp(value->f, 0, channel_rating()->PTOT));
        value->f = channel_state.p_limit;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_STATE):
        channel_set_ovp_state(value->b);
        value->b = channel_state.ovp.state;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_TYPE):
        channel_set_ovp_type(value->i32 ? CH_OVP_TYPE_HW : CH_OVP_TYPE_SW);
        value->i32 = channel_state.ovp_type;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_LEVEL):
        channel_set_ovp_level(clamp(value->f, channel_state.u_set, channel_rating()->U_MAX));
        value->f = channel_state.ovp.level;
        return true;
    case MODULE_FIELD_OVP(MODULE_OVP_DELAY):
        channel_set_ovp_delay(clamp(value->f, channel_params.OVP_MIN_DELAY, channel_params.OVP_MAX_DELAY));
        value->f = channel_state.ovp.delay;
        return true;
    case MODULE_FIELD_OCP(MODULE_OCP_STATE):
        channel_set_ocp_state(value->b);
        value->b = channel_state.ocp.state;
        return true;
    case MODULE_FIELD_OCP(MODULE_OCP_DELAY):
        channel_set_ocp_delay(clamp(value->f, channel_params.OCP_MIN_DELAY, channel_params.OCP_MAX_DELAY));
        value->f = channel_state.ocp.delay;
        return true;
    case MODULE_FIELD_OPP(MODULE_OPP_STATE):
        channel_set_opp_state(value->b);
        value->b = channel_state.opp.state;
        return true;
    case MODULE_FIELD_OPP(MODULE_OPP_LEVEL):
        channel_set_opp_level(clamp(value->f, channel_rating()->OPP_MIN_LEVEL, channel_rating()->PTOT));
        value->f = channel_state.opp.level;
        return true;
    case MODULE_FIELD_OPP(MODULE_OPP_DELAY):
        channel_set_opp_delay(clamp(value->f, channel_params.OPP_MIN_DELAY, channel_params.OPP_MAX_DELAY));
        value->f = channel_state.opp.delay;
        return true;
    case MODULE_FIELD_OTP(MODULE_OTP_STATE):
        channel_set_otp_state(value->b);
        value->b = channel_state.otp.state;
        return true;
    case MODULE_FIELD_OTP(MODULE_OTP_LEVEL):
        channel_set_otp_level(clamp(value->f, CH_OTP_MIN_LEVEL, CH_OTP_MAX_LEVEL));
        value->f = channel_state.otp.level;
        return true;
    case MODULE_FIELD_OTP(MODULE_OTP_DELAY):
        channel_set_otp_delay(clamp(value->f, CH_OTP_MIN_DELAY, CH_OTP_MAX_DELAY));
        value->f = channel_state.otp.delay;
        return true;
    case MODULE_FIELD_OUTPUT_ENABLE:
        // not changed on error (e.g. tripped protection), BB3+ gets the
        // state back
        channel_output_enable(value->b);
        value->b = channel_state.output_enabled;
        return true;
    case MODULE_FIELD_RSENSE:
        channel_set_remote_sense(value->b);
        value->b = channel_state.rsense_enabled;
        return true;
    // not changed on error (the other one is on), BB3+ gets the state back
    case MODULE_FIELD_RPROG:
        channel_set_remote_programming(CH_RESOURCE_U, value->b);
        value->b = channel_is_rprog(CH_RESOURCE_U);
        return true;
    case MODULE_FIELD_IPROG:
        channel_set_remote_programming(CH_RESOURCE_I, value->b);
        value->b = channel_is_rprog(CH_RESOURCE_I);
        return true;
    case MODULE_FIELD_CURRENT_RANGE_SELECTION:
        // remote programming of the current: one of the fixed ranges, the
        // input is scaled to it. Only a profile recall changes it (after
        // iprog), the page shows it read-only and SCPI refuses it.
        if (channel_is_rprog(CH_RESOURCE_I) && value->i32 == CH_CURRENT_RANGE_SELECTION_USE_BOTH) {
            return false;
        }
        if (trigger_is_current_range_locked()) {
            return false;
        }
        channel_set_current_range_selection_mode((uint8_t)value->i32);
        value->i32 = channel_state.current_range_selection_mode;
        return true;
    case MODULE_FIELD_CAL_ENABLED:
        if (value->b != channel_state.cal_enabled) {
            cal_set_state(value->b);
        }
        value->b = channel_state.cal_enabled;
        return true;
    // transient settings, the trigger modes can be changed only while the
    // trigger is idle (error 308 in the SCPI commands, see "Trigger" in
    // docs/module_protocol.md)
    case MODULE_FIELD_U(MODULE_U_TRIGGER_MODE):
        trigger_set_mode(CH_RESOURCE_U, (bb3_trigger_mode_t)value->i32);
        value->i32 = channel_state.trigger_mode[CH_RESOURCE_U];
        return true;
    case MODULE_FIELD_I(MODULE_I_TRIGGER_MODE):
        trigger_set_mode(CH_RESOURCE_I, (bb3_trigger_mode_t)value->i32);
        value->i32 = channel_state.trigger_mode[CH_RESOURCE_I];
        return true;
    case MODULE_FIELD_U(MODULE_U_TRIGGER_LEVEL):
        channel_state.trigger_level[CH_RESOURCE_U] = value->f = clamp(value->f, channel_rating()->U_MIN, channel_rating()->U_MAX);
        return true;
    case MODULE_FIELD_I(MODULE_I_TRIGGER_LEVEL):
        channel_state.trigger_level[CH_RESOURCE_I] = value->f = clamp(value->f, channel_rating()->I_MIN, channel_rating()->I_MAX);
        return true;
    case MODULE_FIELD_U(MODULE_U_RAMP_DURATION):
        channel_state.ramp_duration[CH_RESOURCE_U] = value->f;
        return true;
    case MODULE_FIELD_I(MODULE_I_RAMP_DURATION):
        channel_state.ramp_duration[CH_RESOURCE_I] = value->f;
        return true;
    case MODULE_FIELD_OUTPUT_DELAY:
        channel_state.output_delay = value->f;
        return true;
    case MODULE_FIELD_TRIGGER_OUTPUT_STATE:
        channel_state.trigger_output_state = value->b;
        return true;
    case MODULE_FIELD_TRIGGER_ON_LIST_STOP:
        // as TRIGger:SEQuence:EXIT:CONDition
        if (bb3_trigger_is_locked()) {
            return false;
        }
        channel_state.trigger_on_list_stop = (bb3_list_stop_t)value->i32;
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
        channel_clear_protection();
        break;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The channel state in the fields, before the runtime compares them with the
// values sent to BB3+

static void update_funcgen_fields(module_funcgen_t *fields, uint8_t resource) {
    const bb3_waveform_params_t *params = &channel_state.funcgen[resource];
    fields->waveform = params->waveform;
    fields->frequency = params->frequency;
    fields->phase_shift = params->phase_shift;
    fields->amplitude = params->amplitude;
    fields->offset = params->offset;
    fields->duty = params->duty;
    // the frequency limit of the BB3+ function generator page
    fields->freq_max = trigger_get_frequency_max();
}

static void update_fields(void) {
    module_fields.u.set = get_reported_set_value(CH_RESOURCE_U);
    module_fields.i.set = get_reported_set_value(CH_RESOURCE_I);
    module_fields.u.step = channel_state.u_step;
    module_fields.i.step = channel_state.i_step;
    module_fields.u.limit = channel_state.u_limit;
    module_fields.i.limit = channel_state.i_limit_user;
    module_fields.i.limit_in_use = channel_state.i_limit;
    module_fields.p.limit = channel_state.p_limit;
    module_fields.ovp.state = channel_state.ovp.state;
    module_fields.ovp.type = channel_state.ovp_type;
    module_fields.ovp.level = channel_state.ovp.level;
    module_fields.ovp.delay = channel_state.ovp.delay;
    module_fields.ocp.state = channel_state.ocp.state;
    module_fields.ocp.delay = channel_state.ocp.delay;
    module_fields.opp.state = channel_state.opp.state;
    module_fields.opp.level = channel_state.opp.level;
    module_fields.opp.delay = channel_state.opp.delay;
    module_fields.otp.state = channel_state.otp.state;
    module_fields.otp.level = channel_state.otp.level;
    module_fields.otp.delay = channel_state.otp.delay;
    module_fields.output_enable = channel_state.output_enabled;
    module_fields.rsense = channel_state.rsense_enabled;
    module_fields.rprog = channel_is_rprog(CH_RESOURCE_U);
    module_fields.iprog = channel_is_rprog(CH_RESOURCE_I);
    module_fields.current_range_selection = channel_state.current_range_selection_mode;
    module_fields.cal_enabled = channel_state.cal_enabled;

    module_fields.u.trigger_mode = channel_state.trigger_mode[CH_RESOURCE_U];
    module_fields.i.trigger_mode = channel_state.trigger_mode[CH_RESOURCE_I];
    module_fields.u.trigger_level = channel_state.trigger_level[CH_RESOURCE_U];
    module_fields.i.trigger_level = channel_state.trigger_level[CH_RESOURCE_I];
    module_fields.u.ramp_duration = channel_state.ramp_duration[CH_RESOURCE_U];
    module_fields.i.ramp_duration = channel_state.ramp_duration[CH_RESOURCE_I];
    module_fields.output_delay = channel_state.output_delay;
    module_fields.trigger_output_state = channel_state.trigger_output_state;
    module_fields.trigger_on_list_stop = channel_state.trigger_on_list_stop;

    update_funcgen_fields(&module_fields.u.funcgen, CH_RESOURCE_U);
    update_funcgen_fields(&module_fields.i.funcgen, CH_RESOURCE_I);

    // output fields
    module_fields.status = (int32_t)get_status_flags();
    // the coupled channel on the leader of a coupling
    module_fields.u.mon = cpl_u_mon(channel_state.u_mon.avg);
    module_fields.i.mon = cpl_i_mon(channel_state.i_mon.avg);
    module_fields.p.mon = module_fields.u.mon * module_fields.i.mon;
    module_fields.temperature = channel_state.temperature;
    module_fields.i.max_limit = channel_get_max_current_limit();
    // the ranges of the page inputs: the coupled channel on the leader
    module_fields.u.max = channel_rating()->U_MAX;
    module_fields.p.max = channel_rating()->PTOT;
}

////////////////////////////////////////////////////////////////////////////////
// The runtime events, done by the channel (channel.c)

static void on_inhibit(bool inhibited) {
    channel_set_inhibited(inhibited);
}

static void on_all_outputs_off(void) {
    channel_all_outputs_off();
}

static void on_coupling(bb3_coupling_role_t role, bb3_coupling_type_t type) {
    channel_set_coupling_role(role, type);
}

static void on_reset(void) {
    channel_reset();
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
    trigger_init();

    // the display view settings of the module pages, only stored (not changed
    // by *RST)
    module_fields.dv[0].type = CH_DISPLAY_VALUE_VOLTAGE;
    module_fields.dv[0].scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    module_fields.dv[0].range = channel_params.U_MAX;
    module_fields.dv[1].type = CH_DISPLAY_VALUE_CURRENT;
    module_fields.dv[1].scale = CH_DISPLAY_VALUE_SCALE_LIMIT;
    module_fields.dv[1].range = channel_params.I_MAX;
    module_fields.yt_view_rate = YT_VIEW_RATE_DEFAULT;

    return true;
}
