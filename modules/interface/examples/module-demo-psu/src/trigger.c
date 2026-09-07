#include "module.h"

#include <math.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// The trigger, ramps, lists and the function generator. BB3+ runs the trigger
// (sources, delay, INITiate) and drives the module with four internal commands,
// see "Trigger" in docs/module_protocol.md:
//
//          INITiate             *TRG + sync pulse           the run ended
//     IDLE ----------> INITIATED -----------------> EXECUTING ----------> FINISHED
//
// output_tick() makes the output during a run. On a real board it is a timer
// interrupt, so it never calls the runtime: it sets a flag, and trigger_tick()
// handles the flag in the main loop.

#define PI_F 3.14159265f
#define TICKS_PER_SECOND ((float)READINGS_PER_SECOND)

// The phase of a waveform is an unsigned 32-bit number: its whole range is one
// period. It wraps around by itself, and adding a small step to it, unlike to a
// float angle, loses no precision.
#define PHASE_RANGE 4294967296.0f

// the values come from a decimal text
#define LIMIT_TOLERANCE 1E-6f

// f32 voltage, f32 current, f32 dwell
#define LIST_POINT_SIZE 12U

typedef struct {
    float u;
    float i;
    float dwell;
} list_point_t;

trigger_settings_t trg;

static struct {
    uint8_t state; // BB3_TRIGGER_STATE_...

    // *TRG received, the SYNC field comes next
    bool trg_pending;
    // the SYNC field received, the sync pulse comes next
    volatile bool trg_armed;
    // the pulse came, trigger_tick() starts the run
    volatile bool start_requested;

    // a run is in progress, output_tick() makes the output
    volatile bool running;
    // the output turns on after the first tick of the run
    bool output_on_pending;
    // set by output_tick(), handled by trigger_tick()
    volatile bool done;
    volatile bool underrun;

    // the time since the start, in ticks, and the phase of the waveform
    volatile uint32_t ticks;
    uint32_t phase;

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
} tr;

static void set_state(uint8_t state) {
    tr.state = state;
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_TRIG, state == BB3_TRIGGER_STATE_INITIATED);
}

uint8_t trigger_get_state(void) {
    return tr.state;
}

bool trigger_is_locked(void) {
    return tr.state == BB3_TRIGGER_STATE_INITIATED || tr.state == BB3_TRIGGER_STATE_EXECUTING;
}

////////////////////////////////////////////////////////////////////////////////
// The function generator

// t is 0 .. 2 PI. These are the same shapes as in BB3+, so the preview on its
// function generator page matches the output.
static float waveform_shape(uint8_t waveform, float t, float duty) {
    switch (waveform) {
    case BB3_WAVEFORM_SINE:
        return sinf(t);
    case BB3_WAVEFORM_HALF_RECTIFIED:
        return t < PI_F ? 2.0f * sinf(t) : 0.0f;
    case BB3_WAVEFORM_FULL_RECTIFIED:
        return 2.0f * sinf(t / 2.0f);
    case BB3_WAVEFORM_TRIANGLE:
        if (t < PI_F / 2.0f) {
            return t / (PI_F / 2.0f);
        }
        if (t < 3.0f * PI_F / 2.0f) {
            return 1.0f - (t - PI_F / 2.0f) / (PI_F / 2.0f);
        }
        return -1.0f + (t - 3.0f * PI_F / 2.0f) / (PI_F / 2.0f);
    case BB3_WAVEFORM_SQUARE:
        return t < PI_F ? 1.0f : -1.0f;
    case BB3_WAVEFORM_PULSE:
        return t < duty * 2.0f * PI_F / 100.0f ? 1.0f : -1.0f;
    case BB3_WAVEFORM_SAWTOOTH:
        return -1.0f + t / PI_F;
    default:
        return 0.0f;
    }
}

static float funcgen_output(void) {
    uint32_t phase = tr.phase + (uint32_t)(fmodf(trg.phase_shift, 360.0f) / 360.0f * PHASE_RANGE);
    float t = phase / PHASE_RANGE * 2.0f * PI_F;
    float shape = waveform_shape(trg.waveform, t, trg.duty);

    tr.phase += (uint32_t)(trg.frequency / TICKS_PER_SECOND * PHASE_RANGE);

    if (trg.waveform == BB3_WAVEFORM_DC) {
        return trg.amplitude;
    }
    return trg.offset + trg.amplitude * shape / 2.0f;
}

