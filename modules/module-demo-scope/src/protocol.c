/*
 * EEZ BB3+ Demo Scope module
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

////////////////////////////////////////////////////////////////////////////////
// The connection between the module and the runtime. A setting that a GUI page
// changes comes to on_field_set(), a button of a page to on_action(). The
// settings are the fields themselves, the scope sets the other fields (the
// status, the sample rate, the measurements) as they change.

static bb3_channel_type_t channel_types[NUM_CHANNELS];
static BB3_FIELDS_STORAGE(module_fields_t, MODULE_NUM_FIELDS) fields_storage;
static uint8_t scpi_request_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint8_t scpi_response_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static bb3_channel_status_t status_channels[NUM_CHANNELS];
static bb3_status_event_t status_events[BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE];

// The encoder turns a value up or down by a small step: a volts per division
// or a timebase then goes to the next value of the 1-2-5 sequence in that
// direction. A value from the keypad goes to the nearest one.
static float step_or_round_125(float value, float old_value) {
    float rounded = settings_round_125(value);
    if (rounded == old_value && value != old_value) {
        return settings_step_125(old_value, value > old_value ? 1 : -1);
    }
    return rounded;
}

#define CH_FIRST MODULE_FIELD_CH(0, 0)
#define CH_END MODULE_FIELD_CH(MODULE_FIELD_CH_COUNT, 0)
#define MEAS_FIRST MODULE_FIELD_MEAS(0, 0)
#define MEAS_END MODULE_FIELD_MEAS(MODULE_FIELD_MEAS_COUNT, 0)

// A field of a channel (the group ch), by the position of the member
static bool on_channel_field(uint8_t channel, uint16_t member, bb3_field_value_t *value) {
    if (channel >= NUM_CHANNELS) {
        return false;
    }
    module_ch_t *ch = &module_fields.ch[channel];
    switch (member) {
    case MODULE_CH_ENABLED:
        ch->enabled = value->b;
        break;
    case MODULE_CH_SCALE:
        settings_set_scale(channel, step_or_round_125(value->f, ch->scale));
        value->f = ch->scale;
        break;
    case MODULE_CH_OFFSET:
        settings_set_offset(channel, value->f);
        value->f = ch->offset;
        break;
    case MODULE_CH_COUPLING:
        ch->coupling = value->i32;
        break;
    case MODULE_CH_PROBE:
        // the scale and the offset change with it
        settings_set_probe(channel, value->i32);
        break;
    case MODULE_CH_BW_LIMIT:
        ch->bw_limit = value->b;
        break;
    case MODULE_CH_INVERT:
        ch->invert = value->b;
        break;
    default:
        return false;
    }
    settings_fit();
    settings_changed();
    return true;
}

// A field of a measurement (the group meas)
static bool on_measurement_field(uint8_t index, uint16_t member, bb3_field_value_t *value) {
    module_meas_t *meas = &module_fields.meas[index];
    switch (member) {
    case MODULE_MEAS_SOURCE:
        if (value->i32 >= NUM_CHANNELS) {
            return false;
        }
        meas->source = value->i32;
        break;
    case MODULE_MEAS_ITEM:
        meas->item = value->i32;
        break;
    default:
        return false;
    }
    measure_update_fields();
    return true;
}

// The runtime already applied the ranges declared in the project. The value
// this function leaves in *value is stored, and BB3+ gets it if it differs
// from the value BB3+ sent.
static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    if (index >= CH_FIRST && index < CH_END) {
        return on_channel_field((index - CH_FIRST) / MODULE_CH_NUM_FIELDS, (index - CH_FIRST) % MODULE_CH_NUM_FIELDS, value);
    }
    if (index >= MEAS_FIRST && index < MEAS_END) {
        return on_measurement_field((index - MEAS_FIRST) / MODULE_MEAS_NUM_FIELDS, (index - MEAS_FIRST) % MODULE_MEAS_NUM_FIELDS, value);
    }

    switch (index) {
    case MODULE_FIELD_RUN_STATE:
        autoscale_cancel();
        if (value->i32 == MODULE_ENUM_RUN_STATE_RUN) {
            scope_run();
        } else if (value->i32 == MODULE_ENUM_RUN_STATE_SINGLE) {
            scope_single();
        } else {
            scope_stop();
        }
        return true;

    case MODULE_FIELD_TIMEBASE_SCALE:
        settings_set_timebase_scale(step_or_round_125(value->f, module_fields.timebase_scale));
        value->f = module_fields.timebase_scale;
        break;

    case MODULE_FIELD_TIMEBASE_POSITION:
        settings_set_timebase_position(value->f);
        value->f = module_fields.timebase_position;
        break;

    case MODULE_FIELD_MEMORY_DEPTH:
        module_fields.memory_depth = value->i32;
        break;

    case MODULE_FIELD_TRIGGER_SWEEP:
        module_fields.trigger_sweep = value->i32;
        break;

    case MODULE_FIELD_TRIGGER_SOURCE:
        if (value->i32 > MODULE_ENUM_TRIGGER_SOURCE_EXT) {
            return false;
        }
        module_fields.trigger_source = value->i32;
        break;

    case MODULE_FIELD_TRIGGER_SLOPE:
        module_fields.trigger_slope = value->i32;
        break;

    case MODULE_FIELD_TRIGGER_LEVEL:
        settings_set_trigger_level(value->f);
        value->f = module_fields.trigger_level;
        break;

    case MODULE_FIELD_TRIGGER_COUPLING:
        module_fields.trigger_coupling = value->i32;
        break;

    case MODULE_FIELD_TRIGGER_NOISE_REJECT:
        module_fields.trigger_noise_reject = value->b;
        break;

    case MODULE_FIELD_TRIGGER_HOLDOFF:
        settings_set_trigger_holdoff(value->f);
        value->f = module_fields.trigger_holdoff;
        break;

    case MODULE_FIELD_ACQUIRE_MODE:
        module_fields.acquire_mode = value->i32;
        break;

    case MODULE_FIELD_AVERAGE_COUNT:
        settings_set_average_count(value->i32);
        value->i32 = module_fields.average_count;
        break;

    default:
        // the fields only the scope changes
        return false;
    }

    // the trigger level and the position depend on the other settings
    settings_fit();
    settings_changed();
    return true;
}

// The trigger level in the middle of the signal on the screen of the source
static void trigger_level_center(void) {
    uint8_t source = (uint8_t)module_fields.trigger_source;
    float max, min;
    if (source < NUM_CHANNELS && measure_get(source, MEASURE_VMAX, &max) && measure_get(source, MEASURE_VMIN, &min)) {
        settings_set_trigger_level((max + min) / 2);
        settings_changed();
    }
}

// The module actions (the native actions of the project): the buttons of the
// pages. RUN, STOP, SINGle, TFORce and AUToscale do the same.
static void on_action(uint16_t action, int32_t index) {
    switch (action) {
    case MODULE_ACTION_RUN_STOP:
        autoscale_cancel();
        if (module_fields.run_state == MODULE_ENUM_RUN_STATE_STOP) {
            scope_run();
        } else {
            scope_stop();
        }
        break;
    case MODULE_ACTION_SINGLE:
        autoscale_cancel();
        scope_single();
        break;
    case MODULE_ACTION_FORCE_TRIGGER:
        scope_force_trigger();
        break;
    case MODULE_ACTION_AUTOSCALE:
        autoscale_start();
        break;
    case MODULE_ACTION_TRIGGER_LEVEL_CENTER:
        trigger_level_center();
        break;
    }
}

static void on_reset(void) {
    autoscale_cancel();
    settings_reset();
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        measure_clear(i);
    }
    measure_update_fields();
    scope_on_settings_changed();
}

static const bb3_callbacks_t callbacks = {
    .tick_ms = hw_tick_ms,
    .on_field_set = on_field_set,
    .on_action = on_action,
    .on_reset = on_reset,
    .get_unique_id = hw_get_unique_id,
};

////////////////////////////////////////////////////////////////////////////////
// The runtime and what it is told about: the channels and the trigger

bool protocol_init(void) {
    // the inputs are analog input channels of BB3+ (SYSTem:CHANnel:CATalog?)
    for (int i = 0; i < NUM_CHANNELS; i++) {
        channel_types[i] = BB3_CHANNEL_TYPE_ANALOG_INPUT;
    }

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

    scope_trigger_init();
    return true;
}
