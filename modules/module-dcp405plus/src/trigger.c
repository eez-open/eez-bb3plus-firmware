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

#include <math.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Transient modes, as in BB3 (psu/trigger.cpp, psu/ramp.cpp,
// psu/list_program.cpp and function_generator.cpp in modular-psu-firmware),
// run by the BB3+ trigger through the internal SCPI commands (see "Trigger" in
// docs/module_protocol.md). The module runtime keeps the trigger state and
// calls the callbacks of this file (bb3_trigger_callbacks_t):
// INITiate checks the channel and waits for the trigger, *TRG starts the
// execution at the sync pulse that follows the next SYNC record (all
// the modules triggered together start at the same moment), ABORt stops it.
// When the execution starts, the output is set to the trigger output state
// (OUTPut:STATe:TRIGgered) and:
//
//   STEP: the output goes to the trigger levels (VOLTage|CURRent:TRIGgered),
//         after the output delay with a ramp (VOLTage|CURRent:RAMP:DURation)
//         executed by the DAC tick, finished when the ramps are done.
//   LIST: the steps (kept on BB3+, LIST:BUFFer:DEFine and :DATA) are set one
//         after another for their dwell time, finished after the last step,
//         then the list stop action (TRIGger:EXIT:CONDition).
//   FUNCgen: the waveforms (VOLTage|CURRent:FUNCtion:...) are executed by the
//         DAC tick until ABORt.
//
// When finished, the state is FINISHED (TRIGger:STATe?, BB3+ polls it). If the
// output is disabled before (e.g. a protection), the execution stops.

// BB3 conf_advanced.h
#define FUNCGEN_FREQUENCY_MIN 0.01f
#define FUNCGEN_FREQUENCY_MAX 200.0f
#define FUNCGEN_FREQUENCY_DEF 10.0f
#define FUNCGEN_DUTY_DEF 25.0f

// BB3 LIST_DWELL_MIN, LIST_DWELL_MAX
#define LIST_DWELL_MIN 0.0001f
#define LIST_DWELL_MAX 65535.0f

// small tolerance, values come from the decimal text
#define LIMIT_TOLERANCE 1E-6f

#define LIST_RING_SIZE 16

typedef struct {
    float u;
    float i;
    float dwell;
} list_point_t;

static struct {
    // execution in progress
    bool running;
    bb3_trigger_mode_t mode;

    // current range selection changed for the execution (list, function
    // generator), restored at the end (with it the user's current limit)
    bool range_modified;

    // STEP
    bool step_started;
    uint32_t step_start_ms;
    bool step_done[2];

    // LIST, from LIST:BUFFer:DEFine (list_defined) and :DATA
    bool list_defined;
    uint32_t list_num_steps;     // 0: infinite
    uint32_t list_cyclic_length; // 0: not cyclic
    float list_max_i;
    float list_first_u, list_first_i;
    float list_last_u, list_last_i;
    list_point_t ring[LIST_RING_SIZE];
    uint32_t list_next_needed; // first step not received
    uint32_t list_step;        // step being executed
    bool list_applied;         // point of list_step is set
    uint64_t list_dwell_end_us;
    bool list_underrun;

    // 64-bit time from hw_tick_us()
    uint32_t last_us;
    uint64_t now_us;
} trigger_state;

static uint64_t now_us(void) {
    uint32_t us = hw_tick_us();
    trigger_state.now_us += (uint32_t)(us - trigger_state.last_us);
    trigger_state.last_us = us;
    return trigger_state.now_us;
}

////////////////////////////////////////////////////////////////////////////////
// Function generator parameters (BB3 function_generator.cpp)

// BB3 getFunctionGeneratorAmplitudeInfo
static void get_amplitude_limits(uint8_t resource, float *min, float *max) {
    if (resource == CH_RESOURCE_U) {
        *min = channel_rating()->U_MIN;
        *max = channel_rating()->U_MAX;
    } else {
        *min = channel_rating()->I_MIN;
        *max = channel_rating()->I_MAX;
    }
}