static bool is_rectified(uint8_t waveform) {
    return waveform == BB3_WAVEFORM_HALF_RECTIFIED || waveform == BB3_WAVEFORM_FULL_RECTIFIED;
}

// The lowest and the highest value of a waveform
static void get_waveform_range(uint8_t waveform, float amplitude, float offset, float *min, float *max) {
    if (waveform == BB3_WAVEFORM_DC) {
        *min = amplitude;
        *max = amplitude;
    } else if (is_rectified(waveform)) {
        *min = offset;
        *max = offset + amplitude;
    } else {
        *min = offset - amplitude / 2.0f;
        *max = offset + amplitude / 2.0f;
    }
}

static bool is_waveform_in_range(float amplitude, float offset) {
    float min, max;
    get_waveform_range(trg.waveform, amplitude, offset, &min, &max);
    return min >= -LIMIT_TOLERANCE && max <= U_MAX + LIMIT_TOLERANCE;
}

// A new shape keeps the range of the old one, so the output doesn't jump out of
// its limits. A DC level becomes a waveform from 0 to that level.
void trigger_set_waveform(uint8_t waveform) {
    float min, max;
    get_waveform_range(trg.waveform, trg.amplitude, trg.offset, &min, &max);
    if (trg.waveform == BB3_WAVEFORM_DC) {
        min = 0;
    }

    if (waveform == BB3_WAVEFORM_DC) {
        trg.amplitude = (min + max) / 2.0f;
        trg.offset = 0;
    } else {
        trg.amplitude = max - min;
        trg.offset = is_rectified(waveform) ? min : (min + max) / 2.0f;
    }
    trg.waveform = waveform;
}

