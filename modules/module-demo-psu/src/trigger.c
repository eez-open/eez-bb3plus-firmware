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

#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// The trigger, ramps, lists and the function generator. BB3+ runs the trigger
// (sources, delay, INITiate) and drives the module with four runtime commands,
// see "Trigger" in docs/module_protocol.md. The runtime keeps the state (the
// diagram is in the "Trigger" section of bb3-module.h) and calls initiate(),
// start() and abort_run() of this file (bb3_trigger_init).
//
// output_tick() makes the output during a run. On a real board it is a timer
// interrupt, so it changes no runtime state (e.g. the status bits): it sets a
// flag, and trigger_tick() handles the flag in the main loop.

#define TICKS_PER_SECOND ((float)READINGS_PER_SECOND)

// f32 voltage, f32 current, f32 dwell
#define LIST_POINT_SIZE 12U

typedef struct {
    float u;
    float i;
    float dwell;
} list_point_t;

trigger_settings_t trigger_settings;

static struct {
    // a run is in progress, output_tick() makes the output
    volatile bool running;
    // the output turns on after the first tick of the run
    bool output_on_pending;
    // set by output_tick(), handled by trigger_tick()
    volatile bool done;
    volatile bool underrun;

    // the time since the start, in ticks
    volatile uint32_t ticks;

    // the function generator, from trigger_settings.funcgen
    bb3_waveform_t waveform;

    // the list, BB3+ sends the steps while the run goes on
    bool list_defined;
    uint32_t list_steps;         // 0: without an end
    uint32_t list_cyclic_length; // 0: not cyclic
    float list_first_u, list_first_i;
    float list_last_u, list_last_i;
    // volatile, so a step is stored before list_next_needed says it is there
    volatile list_point_t list_buffer[LIST_BUFFER_STEPS];
    volatile uint32_t list_next_needed; // the first step not received yet
    volatile uint32_t list_step;        // the step being executed
    bool list_step_started;
    uint32_t list_dwell_ticks;          // the ticks left in the step
    float list_u, list_i;
    bool list_underrun;
} trigger_state;

////////////////////////////////////////////////////////////////////////////////
// The function generator: output_tick() takes the value of
// trigger_state.waveform at the tick, see bb3_waveform_get_value