// BB3 initWaveformParameters
static void set_default_funcgen(uint8_t resource) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);

    bb3_waveform_params_t *params = &channel_state.funcgen[resource];
    params->waveform = BB3_WAVEFORM_DC;
    params->frequency = FUNCGEN_FREQUENCY_DEF;
    params->phase_shift = 0;
    bb3_waveform_set_range(params, min, max);
    params->duty = FUNCGEN_DUTY_DEF;
}

////////////////////////////////////////////////////////////////////////////////
// Current range during the execution: as in BB3, with the BEST selection the
// range is fixed for the whole execution by its max current. The range can't
// be changed while a transient mode is initiated or runs (the DAC codes of a
// ramp or a waveform are for one range).

bool trigger_is_current_range_locked(void) {
    return channel_state.trigger_mode[CH_RESOURCE_I] != BB3_TRIGGER_MODE_FIXED && bb3_trigger_is_locked();
}

static void select_execution_range(float max_current) {
    if (channel_state.current_range_selection_mode != CH_CURRENT_RANGE_SELECTION_USE_BOTH || trigger_state.range_modified) {
        return;
    }
    trigger_state.range_modified = true;
    // the module's own share on the leader of a coupling
    channel_set_current_range_selection_mode(coupling_share_i(max_current) > channel_params.I_LOW_RANGE_MAX ?
        CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH : CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW);
}

