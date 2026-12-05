/*
 * EEZ BB3+ Demo PSU module
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "module.h"
#include "hw.h"
#include "module_assets.h"

#include <math.h>

////////////////////////////////////////////////////////////////////////////////
// The connection between the module and the runtime. A value that the GUI pages
// change comes to on_field_set(), a module action that a GUI page runs (a
// button) comes to on_action(), and update_fields() copies the module state
// back to the fields. The runtime sends only what changed.

static const bb3_channel_type_t channel_types[NUM_CHANNELS] = {
    [CHANNEL_POWER] = BB3_CHANNEL_TYPE_POWER,
    [CHANNEL_DIN] = BB3_CHANNEL_TYPE_DIGITAL_INPUT,
};
static BB3_FIELDS_STORAGE(module_fields_t, MODULE_NUM_FIELDS) fields_storage;
static uint8_t scpi_request_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint8_t scpi_response_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static bb3_channel_status_t status_channels[NUM_CHANNELS];
static bb3_status_event_t status_events[BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE];

// A function generator field, u.funcgen (BB3+ sets them, e.g. when the
// channel enters a tracking group), by the position of the member in the
// structure funcgen: one parameter changes in a copy, as the SCPI commands do,
// refused if the waveform would leave the output range.
static bool on_funcgen_field(uint16_t member, bb3_field_value_t *value) {
    bb3_waveform_params_t params = trigger_settings.funcgen;
    switch (member) {
    case MODULE_FUNCGEN_WAVEFORM:
        bb3_waveform_set_shape(&params, (bb3_waveform_shape_t)value->i32);
        break;
    case MODULE_FUNCGEN_FREQUENCY:
        params.frequency = value->f;
        break;
    case MODULE_FUNCGEN_PHASE_SHIFT:
        params.phase_shift = value->f;
        break;
    case MODULE_FUNCGEN_AMPLITUDE:
        params.amplitude = value->f;
        break;
    case MODULE_FUNCGEN_OFFSET:
        params.offset = value->f;
        break;
    case MODULE_FUNCGEN_DUTY:
        params.duty = value->f;
        break;
    }
    return trigger_set_funcgen(&params) == 0;
}

#define U_FUNCGEN_FIRST MODULE_FIELD_U(MODULE_U_FUNCGEN(0))

// The runtime already applied the ranges declared in the project. The value this
// function leaves in *value is stored, and BB3+ gets it if it differs from the
// value BB3+ sent.
static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    // the follower of a coupling is driven by the leader, its page can't
    // change it
    if (channel_is_follower() && (index == MODULE_FIELD_U(MODULE_U_SET) || index == MODULE_FIELD_I(MODULE_I_SET) || index == MODULE_FIELD_OUTPUT_ENABLE)) {
        return false;
    }

    // the fields of a structure in a group: by the position of the member
    if (index >= U_FUNCGEN_FIRST && index < U_FUNCGEN_FIRST + MODULE_FUNCGEN_NUM_FIELDS) {
        return on_funcgen_field(index - U_FUNCGEN_FIRST, value);
    }

    switch (index) {
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_U_SET):
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_I_SET):
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OUTPUT):
        // stored, the follower applies them at the next pulse
        channel_on_coupling_field();
        return true;

    case MODULE_FIELD_U(MODULE_U_SET):
        // The power limit depends on the module state, so the project can't
        // declare it. update_fields() sends the other value if it had to change.
        channel_set_voltage(value->f);
        return true;

    case MODULE_FIELD_I(MODULE_I_SET):
        channel_set_current(value->f);
        return true;

    case MODULE_FIELD_OUTPUT_ENABLE:
        channel_output_enable(value->b);
        value->b = channel_state.output_enabled; // stays false if a protection is tripped
        return true;

    case MODULE_FIELD_OVP(MODULE_OVP_STATE):
        channel_state.ovp_enabled = value->b;
        return true;

    case MODULE_FIELD_OVP(MODULE_OVP_LEVEL):
        channel_set_ovp_level(value->f);
        value->f = channel_state.ovp_level;
        return true;

    case MODULE_FIELD_OCP(MODULE_OCP_STATE):
        channel_state.ocp_enabled = value->b;
        return true;

    case MODULE_FIELD_U(MODULE_U_TRIGGER_MODE):
        if (bb3_trigger_is_locked()) {
            return false; // refused: the field keeps its old value
        }
        trigger_settings.u_mode = (bb3_trigger_mode_t)value->i32;
        return true;

    case MODULE_FIELD_I(MODULE_I_TRIGGER_MODE):
        // the function generator drives only the voltage
        if (bb3_trigger_is_locked() || value->i32 == BB3_TRIGGER_MODE_FUNCGEN) {
            return false;
        }
        trigger_settings.i_mode = (bb3_trigger_mode_t)value->i32;
        return true;

    case MODULE_FIELD_LIST_STOP:
        if (bb3_trigger_is_locked()) {
            return false;
        }
        trigger_settings.list_stop = (bb3_list_stop_t)value->i32;
        return true;

    default:
        // load_r and yt_view_rate: the runtime stores them, and that is all they need
        return true;
    }
}

// The module actions (the native actions of the project): the Clear button of
// the protections page. OUTPut:PROTection:CLEar does the same.
static void on_action(uint16_t action, int32_t index) {
    switch (action) {
    case MODULE_ACTION_CLEAR_PROTECTION:
        channel_clear_protection();
        break;
    }
}

// The status field, for the pages: the flags of the enum Channel_status of
// the project. CV or CC only while the output is on.
static uint32_t get_status_flags(void) {
    bool on = channel_state.output_enabled && !channel_state.inhibited;
    return
        (channel_state.output_enabled ? MODULE_ENUM_CHANNEL_STATUS_OUTPUT_ENABLED : 0) |
        (on && !hw_is_cc() ? MODULE_ENUM_CHANNEL_STATUS_CV : 0) |
        (on && hw_is_cc() ? MODULE_ENUM_CHANNEL_STATUS_CC : 0) |
        (channel_state.ovp_tripped ? MODULE_ENUM_CHANNEL_STATUS_OVP_TRIPPED : 0) |
        (channel_state.ocp_tripped ? MODULE_ENUM_CHANNEL_STATUS_OCP_TRIPPED : 0) |
        (channel_state.inhibited ? MODULE_ENUM_CHANNEL_STATUS_INHIBITED : 0);
}

static void update_fields(void) {
    module_fields.u.set = channel_state.u_set;
    module_fields.i.set = channel_state.i_set;
    module_fields.output_enable = channel_state.output_enabled;
    module_fields.ovp.state = channel_state.ovp_enabled;
    module_fields.ovp.level = channel_state.ovp_level;
    module_fields.ocp.state = channel_state.ocp_enabled;
    module_fields.u.trigger_mode = trigger_settings.u_mode;
    module_fields.i.trigger_mode = trigger_settings.i_mode;
    module_fields.list_stop = trigger_settings.list_stop;
    module_fields.u.funcgen.waveform = trigger_settings.funcgen.waveform;
    module_fields.u.funcgen.frequency = trigger_settings.funcgen.frequency;
    module_fields.u.funcgen.phase_shift = trigger_settings.funcgen.phase_shift;
    module_fields.u.funcgen.amplitude = trigger_settings.funcgen.amplitude;
    module_fields.u.funcgen.offset = trigger_settings.funcgen.offset;
    module_fields.u.funcgen.duty = trigger_settings.funcgen.duty;
    module_fields.status = get_status_flags();
    // one decimal is enough for the pages, and the field changes less often
    module_fields.temperature = roundf(hw_read_temperature() * 10.0f) / 10.0f;
    // u.mon, i.mon, p.mon and din are set in streams.c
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

////////////////////////////////////////////////////////////////////////////////
// The runtime and what it is told about: the sample streams and the trigger

bool protocol_init(void) {
    const bb3_config_t config = {
        .callbacks = &callbacks,
        MODULE_PROJECT_CONFIG(fields_storage),
        .channel_types = channel_types,
        .status_channels = status_channels,
        .num_channels = NUM_CHANNELS,
        .status_events = status_events,
        .status_event_queue_size = BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE,
        .scpi_request = scpi_request_buffer,
        .scpi_response = scpi_response_buffer,
    };
    // false: the configuration lacks something, the module can't run
    if (!bb3_init(&config)) {
        return false;
    }

    streams_init();
    trigger_init();
    return true;
}