int trigger_set_amplitude(float amplitude) {
    if (!is_waveform_in_range(amplitude, trg.offset)) {
        return MODULE_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    trg.amplitude = amplitude;
    return 0;
}

int trigger_set_offset(float offset) {
    if (!is_waveform_in_range(trg.amplitude, offset)) {
        return MODULE_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    trg.offset = offset;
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
    float t = tr.ticks / TICKS_PER_SECOND - trg.output_delay;

    *u = ramp_output(ch.u_set, t, trg.u_ramp);
    *i = ramp_output(ch.i_set, t, trg.i_ramp);

    if (t >= trg.u_ramp && t >= trg.i_ramp) {
        tr.done = true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The list mode: BB3+ keeps the list and sends the steps from a small buffer

static volatile list_point_t *list_point(uint32_t step) {
    if (tr.list_cyclic_length > 0) {
        return &tr.list_buffer[step % tr.list_cyclic_length];
    }
    return &tr.list_buffer[step % LIST_BUFFER_STEPS];
}

static bool list_has_step(uint32_t step) {
    if (tr.list_cyclic_length > 0) {
        return tr.list_next_needed >= tr.list_cyclic_length;
    }
    return step < tr.list_next_needed;
}

static void list_next_step(void) {
    uint32_t step = tr.list_step_started ? tr.list_step + 1 : 0;

    if (tr.list_steps != 0 && step >= tr.list_steps) {
        tr.done = true;
        return;
    }

    if (!tr.list_defined || !list_has_step(step)) {
        tr.underrun = true;
        tr.done = true;
        return;
    }

    const volatile list_point_t *point = list_point(step);
    tr.list_step = step;
    tr.list_step_started = true;
    tr.list_u = point->u;
    tr.list_i = point->i;
    tr.list_dwell_ticks = (uint32_t)(point->dwell * TICKS_PER_SECOND + 0.5f);
    if (tr.list_dwell_ticks == 0) {
        tr.list_dwell_ticks = 1;
    }
}

static void list_output(float *u, float *i) {
    if (tr.list_dwell_ticks == 0 && !tr.done) {
        list_next_step();
    }
    if (tr.list_dwell_ticks > 0) {
        tr.list_dwell_ticks--;
    }

    // also at the end: the last step stays until trigger_tick() does what comes
    // next. The set values are not what the output should go to.
    *u = tr.list_u;
    *i = tr.list_i;
}

static void list_reset(void) {
    tr.list_defined = false;
    tr.list_next_needed = 0;
    tr.list_step = 0;
    tr.list_step_started = false;
    tr.list_dwell_ticks = 0;
}

int list_define(uint32_t steps, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length) {
    if (tr.state == BB3_TRIGGER_STATE_EXECUTING) {
        return ERROR_TRIGGER_ACTIVE;
    }
    if (cyclic_length > LIST_BUFFER_STEPS) {
        return MODULE_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    list_reset();
    tr.list_defined = true;
    tr.list_steps = steps;
    tr.list_cyclic_length = cyclic_length;
    tr.list_first_u = first_u;
    tr.list_first_i = first_i;
    tr.list_last_u = last_u;
    tr.list_last_i = last_i;
    return 0;
}

// BB3+ can send a step again, so only the step that is needed next is taken
int list_data(uint32_t first_step, const uint8_t *data, uint32_t length) {
    if (!tr.list_defined) {
        return MODULE_SCPI_ERROR_EXECUTION_ERROR;
    }
    if (length % LIST_POINT_SIZE != 0) {
        return MODULE_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    uint32_t count = length / LIST_POINT_SIZE;
    for (uint32_t i = 0; i < count; i++, data += LIST_POINT_SIZE) {
        uint32_t step = first_step + i;
        if (step != tr.list_next_needed) {
            continue;
        }

        bool has_room = tr.list_cyclic_length > 0 ?
            step < tr.list_cyclic_length :
            step - tr.list_step < LIST_BUFFER_STEPS;
        if (!has_room || (tr.list_steps != 0 && step >= tr.list_steps)) {
            break;
        }

        list_point_t point;
        memcpy(&point, data, LIST_POINT_SIZE);
        if (!(point.dwell >= LIST_DWELL_MIN && point.dwell <= LIST_DWELL_MAX)) {
            return MODULE_SCPI_ERROR_DATA_OUT_OF_RANGE;
        }
        *list_point(step) = point;

        // last: on a real board output_tick() can run at any moment
        tr.list_next_needed = step + 1;
    }

    return 0;
}

void list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free_steps, bool *underrun) {
    *step = tr.list_step;
    *next_step = tr.list_next_needed;
    *underrun = tr.list_underrun;

    if (tr.list_cyclic_length > 0) {
        uint32_t held = tr.list_next_needed < tr.list_cyclic_length ? tr.list_next_needed : tr.list_cyclic_length;
        *free_steps = tr.list_cyclic_length - held;
    } else {
        uint32_t held = tr.list_next_needed - tr.list_step;
        *free_steps = held < LIST_BUFFER_STEPS ? LIST_BUFFER_STEPS - held : 0;
    }
}

// TRIGger:EXIT:CONDition. BB3+ goes to standby by itself for LIST_STOP_STANDBY.
static void list_stop_action(void) {
    if (trg.list_stop == LIST_STOP_FIRST_STEP) {
        ch.u_set = tr.list_first_u;
        ch.i_set = tr.list_first_i;
    } else if (trg.list_stop == LIST_STOP_LAST_STEP) {
        ch.u_set = tr.list_last_u;
        ch.i_set = tr.list_last_i;
    } else {
        ch.u_set = 0;
        ch.i_set = 0;
        ch_output_enable(false);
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
    float u = ch.u_set;
    float i = ch.i_set;

    if (tr.running) {
        if (trg.mode == TRIGGER_MODE_STEP) {
            step_output(&u, &i);
        } else if (trg.mode == TRIGGER_MODE_LIST) {
            list_output(&u, &i);
        } else if (trg.mode == TRIGGER_MODE_FUNCGEN) {
            u = funcgen_output();
        }
        tr.ticks++;
    }

    hw_set_levels(clamp(u, U_MAX), clamp(i, I_MAX));
}

////////////////////////////////////////////////////////////////////////////////
// The run

static void start(void) {
    // the output turned off here must not stop the run, so this comes first
    if (!trg.output_state) {
        ch_output_enable(false);
    }

    tr.ticks = 0;
    tr.phase = 0;
    tr.done = false;
    tr.underrun = false;
    tr.list_step = 0;
    tr.list_step_started = false;
    tr.list_dwell_ticks = 0;
    tr.list_u = 0;
    tr.list_i = 0;
    set_state(BB3_TRIGGER_STATE_EXECUTING);
    tr.running = true;

    // after running is set: until then a tick would send these levels straight
    // to the DACs, and the ramp must start from 0
    if (trg.mode == TRIGGER_MODE_STEP) {
        ch.u_set = trg.u_level;
        ch.i_set = trg.i_level;
    }

    // The DACs still hold the values from before the run. The output turns on
    // in trigger_tick(), after a tick has set the first values of the run.
    tr.output_on_pending = trg.output_state;
}

static void finish(void) {
    tr.running = false;
    tr.output_on_pending = false;
    tr.done = false;
    set_state(BB3_TRIGGER_STATE_FINISHED);
}

void trigger_tick(void) {
    if (tr.start_requested) {
        tr.start_requested = false;
        if (tr.state == BB3_TRIGGER_STATE_INITIATED) {
            start();
        }
    }

    if (tr.output_on_pending && tr.ticks > 0) {
        tr.output_on_pending = false;
        if (!ch_output_enable(true)) {
            // a protection tripped while the run was waiting for the trigger
            finish();
        }
    }

    if (tr.running && tr.done) {
        if (tr.underrun) {
            tr.list_underrun = true;
            bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, true);
            bb3_status_push_event(BB3_EVENT_TYPE_ERROR, CHANNEL_POWER, "List underrun");
        }

        // before finish(), because after it the output follows the set values
        if (trg.mode == TRIGGER_MODE_LIST) {
            list_stop_action();
        }
        finish();
    }
}

// A protection tripped or the user turned the output off
void trigger_on_output_disabled(void) {
    if (tr.running) {
        finish();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The commands of BB3+

// BB3+ checks the lists before INITiate, the rest is up to the module
static bool is_over_power_limit(void) {
    if (trg.mode == TRIGGER_MODE_STEP) {
        return trg.u_level * trg.i_level > P_MAX;
    }
    if (trg.mode == TRIGGER_MODE_FUNCGEN) {
        float min, max;
        get_waveform_range(trg.waveform, trg.amplitude, trg.offset, &min, &max);
        return max * ch.i_set > P_MAX;
    }
    return false;
}

int trigger_initiate(void) {
    if (tr.state == BB3_TRIGGER_STATE_EXECUTING) {
        return ERROR_INIT_IGNORED;
    }

    // a channel in the fixed mode doesn't take part in the run
    if (trg.mode != TRIGGER_MODE_FIXED) {
        if (ch_is_tripped()) {
            return ERROR_CLEAR_PROTECTION_FIRST;
        }
        if (is_over_power_limit()) {
            return ERROR_POWER_LIMIT_EXCEEDED;
        }
    }

    tr.trg_pending = false;
    tr.trg_armed = false;
    tr.start_requested = false;

    // BB3+ sends the list after this
    list_reset();
    tr.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    set_state(trg.mode != TRIGGER_MODE_FIXED ? BB3_TRIGGER_STATE_INITIATED : BB3_TRIGGER_STATE_IDLE);
    return 0;
}

void trigger_start_on_sync(void) {
    if (tr.state == BB3_TRIGGER_STATE_INITIATED) {
        tr.trg_pending = true;
    }
}

void trigger_on_sync_field(void) {
    if (tr.trg_pending) {
        tr.trg_pending = false;
        tr.trg_armed = true;
    }
}

// This runs like an interrupt, so it only records the pulse
void trigger_on_sync_pulse(void) {
    if (tr.trg_armed) {
        tr.trg_armed = false;
        tr.start_requested = true;
    }
}

void trigger_abort(void) {
    tr.trg_pending = false;
    tr.trg_armed = false;
    tr.start_requested = false;

    // in this order, so the output doesn't go back to the set values first
    if (tr.running) {
        ch_output_enable(false);
        finish();
    }

    list_reset();
    set_state(BB3_TRIGGER_STATE_IDLE);
}

void trigger_reset(void) {
    trigger_abort();

    tr.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    trg.mode = TRIGGER_MODE_FIXED;
    trg.u_level = 0;
    trg.i_level = 0;
    trg.u_ramp = RAMP_DURATION_DEF;
    trg.i_ramp = RAMP_DURATION_DEF;
    trg.output_delay = 0;
    trg.output_state = true;
    trg.list_stop = LIST_STOP_OUTPUT_OFF;

    trg.waveform = BB3_WAVEFORM_DC;
    trg.frequency = FUNCGEN_FREQUENCY_DEF;
    trg.phase_shift = 0;
    trg.amplitude = U_MAX / 2.0f;
    trg.offset = 0;
    trg.duty = FUNCGEN_DUTY_DEF;
}