static void restore_execution_range(void) {
    if (trigger_state.range_modified) {
        trigger_state.range_modified = false;
        channel_set_current_range_selection_mode(CH_CURRENT_RANGE_SELECTION_USE_BOTH);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Function generator execution

static float value_to_dac(uint8_t resource, float value) {
    return resource == CH_RESOURCE_U ? channel_voltage_to_dac(value) : channel_current_to_dac(value, channel_state.current_range);
}

// The DAC outputs the waveform in DAC codes. The conversion is linear (a scale
// and an offset), so only the amplitude and the offset are converted.
static void funcgen_apply(uint8_t resource) {
    const bb3_waveform_params_t *params = &channel_state.funcgen[resource];

    bb3_waveform_params_t dac_params = *params;
    dac_params.offset = value_to_dac(resource, params->offset);
    dac_params.amplitude = value_to_dac(resource, params->amplitude);
    if (params->waveform != BB3_WAVEFORM_DC) {
        // peak to peak, a difference (DC: the level)
        dac_params.amplitude -= value_to_dac(resource, 0);
    }

    if (resource == CH_RESOURCE_U) {
        channel_start_waveform();
    }
    hw_set_dac_waveform(resource, &dac_params);
}

static void funcgen_start(void) {
    float min, max;
    bb3_waveform_get_range(&channel_state.funcgen[CH_RESOURCE_I], &min, &max);
    select_execution_range(max);

    hw_start_dac_waveforms();
    for (uint8_t resource = 0; resource < 2; resource++) {
        channel_state.transient_dac[resource] = true;
        funcgen_apply(resource);
    }
}

static bool is_waveform_running(void) {
    return trigger_state.running && trigger_state.mode == BB3_TRIGGER_MODE_FUNCGEN && channel_state.output_enabled;
}

void trigger_funcgen_changed(uint8_t resource) {
    if (is_waveform_running() && !coupling_defer_waveform(resource)) {
        funcgen_apply(resource);
    }
}

void trigger_apply_waveform(uint8_t resource) {
    if (is_waveform_running()) {
        funcgen_apply(resource);
    }
}

bool trigger_get_funcgen_value(uint8_t resource, float *value) {
    if (!trigger_state.running || trigger_state.mode != BB3_TRIGGER_MODE_FUNCGEN || !channel_state.transient_dac[resource]) {
        return false;
    }

    if (!hw_get_dac_waveform_value(resource, &channel_state.funcgen[resource], value)) {
        // e.g. inhibited
        return false;
    }

    *value = resource == CH_RESOURCE_U ? channel_round_voltage(*value) : channel_round_current(*value);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// STEP execution (BB3 ramp.cpp)

static bool step_has_ramp(uint8_t resource) {
    return channel_state.output_delay > 0 || channel_state.ramp_duration[resource] > 0;
}

static void step_set_level(uint8_t resource) {
    if (resource == CH_RESOURCE_U) {
        channel_set_voltage(channel_state.trigger_level[CH_RESOURCE_U]);
    } else {
        channel_set_current(channel_state.trigger_level[CH_RESOURCE_I]);
    }
}

static void step_start(void) {
    trigger_state.step_started = false;
    for (uint8_t resource = 0; resource < 2; resource++) {
        trigger_state.step_done[resource] = !step_has_ramp(resource);
        if (!trigger_state.step_done[resource]) {
            // the set value is the trigger level, the DAC stays at 0 until the
            // ramp starts (the output is enabled)
            if (resource == CH_RESOURCE_U) {
                channel_start_step_ramp();
            } else {
                channel_state.transient_dac[CH_RESOURCE_I] = true;
                hw_set_i_dac(0);
            }
        }
        step_set_level(resource);
    }
}

// returns true when finished
static bool step_tick(void) {
    // the ramps start when the output is enabled
    if (!channel_state.output_enabled) {
        return false;
    }

    uint32_t now = hw_tick_ms();

    if (!trigger_state.step_started) {
        trigger_state.step_started = true;
        trigger_state.step_start_ms = now;
        for (uint8_t resource = 0; resource < 2; resource++) {
            if (!trigger_state.step_done[resource]) {
                float dac = resource == CH_RESOURCE_U ?
                    channel_voltage_to_dac(channel_state.trigger_level[resource]) :
                    channel_current_to_dac(channel_state.trigger_level[resource], channel_state.current_range);
                hw_set_dac_ramp(resource, channel_state.output_delay, channel_state.ramp_duration[resource], channel_dac_clamp(dac));
            }
        }
    }

    float elapsed = (now - trigger_state.step_start_ms) / 1000.0f;
    for (uint8_t resource = 0; resource < 2; resource++) {
        if (!trigger_state.step_done[resource] && elapsed >= channel_state.output_delay + channel_state.ramp_duration[resource]) {
            trigger_state.step_done[resource] = true;
            if (resource == CH_RESOURCE_U) {
                channel_end_step_ramp();
            } else {
                channel_state.transient_dac[CH_RESOURCE_I] = false;
            }
            channel_apply_dacs();
        }
    }

    return trigger_state.step_done[CH_RESOURCE_U] && trigger_state.step_done[CH_RESOURCE_I];
}

////////////////////////////////////////////////////////////////////////////////
// LIST execution (BB3 list_program.cpp): the steps come from BB3+ into a
// small ring (LIST:BUFFer:DATA), BB3+ keeps refilling it while the list runs.
// With the cyclic length all the steps are in the ring, the module loops over
// them.

static void list_reset(void) {
    trigger_state.list_defined = false;
    trigger_state.list_next_needed = 0;
    trigger_state.list_step = 0;
    trigger_state.list_applied = false;
}

static list_point_t *list_point(uint32_t step) {
    if (trigger_state.list_cyclic_length > 0) {
        return &trigger_state.ring[step % trigger_state.list_cyclic_length];
    }
    return &trigger_state.ring[step % LIST_RING_SIZE];
}

// the step is in the ring
static bool list_has_step(uint32_t step) {
    if (trigger_state.list_cyclic_length > 0) {
        return trigger_state.list_next_needed >= trigger_state.list_cyclic_length;
    }
    return step < trigger_state.list_next_needed;
}

static void list_start(void) {
    trigger_state.list_step = 0;
    trigger_state.list_applied = false;
    if (trigger_state.list_defined) {
        select_execution_range(trigger_state.list_max_i);
    }
    channel_set_voltage(0);
    channel_set_current(0);
}

// BB3 setListValue, returns false if a limit is exceeded
static bool list_set_value(float u, float i) {
    if (channel_is_voltage_limit_exceeded(u) || channel_is_current_limit_exceeded(i) || channel_is_power_limit_exceeded(u, i)) {
        return false;
    }
    if (channel_state.u_set != u) {
        channel_set_voltage(u);
    }
    if (channel_state.i_set != i) {
        channel_set_current(i);
    }
    return true;
}

bool trigger_is_list_step_end(uint32_t within_us) {
    return trigger_state.running && trigger_state.mode == BB3_TRIGGER_MODE_LIST && trigger_state.list_applied &&
        (int64_t)(trigger_state.list_dwell_end_us - now_us()) < (int64_t)within_us;
}

static void stop(bool output_off);

static void finish(void) {
    trigger_state.running = false;
    bb3_trigger_finish();
    channel_end_step_ramp();
    channel_end_waveform();
    channel_state.transient_dac[CH_RESOURCE_I] = false;
    restore_execution_range();
    channel_apply_dacs();
}

// BB3 onTriggerFinished
static void list_stop_action(void) {
    switch (channel_state.list_stop) {
    case BB3_LIST_STOP_SET_TO_FIRST_STEP:
        list_set_value(trigger_state.list_first_u, trigger_state.list_first_i);
        break;
    case BB3_LIST_STOP_SET_TO_LAST_STEP:
        list_set_value(trigger_state.list_last_u, trigger_state.list_last_i);
        break;
    default:
        // OUTPUT_OFF and STANDBY (BB3+ goes to the standby)
        channel_set_voltage(0);
        channel_set_current(0);
        channel_output_enable(false);
        break;
    }
}

// The next step is not in the ring when it is needed: the run is aborted with
// the list stop action, BB3+ sees the QUES bit and the event.
static void list_underrun(void) {
    trigger_state.list_underrun = true;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, true);
    channel_push_event(BB3_EVENT_TYPE_ERROR, "List underrun");
    finish();
    list_stop_action();
}

// returns true when finished
static bool list_tick(void) {
    uint64_t now = now_us();

    for (int n = 0; n < LIST_RING_SIZE; n++) {
        if (!trigger_state.list_applied) {
            if (!trigger_state.list_defined || !list_has_step(trigger_state.list_step)) {
                list_underrun();
                return false;
            }

            const list_point_t *point = list_point(trigger_state.list_step);
            if (!list_set_value(point->u, point->i)) {
                stop(true);
                return false;
            }
            trigger_state.list_applied = true;

            uint64_t dwell_us = (uint64_t)(point->dwell * 1000000.0f);
            trigger_state.list_dwell_end_us = (trigger_state.list_step == 0 ? now : trigger_state.list_dwell_end_us) + dwell_us;
        }

        if ((int64_t)(now - trigger_state.list_dwell_end_us) < 0) {
            return false;
        }

        uint32_t next = trigger_state.list_step + 1;
        if (trigger_state.list_num_steps != 0 && next >= trigger_state.list_num_steps) {
            return true;
        }

        trigger_state.list_step = next;
        trigger_state.list_applied = false;
    }

    return false;
}

static float read_f32(const uint8_t *p) {
    float value;
    memcpy(&value, p, sizeof(value));
    return value;
}

#define LIST_POINT_SIZE (3U * 4U)

bb3_scpi_error_t trigger_list_define(uint32_t num_steps, float max_i, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length) {
    if (bb3_trigger_get_state() == BB3_TRIGGER_STATE_EXECUTING) {
        return BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    if (cyclic_length > LIST_RING_SIZE || (num_steps != 0 && cyclic_length > num_steps)) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    list_reset();
    trigger_state.list_defined = true;
    trigger_state.list_num_steps = num_steps;
    trigger_state.list_cyclic_length = cyclic_length;
    trigger_state.list_max_i = max_i;
    trigger_state.list_first_u = first_u;
    trigger_state.list_first_i = first_i;
    trigger_state.list_last_u = last_u;
    trigger_state.list_last_i = last_i;
    return 0;
}

bb3_scpi_error_t trigger_list_data(uint32_t first_step, const uint8_t *data, uint32_t length) {
    if (!trigger_state.list_defined) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }
    if (length % LIST_POINT_SIZE != 0) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    uint32_t n = length / LIST_POINT_SIZE;
    for (uint32_t j = 0; j < n; j++, data += LIST_POINT_SIZE) {
        uint32_t step = first_step + j;
        if (step != trigger_state.list_next_needed) {
            // sent before, or a gap
            continue;
        }
        if (trigger_state.list_cyclic_length > 0 ? step >= trigger_state.list_cyclic_length : step - trigger_state.list_step >= LIST_RING_SIZE) {
            // no room
            break;
        }
        if (trigger_state.list_num_steps != 0 && step >= trigger_state.list_num_steps) {
            break;
        }
        float dwell = read_f32(data + 8);
        if (!(dwell >= LIST_DWELL_MIN - LIMIT_TOLERANCE && dwell <= LIST_DWELL_MAX)) {
            return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
        }
        list_point_t *point = list_point(step);
        point->u = read_f32(data);
        point->i = read_f32(data + 4);
        point->dwell = dwell;
        trigger_state.list_next_needed++;
    }
    return 0;
}

void trigger_list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free, bool *underrun) {
    *step = trigger_state.list_step;
    *next_step = trigger_state.list_next_needed;
    if (trigger_state.list_cyclic_length > 0) {
        *free = trigger_state.list_cyclic_length - (trigger_state.list_next_needed < trigger_state.list_cyclic_length ? trigger_state.list_next_needed : trigger_state.list_cyclic_length);
    } else {
        uint32_t held = trigger_state.list_next_needed - trigger_state.list_step;
        *free = held < LIST_RING_SIZE ? LIST_RING_SIZE - held : 0;
    }
    *underrun = trigger_state.list_underrun;
}

void trigger_list_get_capability(uint32_t *size, float *min_dwell, float *max_dwell) {
    *size = LIST_RING_SIZE;
    *min_dwell = LIST_DWELL_MIN;
    *max_dwell = LIST_DWELL_MAX;
}

////////////////////////////////////////////////////////////////////////////////
// Execution

bool trigger_is_armed_mode(void) {
    return channel_state.trigger_mode[CH_RESOURCE_U] != BB3_TRIGGER_MODE_FIXED || channel_state.trigger_mode[CH_RESOURCE_I] != BB3_TRIGGER_MODE_FIXED;
}

// The trigger started the execution (bb3_trigger_callbacks_t start), the state
// is EXECUTING already.
static void start(void) {
    // BB3 outputEnableOnNextSync(triggerOutputState): disabled before the
    // start (it would stop the execution), enabled after the start values are
    // set
    if (!channel_state.trigger_output_state && channel_state.output_enabled) {
        channel_output_enable(false);
    }

    trigger_state.mode = channel_state.trigger_mode[CH_RESOURCE_U];
    trigger_state.running = true;

    if (trigger_state.mode == BB3_TRIGGER_MODE_STEP) {
        step_start();
    } else if (trigger_state.mode == BB3_TRIGGER_MODE_LIST) {
        list_start();
    } else if (trigger_state.mode == BB3_TRIGGER_MODE_FUNCGEN) {
        funcgen_start();
    }

    if (channel_state.trigger_output_state && !channel_state.output_enabled) {
        channel_output_enable(true);
    }
}

// Stops the execution in progress (ABORt, list value can't be set), with the
// output disabled as in BB3 trigger::abort.
static void stop(bool output_off) {
    if (!trigger_state.running) {
        return;
    }
    finish();
    if (output_off && channel_state.output_enabled) {
        channel_output_enable(false);
    }
}

void trigger_on_output_disabled(void) {
    // as BB3 aborts the trigger when the output is disabled
    stop(false);
}

bool trigger_is_running(void) {
    return trigger_state.running;
}

// BB3 checkTrigger for this channel (the lists are checked by BB3+)
static bb3_scpi_error_t get_init_error(void) {
    if (channel_is_tripped()) {
        return BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
    }

    if (!channel_state.output_enabled && channel_state.u_mon.avg > CH_EXTERNAL_VOLTAGE_MAX) {
        return CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED;
    }

    if (!trigger_is_armed_mode()) {
        return 0;
    }

    // the commands of the channel are refused the same way (scpi.c
    // check_power_channel), the output couldn't be turned on
    if (!channel_state.test_ok) {
        return BB3_SCPI_ERROR_HARDWARE_ERROR;
    }
    if (!channel_state.power_ok) {
        return CH_ERROR_CH1_FAULT_DETECTED;
    }

    if (channel_state.trigger_mode[CH_RESOURCE_U] != channel_state.trigger_mode[CH_RESOURCE_I]) {
        return BB3_SCPI_ERROR_INCOMPATIBLE_TRANSIENT_MODES;
    }

    if (channel_state.rprog != CH_RPROG_OFF) {
        return CH_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED;
    }

    float u, i;
    if (channel_state.trigger_mode[CH_RESOURCE_U] == BB3_TRIGGER_MODE_STEP) {
        u = channel_state.trigger_level[CH_RESOURCE_U];
        i = channel_state.trigger_level[CH_RESOURCE_I];
    } else if (channel_state.trigger_mode[CH_RESOURCE_U] == BB3_TRIGGER_MODE_FUNCGEN) {
        float min;
        bb3_waveform_get_range(&channel_state.funcgen[CH_RESOURCE_U], &min, &u);
        bb3_waveform_get_range(&channel_state.funcgen[CH_RESOURCE_I], &min, &i);
    } else {
        return 0;
    }

    if (channel_is_voltage_limit_exceeded(u)) {
        return CH_ERROR_VOLTAGE_LIMIT_EXCEEDED;
    }
    if (channel_is_current_limit_exceeded(i)) {
        return CH_ERROR_CURRENT_LIMIT_EXCEEDED;
    }
    if (channel_is_power_limit_exceeded(u, i)) {
        return BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED;
    }

    return 0;
}

// INITiate (bb3_trigger_callbacks_t initiate, not while EXECUTING): the
// channel takes part in the run if a resource is in a transient mode
static bb3_scpi_error_t initiate(uint32_t *channels) {
    bb3_scpi_error_t err = get_init_error();
    if (err) {
        return err;
    }

    // the list steps come again (LIST:BUFFer:DEFine and :DATA after INITiate)
    list_reset();
    trigger_state.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    *channels = trigger_is_armed_mode() ? 1 : 0;
    return 0;
}

// ABORt (bb3_trigger_callbacks_t abort), the state is IDLE already
static void abort_run(void) {
    stop(true);
    list_reset();
}

static const bb3_trigger_callbacks_t trigger_callbacks = {
    .initiate = initiate,
    .start = start,
    .abort = abort_run,
};

void trigger_tick(void) {
    if (!trigger_state.running) {
        return;
    }

    if (trigger_state.mode == BB3_TRIGGER_MODE_STEP) {
        if (step_tick()) {
            finish();
        }
    } else if (trigger_state.mode == BB3_TRIGGER_MODE_LIST) {
        if (list_tick()) {
            finish();
            list_stop_action();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// SCPI

bb3_scpi_error_t trigger_set_mode(uint8_t resource, bb3_trigger_mode_t mode) {
    if (bb3_trigger_is_locked()) {
        return BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    channel_state.trigger_mode[resource] = mode;
    return 0;
}

bb3_scpi_error_t trigger_set_waveform(uint8_t resource, bb3_waveform_shape_t waveform) {
    bb3_waveform_params_t *params = &channel_state.funcgen[resource];
    if (params->waveform != waveform) {
        bb3_waveform_set_shape(params, waveform);
        trigger_funcgen_changed(resource);
    }
    return 0;
}

float trigger_get_frequency_max(void) {
    return FUNCGEN_FREQUENCY_MAX;
}

bb3_scpi_error_t trigger_set_frequency(uint8_t resource, float frequency) {
    if (!(frequency >= FUNCGEN_FREQUENCY_MIN - LIMIT_TOLERANCE && frequency <= FUNCGEN_FREQUENCY_MAX + LIMIT_TOLERANCE)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    channel_state.funcgen[resource].frequency = frequency;
    trigger_funcgen_changed(resource);
    return 0;
}

bb3_scpi_error_t trigger_set_phase_shift(uint8_t resource, float phase_shift) {
    if (!(phase_shift >= 0 && phase_shift <= 360.0f)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    channel_state.funcgen[resource].phase_shift = phase_shift;
    trigger_funcgen_changed(resource);
    return 0;
}

// The new parameters, if the waveform stays within the limits of the resource
static bb3_scpi_error_t set_funcgen(uint8_t resource, const bb3_waveform_params_t *params) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);
    if (!bb3_waveform_is_in_range(params, min, max)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    channel_state.funcgen[resource] = *params;
    trigger_funcgen_changed(resource);
    return 0;
}

bb3_scpi_error_t trigger_set_amplitude(uint8_t resource, float amplitude) {
    bb3_waveform_params_t params = channel_state.funcgen[resource];
    params.amplitude = amplitude;
    return set_funcgen(resource, &params);
}

bb3_scpi_error_t trigger_set_offset(uint8_t resource, float offset) {
    bb3_waveform_params_t params = channel_state.funcgen[resource];

    if (params.waveform == BB3_WAVEFORM_DC) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }

    params.offset = offset;
    return set_funcgen(resource, &params);
}

bb3_scpi_error_t trigger_set_duty(uint8_t resource, float duty) {
    if (!(duty >= 0 && duty <= 100.0f)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    channel_state.funcgen[resource].duty = duty;
    trigger_funcgen_changed(resource);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////

// MIN, MAX and DEF of the function generator parameters (SCPI), the
// amplitude and the offset are within the limits of the resource
void trigger_get_funcgen_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def) {
    switch (parameter) {
    case TR_FUNCGEN_FREQUENCY:
        *min = FUNCGEN_FREQUENCY_MIN;
        *max = FUNCGEN_FREQUENCY_MAX;
        *def = FUNCGEN_FREQUENCY_DEF;
        break;
    case TR_FUNCGEN_PHASE_SHIFT:
        *min = 0;
        *max = 360.0f;
        *def = 0;
        break;
    case TR_FUNCGEN_AMPLITUDE:
        get_amplitude_limits(resource, min, max);
        *def = (*min + *max) / 2.0f;
        break;
    case TR_FUNCGEN_OFFSET:
        get_amplitude_limits(resource, min, max);
        *def = 0;
        break;
    default:
        *min = 0;
        *max = 100.0f;
        *def = FUNCGEN_DUTY_DEF;
        break;
    }
}

void trigger_reset(void) {
    bb3_trigger_abort();
    trigger_state.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    for (uint8_t resource = 0; resource < 2; resource++) {
        channel_state.trigger_mode[resource] = BB3_TRIGGER_MODE_FIXED;
        set_default_funcgen(resource);
    }
    channel_state.trigger_level[CH_RESOURCE_U] = channel_params.U_MIN;
    channel_state.trigger_level[CH_RESOURCE_I] = channel_params.I_MIN;
    channel_state.ramp_duration[CH_RESOURCE_U] = CH_RAMP_DURATION_DEF_VALUE_U;
    channel_state.ramp_duration[CH_RESOURCE_I] = CH_RAMP_DURATION_DEF_VALUE_I;
    channel_state.output_delay = 0;
    channel_state.trigger_output_state = true;
    channel_state.list_stop = BB3_LIST_STOP_OUTPUT_OFF;
}

void trigger_init(void) {
    memset(&trigger_state, 0, sizeof(trigger_state));
    trigger_state.last_us = hw_tick_us();
    // before trigger_reset, which aborts the trigger
    bb3_trigger_init(&trigger_callbacks);
}