bb3_scpi_error_t trigger_set_funcgen(const bb3_waveform_params_t *params) {
    if (!bb3_waveform_is_in_range(params, 0, U_MAX)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    trigger_settings.funcgen = *params;
    // A running waveform goes on with the new parameters. On a real board the
    // timer interrupt of output_tick() is masked here.
    bb3_waveform_update(&trigger_state.waveform, &trigger_settings.funcgen);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// The step mode: after the output delay, the set values rise to the trigger
// levels

static float ramp_output(float level, float t, float duration) {
    if (t < 0) {
        return 0;
    }
    return t >= duration ? level : level * t / duration;
}

static void step_output(float *u, float *i) {
    float t = trigger_state.ticks / TICKS_PER_SECOND - trigger_settings.output_delay;

    *u = ramp_output(channel_state.u_set, t, trigger_settings.u_ramp);
    *i = ramp_output(channel_state.i_set, t, trigger_settings.i_ramp);

    if (t >= trigger_settings.u_ramp && t >= trigger_settings.i_ramp) {
        trigger_state.done = true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The list mode: BB3+ keeps the list and sends the steps from a small buffer

static volatile list_point_t *list_point(uint32_t step) {
    if (trigger_state.list_cyclic_length > 0) {
        return &trigger_state.list_buffer[step % trigger_state.list_cyclic_length];
    }
    return &trigger_state.list_buffer[step % LIST_BUFFER_STEPS];
}

static bool list_has_step(uint32_t step) {
    if (trigger_state.list_cyclic_length > 0) {
        return trigger_state.list_next_needed >= trigger_state.list_cyclic_length;
    }
    return step < trigger_state.list_next_needed;
}

static void list_next_step(void) {
    uint32_t step = trigger_state.list_step_started ? trigger_state.list_step + 1 : 0;

    if (trigger_state.list_steps != 0 && step >= trigger_state.list_steps) {
        trigger_state.done = true;
        return;
    }

    if (!trigger_state.list_defined || !list_has_step(step)) {
        trigger_state.underrun = true;
        trigger_state.done = true;
        return;
    }

    const volatile list_point_t *point = list_point(step);
    trigger_state.list_step = step;
    trigger_state.list_step_started = true;
    trigger_state.list_u = point->u;
    trigger_state.list_i = point->i;
    trigger_state.list_dwell_ticks = (uint32_t)(point->dwell * TICKS_PER_SECOND + 0.5f);
    if (trigger_state.list_dwell_ticks == 0) {
        trigger_state.list_dwell_ticks = 1;
    }
}

static void list_output(float *u, float *i) {
    if (trigger_state.list_dwell_ticks == 0 && !trigger_state.done) {
        list_next_step();
    }
    if (trigger_state.list_dwell_ticks > 0) {
        trigger_state.list_dwell_ticks--;
    }

    // also at the end: the last step stays until trigger_tick() does what comes
    // next. The set values are not what the output should go to.
    *u = trigger_state.list_u;
    *i = trigger_state.list_i;
}

static void list_reset(void) {
    trigger_state.list_defined = false;
    trigger_state.list_next_needed = 0;
    trigger_state.list_step = 0;
    trigger_state.list_step_started = false;
    trigger_state.list_dwell_ticks = 0;
}

bb3_scpi_error_t trigger_list_define(uint32_t steps, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length) {
    if (bb3_trigger_get_state() == BB3_TRIGGER_STATE_EXECUTING) {
        return BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    if (cyclic_length > LIST_BUFFER_STEPS) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    list_reset();
    trigger_state.list_defined = true;
    trigger_state.list_steps = steps;
    trigger_state.list_cyclic_length = cyclic_length;
    trigger_state.list_first_u = first_u;
    trigger_state.list_first_i = first_i;
    trigger_state.list_last_u = last_u;
    trigger_state.list_last_i = last_i;
    return 0;
}

// BB3+ can send a step again, so only the step that is needed next is taken
bb3_scpi_error_t trigger_list_data(uint32_t first_step, const uint8_t *data, uint32_t length) {
    if (!trigger_state.list_defined) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }
    if (length % LIST_POINT_SIZE != 0) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    uint32_t count = length / LIST_POINT_SIZE;
    for (uint32_t i = 0; i < count; i++, data += LIST_POINT_SIZE) {
        uint32_t step = first_step + i;
        if (step != trigger_state.list_next_needed) {
            continue;
        }

        bool has_room = trigger_state.list_cyclic_length > 0 ?
            step < trigger_state.list_cyclic_length :
            step - trigger_state.list_step < LIST_BUFFER_STEPS;
        if (!has_room || (trigger_state.list_steps != 0 && step >= trigger_state.list_steps)) {
            break;
        }

        list_point_t point;
        memcpy(&point, data, LIST_POINT_SIZE);
        if (!(point.dwell >= LIST_DWELL_MIN && point.dwell <= LIST_DWELL_MAX)) {
            return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
        }
        *list_point(step) = point;

        // last: on a real board output_tick() can run at any moment
        trigger_state.list_next_needed = step + 1;
    }

    return 0;
}

void trigger_list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free_steps, bool *underrun) {
    *step = trigger_state.list_step;
    *next_step = trigger_state.list_next_needed;
    *underrun = trigger_state.list_underrun;

    if (trigger_state.list_cyclic_length > 0) {
        uint32_t held = trigger_state.list_next_needed < trigger_state.list_cyclic_length ? trigger_state.list_next_needed : trigger_state.list_cyclic_length;
        *free_steps = trigger_state.list_cyclic_length - held;
    } else {
        uint32_t held = trigger_state.list_next_needed - trigger_state.list_step;
        *free_steps = held < LIST_BUFFER_STEPS ? LIST_BUFFER_STEPS - held : 0;
    }
}

// TRIGger:EXIT:CONDition. BB3+ goes to standby by itself for
// BB3_LIST_STOP_STANDBY.
static void list_stop_action(void) {
    if (trigger_settings.list_stop == BB3_LIST_STOP_SET_TO_FIRST_STEP) {
        channel_set_voltage(trigger_state.list_first_u);
        channel_state.i_set = trigger_state.list_first_i;
    } else if (trigger_settings.list_stop == BB3_LIST_STOP_SET_TO_LAST_STEP) {
        channel_set_voltage(trigger_state.list_last_u);
        channel_state.i_set = trigger_state.list_last_i;
    } else {
        channel_state.u_set = 0;
        channel_state.i_set = 0;
        channel_output_enable(false);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The output

static float clamp(float value, float max) {
    if (!(value > 0)) {
        return 0;
    }
    return value > max ? max : value;
}

void output_tick(void) {
    float u = channel_state.u_set;
    float i = channel_get_i_set_share();

    if (trigger_state.running) {
        bb3_trigger_mode_t mode = trigger_get_mode();
        if (mode == BB3_TRIGGER_MODE_STEP) {
            step_output(&u, &i);
        } else if (mode == BB3_TRIGGER_MODE_LIST) {
            list_output(&u, &i);
        } else if (mode == BB3_TRIGGER_MODE_FUNCGEN) {
            u = bb3_waveform_get_value(&trigger_state.waveform, trigger_state.ticks);
        }
        trigger_state.ticks++;
    }

    hw_set_levels(clamp(u, U_MAX), clamp(i, I_MAX));
}


////////////////////////////////////////////////////////////////////////////////
// The run

// The trigger started the run, the state is EXECUTING
static void start(void) {
    // the output turned off here must not stop the run, so this comes first
    if (!trigger_settings.output_state) {
        channel_output_enable(false);
    }

    trigger_state.ticks = 0;
    trigger_state.done = false;
    trigger_state.underrun = false;
    trigger_state.list_step = 0;
    trigger_state.list_step_started = false;
    trigger_state.list_dwell_ticks = 0;
    trigger_state.list_u = 0;
    trigger_state.list_i = 0;
    trigger_state.running = true;

    // after running is set: until then a tick would send these levels straight
    // to the DACs, and the ramp must start from 0
    if (trigger_get_mode() == BB3_TRIGGER_MODE_STEP) {
        channel_set_voltage(trigger_settings.u_level);
        channel_state.i_set = trigger_settings.i_level;
    }

    // The DACs still hold the values from before the run. The output turns on
    // in trigger_tick(), after a tick has set the first values of the run.
    trigger_state.output_on_pending = trigger_settings.output_state;
}

static void finish(void) {
    trigger_state.running = false;
    trigger_state.output_on_pending = false;
    trigger_state.done = false;
    bb3_trigger_finish();
}

void trigger_tick(void) {
    if (trigger_state.output_on_pending && trigger_state.ticks > 0) {
        trigger_state.output_on_pending = false;
        if (channel_output_enable(true)) {
            // a protection tripped while the run was waiting for the trigger
            finish();
        }
    }

    if (trigger_state.running && trigger_state.done) {
        if (trigger_state.underrun) {
            trigger_state.list_underrun = true;
            bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, true);
            bb3_status_push_event(BB3_EVENT_TYPE_ERROR, CHANNEL_POWER, "List underrun");
        }

        // before finish(), because after it the output follows the set values
        if (trigger_get_mode() == BB3_TRIGGER_MODE_LIST) {
            list_stop_action();
        }
        finish();
    }
}

// A protection tripped or the user turned the output off
void trigger_on_output_disabled(void) {
    if (trigger_state.running) {
        finish();
    }
}

////////////////////////////////////////////////////////////////////////////////
// INITiate and ABORt

bb3_trigger_mode_t trigger_get_mode(void) {
    return trigger_settings.u_mode != BB3_TRIGGER_MODE_FIXED ? trigger_settings.u_mode : trigger_settings.i_mode;
}

bool trigger_is_armed_mode(void) {
    return trigger_settings.u_mode != BB3_TRIGGER_MODE_FIXED || trigger_settings.i_mode != BB3_TRIGGER_MODE_FIXED;
}

// BB3+ checks the lists before INITiate, the rest is up to the module
static bool is_over_power_limit(void) {
    if (trigger_settings.u_mode == BB3_TRIGGER_MODE_STEP) {
        return trigger_settings.u_level * trigger_settings.i_level > P_MAX;
    }
    if (trigger_settings.u_mode == BB3_TRIGGER_MODE_FUNCGEN) {
        float min, max;
        bb3_waveform_get_range(&trigger_settings.funcgen, &min, &max);
        return max * channel_state.i_set > P_MAX;
    }
    return false;
}

// A list or a ramp runs the voltage and the current, as in the DCP405+. The
// function generator drives only the voltage, the current stays at its set
// value.
static bool are_modes_compatible(void) {
    if (trigger_settings.u_mode == BB3_TRIGGER_MODE_FUNCGEN) {
        return trigger_settings.i_mode == BB3_TRIGGER_MODE_FIXED;
    }
    return trigger_settings.u_mode == trigger_settings.i_mode;
}

// INITiate, not while EXECUTING (the runtime checks that)
static bb3_scpi_error_t initiate(uint32_t *channels) {
    // a channel in the fixed mode doesn't take part in the run
    if (trigger_is_armed_mode()) {
        if (channel_is_tripped()) {
            return BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
        }
        if (!are_modes_compatible()) {
            return BB3_SCPI_ERROR_INCOMPATIBLE_TRANSIENT_MODES;
        }
        if (is_over_power_limit()) {
            return BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED;
        }
    }

    // BB3+ sends the list after this
    list_reset();
    trigger_state.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    *channels = trigger_is_armed_mode() ? 1U << CHANNEL_POWER : 0;
    return 0;
}

// ABORt, the state is IDLE already
static void abort_run(void) {
    // in this order, so the output doesn't go back to the set values first
    if (trigger_state.running) {
        channel_output_enable(false);
        finish();
    }

    list_reset();
}

static const bb3_trigger_callbacks_t trigger_callbacks = {
    .initiate = initiate,
    .start = start,
    .abort = abort_run,
};

void trigger_init(void) {
    bb3_trigger_init(&trigger_callbacks);
}

void trigger_reset(void) {
    bb3_trigger_abort();

    trigger_state.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    trigger_settings.u_mode = BB3_TRIGGER_MODE_FIXED;
    trigger_settings.i_mode = BB3_TRIGGER_MODE_FIXED;
    trigger_settings.u_level = 0;
    trigger_settings.i_level = 0;
    trigger_settings.u_ramp = RAMP_DURATION_DEF;
    trigger_settings.i_ramp = RAMP_DURATION_DEF;
    trigger_settings.output_delay = 0;
    trigger_settings.output_state = true;
    trigger_settings.list_stop = BB3_LIST_STOP_OUTPUT_OFF;

    trigger_settings.funcgen.waveform = BB3_WAVEFORM_DC;
    trigger_settings.funcgen.frequency = FUNCGEN_FREQUENCY_DEF;
    trigger_settings.funcgen.phase_shift = 0;
    trigger_settings.funcgen.amplitude = U_MAX / 2.0f;
    trigger_settings.funcgen.offset = 0;
    trigger_settings.funcgen.duty = FUNCGEN_DUTY_DEF;
    bb3_waveform_init(&trigger_state.waveform, &trigger_settings.funcgen, TICKS_PER_SECOND);
}
