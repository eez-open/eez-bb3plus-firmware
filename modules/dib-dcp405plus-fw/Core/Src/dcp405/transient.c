#include "channel.h"

#include <math.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Transient modes, as in BB3 (psu/trigger.cpp, psu/ramp.cpp,
// psu/list_program.cpp and function_generator.cpp), run by the BB3+ trigger
// state (BB3P_FIELD_TAG_TRIGGER_STATE). When the state becomes EXECUTING, the
// output is set to the trigger output state (OUTPut:STATe:TRIGgered) and:
//
//   STEP: the output goes to the trigger levels (VOLTage|CURRent:TRIGgered),
//         after the output delay with a ramp (VOLTage|CURRent:RAMP:DURation)
//         executed by the DAC tick, finished when the ramps are done.
//   LIST: the points (kept on BB3+, BB3P_FIELD_TAG_POWER_LIST_POINTS) are set
//         one after another for their dwell time, finished after the last
//         step, then the list stop action (TRIGger:EXIT:CONDition).
//   FUNCgen: the waveforms (VOLTage|CURRent:FUNCtion:...) are executed by the
//         DAC tick until ABORt.
//
// When finished, the execution number is reported to BB3+
// (BB3P_FIELD_TAG_TRIGGER_FINISHED), so BB3+ ends the trigger. If the state
// leaves EXECUTING before (ABORt), the output is disabled.

// BB3 conf_advanced.h
#define FUNCGEN_FREQUENCY_MIN 0.01f
#define FUNCGEN_FREQUENCY_MAX 200.0f

// small tolerance, values come from the decimal text
#define LIMIT_TOLERANCE 1E-6f

#define LIST_RING_SIZE 16

typedef struct {
    float u;
    float i;
    float dwell;
} list_point_t;

static struct {
    // from BB3+, applied in tr_tick()
    uint8_t new_state;
    uint32_t new_execution;

    uint32_t execution;
    uint32_t finished_execution;

    // execution in progress
    bool running;
    uint8_t mode; // CH_TRIGGER_MODE_...

    // current range selection changed for the execution (list, function
    // generator), restored at the end
    bool range_modified;
    float saved_current_limit;

    // STEP
    bool step_started;
    uint32_t step_start_ms;
    bool step_done[2];

    // LIST
    list_point_t ring[LIST_RING_SIZE];
    uint32_t list_next_needed; // first step not received
    uint32_t list_step;        // step being executed
    bool list_applied;         // point of list_step is set
    bool list_have_end;
    uint64_t list_dwell_end_us;
    bool list_info;
    uint32_t list_num_steps;   // 0: infinite
    float list_max_i;
    float list_first_u, list_first_i;
    float list_last_u, list_last_i;

    // 64-bit time from hw_tick_us()
    uint32_t last_us;
    uint64_t now_us;
} tr;

static uint64_t now_us(void) {
    uint32_t us = hw_tick_us();
    tr.now_us += (uint32_t)(us - tr.last_us);
    tr.last_us = us;
    return tr.now_us;
}

////////////////////////////////////////////////////////////////////////////////
// Function generator parameters (BB3 function_generator.cpp)

static bool is_rectified(uint8_t waveform) {
    return waveform == CH_WAVEFORM_HALF_RECTIFIED || waveform == CH_WAVEFORM_FULL_RECTIFIED;
}

// BB3 getFunctionGeneratorAmplitudeInfo
static void get_amplitude_limits(uint8_t resource, float *min, float *max) {
    if (resource == CH_RESOURCE_U) {
        *min = ch_params.U_MIN;
        *max = ch_params.U_MAX;
    } else {
        *min = ch_params.I_MIN;
        *max = ch_params.I_MAX;
    }
}

// waveform min and max value, BB3 getMin and getMax
static void get_waveform_limits(const ch_funcgen_t *params, float *min, float *max) {
    if (params->waveform == CH_WAVEFORM_DC) {
        *min = *max = params->amplitude;
    } else if (is_rectified(params->waveform)) {
        *min = params->offset;
        *max = params->offset + params->amplitude;
    } else {
        *min = params->offset - params->amplitude / 2.0f;
        *max = params->offset + params->amplitude / 2.0f;
    }
}

// BB3 initWaveformParameters
static void set_default_funcgen(uint8_t resource) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);

    ch_funcgen_t *params = &ch.funcgen[resource];
    params->waveform = CH_WAVEFORM_DC;
    params->frequency = 10.0f;
    params->phase_shift = 0;
    params->amplitude = (min + max) / 2.0f;
    params->offset = 0;
    params->duty = 25.0f;
}

////////////////////////////////////////////////////////////////////////////////
// Current range during the execution: as in BB3, with the BEST selection the
// range is fixed for the whole execution by its max current

static void select_execution_range(float max_current) {
    if (ch.current_range_selection_mode != CH_CURRENT_RANGE_SELECTION_USE_BOTH || tr.range_modified) {
        return;
    }
    tr.saved_current_limit = ch.i_limit;
    tr.range_modified = true;
    ch_set_current_range_selection_mode(max_current > ch_params.I_LOW_RANGE_MAX ?
        CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH : CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW);
}

static void restore_execution_range(void) {
    if (tr.range_modified) {
        tr.range_modified = false;
        ch_set_current_range_selection_mode(CH_CURRENT_RANGE_SELECTION_USE_BOTH);
        ch_set_current_limit(tr.saved_current_limit);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Function generator execution

static void funcgen_apply(uint8_t resource) {
    const ch_funcgen_t *params = &ch.funcgen[resource];

    float value_min = params->offset - params->amplitude / 2.0f;
    float value_max = params->offset + params->amplitude / 2.0f;
    float offset = params->offset;
    if (params->waveform == CH_WAVEFORM_DC) {
        value_min = value_max = offset = params->amplitude;
    }

    float offset_dac, amplitude_dac;
    if (resource == CH_RESOURCE_U) {
        offset_dac = ch_voltage_to_dac(offset);
        amplitude_dac = ch_voltage_to_dac(value_max) - ch_voltage_to_dac(value_min);
    } else {
        offset_dac = ch_current_to_dac(offset, ch.current_range);
        amplitude_dac = ch_current_to_dac(value_max, ch.current_range) - ch_current_to_dac(value_min, ch.current_range);
    }

    hw_set_dac_waveform(resource, params->waveform, params->frequency, params->phase_shift, amplitude_dac, offset_dac, params->duty);
}

static void funcgen_start(void) {
    float min, max;
    get_waveform_limits(&ch.funcgen[CH_RESOURCE_I], &min, &max);
    select_execution_range(max);

    for (uint8_t resource = 0; resource < 2; resource++) {
        ch.transient_dac[resource] = true;
        funcgen_apply(resource);
    }
}

void tr_funcgen_changed(uint8_t resource) {
    if (tr.running && tr.mode == CH_TRIGGER_MODE_FUNCGEN && ch.output_enabled) {
        funcgen_apply(resource);
    }
}

static void on_funcgen_changed(uint8_t resource) {
    if (tr.running && tr.mode == CH_TRIGGER_MODE_FUNCGEN && ch.output_enabled) {
        funcgen_apply(resource);
    }
}

bool tr_get_funcgen_value(uint8_t resource, float *value) {
    if (!tr.running || tr.mode != CH_TRIGGER_MODE_FUNCGEN || !ch.transient_dac[resource]) {
        return false;
    }

    float shape;
    if (!hw_get_dac_waveform_shape(resource, &shape)) {
        // e.g. inhibited
        return false;
    }

    // as in funcgen_apply
    const ch_funcgen_t *params = &ch.funcgen[resource];
    if (params->waveform == CH_WAVEFORM_DC) {
        *value = params->amplitude;
    } else {
        *value = params->offset + params->amplitude * shape / 2.0f;
    }
    *value = resource == CH_RESOURCE_U ? ch_round_voltage(*value) : ch_round_current(*value);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// STEP execution (BB3 ramp.cpp)

static bool step_has_ramp(uint8_t resource) {
    float min_duration = resource == CH_RESOURCE_U ? CH_U_RAMP_DURATION_MIN_VALUE : CH_RAMP_DURATION_MIN_VALUE;
    return !(ch.output_delay < CH_OUTPUT_DELAY_DURATION_MIN_VALUE && ch.ramp_duration[resource] < min_duration);
}

static void step_set_level(uint8_t resource) {
    if (resource == CH_RESOURCE_U) {
        ch_set_voltage(ch.trigger_level[CH_RESOURCE_U]);
    } else {
        ch_set_current(ch.trigger_level[CH_RESOURCE_I]);
    }
}

static void step_start(void) {
    tr.step_started = false;
    for (uint8_t resource = 0; resource < 2; resource++) {
        tr.step_done[resource] = !step_has_ramp(resource);
        if (!tr.step_done[resource]) {
            // the set value is the trigger level, the DAC stays at 0 until the
            // ramp starts (the output is enabled)
            ch.transient_dac[resource] = true;
            if (resource == CH_RESOURCE_U) {
                hw_set_u_dac(0);
            } else {
                hw_set_i_dac(0);
            }
        }
        step_set_level(resource);
    }
}

// returns true when finished
static bool step_tick(void) {
    // the ramps start when the output is enabled
    if (!ch.output_enabled) {
        return false;
    }

    uint32_t now = hw_tick_ms();

    if (!tr.step_started) {
        tr.step_started = true;
        tr.step_start_ms = now;
        for (uint8_t resource = 0; resource < 2; resource++) {
            if (!tr.step_done[resource]) {
                float dac = resource == CH_RESOURCE_U ?
                    ch_voltage_to_dac(ch.trigger_level[resource]) :
                    ch_current_to_dac(ch.trigger_level[resource], ch.current_range);
                hw_set_dac_ramp(resource, ch.output_delay, ch.ramp_duration[resource], ch_dac_clamp(dac));
            }
        }
    }

    float elapsed = (now - tr.step_start_ms) / 1000.0f;
    for (uint8_t resource = 0; resource < 2; resource++) {
        if (!tr.step_done[resource] && elapsed >= ch.output_delay + ch.ramp_duration[resource]) {
            tr.step_done[resource] = true;
            ch.transient_dac[resource] = false;
            ch_apply_dacs();
        }
    }

    return tr.step_done[CH_RESOURCE_U] && tr.step_done[CH_RESOURCE_I];
}

////////////////////////////////////////////////////////////////////////////////
// LIST execution (BB3 list_program.cpp)

static void list_reset(void) {
    tr.list_next_needed = 0;
    tr.list_step = 0;
    tr.list_applied = false;
    tr.list_have_end = false;
    tr.list_info = false;
}

static void list_start(void) {
    tr.list_step = 0;
    tr.list_applied = false;
    tr.list_have_end = false;
    if (tr.list_info) {
        select_execution_range(tr.list_max_i);
    }
    ch_set_voltage(0);
    ch_set_current(0);
}

// BB3 setListValue, returns false if a limit is exceeded
static bool list_set_value(float u, float i) {
    if (ch_is_voltage_limit_exceeded(u) || ch_is_current_limit_exceeded(i) || ch_is_power_limit_exceeded(u, i)) {
        return false;
    }
    if (ch.u_set != u) {
        ch_set_voltage(u);
    }
    if (ch.i_set != i) {
        ch_set_current(i);
    }
    return true;
}

static void stop(bool output_off);

static void finish(void) {
    tr.running = false;
    tr.finished_execution = tr.execution;
    for (uint8_t resource = 0; resource < 2; resource++) {
        ch.transient_dac[resource] = false;
    }
    restore_execution_range();
    ch_apply_dacs();
}

// BB3 onTriggerFinished
static void list_stop_action(void) {
    switch (ch.trigger_on_list_stop) {
    case CH_LIST_STOP_SET_TO_FIRST_STEP:
        list_set_value(tr.list_first_u, tr.list_first_i);
        break;
    case CH_LIST_STOP_SET_TO_LAST_STEP:
        list_set_value(tr.list_last_u, tr.list_last_i);
        break;
    default:
        // OUTPUT_OFF and STANDBY (BB3+ goes to the standby)
        ch_set_voltage(0);
        ch_set_current(0);
        ch_output_enable(false);
        break;
    }
}

// returns true when finished
static bool list_tick(void) {
    uint64_t now = now_us();

    for (int n = 0; n < LIST_RING_SIZE; n++) {
        if (!tr.list_applied) {
            if (tr.list_step >= tr.list_next_needed) {
                // the point is not received yet
                return false;
            }

            if (tr.list_step == 0 && tr.list_info) {
                select_execution_range(tr.list_max_i);
            }

            const list_point_t *point = &tr.ring[tr.list_step % LIST_RING_SIZE];
            if (!list_set_value(point->u, point->i)) {
                stop(true);
                return false;
            }
            tr.list_applied = true;

            uint64_t dwell_us = (uint64_t)(point->dwell * 1000000.0f);
            tr.list_dwell_end_us = (tr.list_have_end ? tr.list_dwell_end_us : now) + dwell_us;
            tr.list_have_end = true;
        }

        if ((int64_t)(now - tr.list_dwell_end_us) < 0) {
            return false;
        }

        uint32_t next = tr.list_step + 1;
        if (tr.list_info && tr.list_num_steps != 0 && next >= tr.list_num_steps) {
            return true;
        }

        if (next >= tr.list_next_needed) {
            // underrun, the dwell time of the next point starts when it is
            // received
            tr.list_have_end = false;
        }

        tr.list_step = next;
        tr.list_applied = false;
    }

    return false;
}

bool tr_get_list_request(uint32_t *first_step, uint8_t *num_points) {
    if (ch.trigger_mode[CH_RESOURCE_U] != CH_TRIGGER_MODE_LIST || ch.trigger_state == CH_TRIGGER_STATE_IDLE) {
        return false;
    }

    if (ch.trigger_state == CH_TRIGGER_STATE_EXECUTING && !tr.running) {
        return false;
    }

    if (tr.list_info && tr.list_num_steps != 0 && tr.list_next_needed >= tr.list_num_steps) {
        return false;
    }

    uint32_t held = tr.list_next_needed - tr.list_step;
    if (held >= LIST_RING_SIZE) {
        return false;
    }

    *first_step = tr.list_next_needed;
    *num_points = (uint8_t)(LIST_RING_SIZE - held);
    return true;
}

static float read_f32(const uint8_t *p) {
    float value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static uint32_t read_u32(const uint8_t *p) {
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

#define LIST_POINTS_HEADER_SIZE (4U + 5U * 4U + 4U + 1U)
#define LIST_POINT_SIZE (3U * 4U)

void tr_on_list_points(const uint8_t *data, uint32_t length) {
    if (length < LIST_POINTS_HEADER_SIZE) {
        return;
    }
    uint8_t n = data[LIST_POINTS_HEADER_SIZE - 1];
    if (length != LIST_POINTS_HEADER_SIZE + (uint32_t)n * LIST_POINT_SIZE) {
        return;
    }

    if (ch.trigger_mode[CH_RESOURCE_U] != CH_TRIGGER_MODE_LIST || ch.trigger_state == CH_TRIGGER_STATE_IDLE) {
        return;
    }

    tr.list_num_steps = read_u32(data);
    tr.list_max_i = read_f32(data + 4);
    tr.list_first_u = read_f32(data + 8);
    tr.list_first_i = read_f32(data + 12);
    tr.list_last_u = read_f32(data + 16);
    tr.list_last_i = read_f32(data + 20);
    tr.list_info = true;

    uint32_t first_step = read_u32(data + 24);
    const uint8_t *p = data + LIST_POINTS_HEADER_SIZE;
    for (uint8_t j = 0; j < n; j++, p += LIST_POINT_SIZE) {
        uint32_t step = first_step + j;
        if (step == tr.list_next_needed && tr.list_next_needed - tr.list_step < LIST_RING_SIZE) {
            list_point_t *point = &tr.ring[step % LIST_RING_SIZE];
            point->u = read_f32(p);
            point->i = read_f32(p + 4);
            point->dwell = read_f32(p + 8);
            tr.list_next_needed++;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Execution

static bool is_armed_mode(void) {
    return ch.trigger_mode[CH_RESOURCE_U] != CH_TRIGGER_MODE_FIXED || ch.trigger_mode[CH_RESOURCE_I] != CH_TRIGGER_MODE_FIXED;
}

static void start(void) {
    if (!is_armed_mode()) {
        tr.finished_execution = tr.execution;
        return;
    }

    // BB3 outputEnableOnNextSync(triggerOutputState): disabled before the
    // start (it would stop the execution), enabled after the start values are
    // set
    if (!ch.trigger_output_state && ch.output_enabled) {
        ch_output_enable(false);
    }

    tr.mode = ch.trigger_mode[CH_RESOURCE_U];
    tr.running = true;

    if (tr.mode == CH_TRIGGER_MODE_STEP) {
        step_start();
    } else if (tr.mode == CH_TRIGGER_MODE_LIST) {
        list_start();
    } else if (tr.mode == CH_TRIGGER_MODE_FUNCGEN) {
        funcgen_start();
    }

    if (ch.trigger_output_state && !ch.output_enabled) {
        ch_output_enable(true);
    }
}

// Stops the execution in progress (ABORt, list value can't be set), with the
// output disabled as in BB3 trigger::abort.
static void stop(bool output_off) {
    if (!tr.running) {
        return;
    }
    finish();
    if (output_off && ch.output_enabled) {
        ch_output_enable(false);
    }
}

void tr_on_output_disabled(void) {
    // as BB3 aborts the trigger when the output is disabled
    stop(false);
}

bool tr_is_running(void) {
    return tr.running;
}

void tr_set_trigger_state(uint8_t state) {
    tr.new_state = state;
}

void tr_set_trigger_execution(uint32_t execution) {
    tr.new_execution = execution;
}

void tr_tick(void) {
    uint8_t old_state = ch.trigger_state;
    uint8_t new_state = tr.new_state;

    bool new_execution = new_state == CH_TRIGGER_STATE_EXECUTING && tr.new_execution != tr.execution;

    if (old_state == CH_TRIGGER_STATE_EXECUTING && (new_state != CH_TRIGGER_STATE_EXECUTING || new_execution)) {
        // ABORt (or continuous initiation) before the end
        stop(true);
    }

    if (new_state != CH_TRIGGER_STATE_EXECUTING && old_state == CH_TRIGGER_STATE_EXECUTING) {
        // the next execution starts from the first list step
        list_reset();
    }

    if (new_state == CH_TRIGGER_STATE_IDLE) {
        list_reset();
    }

    ch.trigger_state = new_state;

    if (new_execution) {
        if (old_state == CH_TRIGGER_STATE_EXECUTING) {
            list_reset();
        }
        tr.execution = tr.new_execution;
        start();
    }

    if (!tr.running) {
        return;
    }

    bool finished = false;
    if (tr.mode == CH_TRIGGER_MODE_STEP) {
        finished = step_tick();
    } else if (tr.mode == CH_TRIGGER_MODE_LIST) {
        finished = list_tick();
        if (finished) {
            finish();
            list_stop_action();
        }
        return;
    }

    if (finished) {
        finish();
    }
}

bool tr_is_armed(void) {
    return is_armed_mode();
}

uint32_t tr_get_finished_execution(void) {
    return tr.finished_execution;
}

// BB3 checkTrigger for this channel (the lists are checked by BB3+)
int tr_get_init_error(void) {
    if (ch_is_tripped()) {
        return CH_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
    }

    if (!ch.output_enabled && ch.u_mon.avg > 40.0f) {
        return CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED + ch.abs_index;
    }

    if (!is_armed_mode()) {
        return 0;
    }

    if (ch.trigger_mode[CH_RESOURCE_U] != ch.trigger_mode[CH_RESOURCE_I]) {
        return CH_ERROR_INCOMPATIBLE_TRANSIENT_MODES;
    }

    if (ch.rprog_enabled) {
        return CH_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED;
    }

    float u, i;
    if (ch.trigger_mode[CH_RESOURCE_U] == CH_TRIGGER_MODE_STEP) {
        u = ch.trigger_level[CH_RESOURCE_U];
        i = ch.trigger_level[CH_RESOURCE_I];
    } else if (ch.trigger_mode[CH_RESOURCE_U] == CH_TRIGGER_MODE_FUNCGEN) {
        float min;
        get_waveform_limits(&ch.funcgen[CH_RESOURCE_U], &min, &u);
        get_waveform_limits(&ch.funcgen[CH_RESOURCE_I], &min, &i);
    } else {
        return 0;
    }

    if (ch_is_voltage_limit_exceeded(u)) {
        return CH_ERROR_VOLTAGE_LIMIT_EXCEEDED;
    }
    if (ch_is_current_limit_exceeded(i)) {
        return CH_ERROR_CURRENT_LIMIT_EXCEEDED;
    }
    if (ch_is_power_limit_exceeded(u, i)) {
        return CH_ERROR_POWER_LIMIT_EXCEEDED;
    }

    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// SCPI

int tr_set_trigger_mode(uint8_t resource, uint8_t mode) {
    if (ch.trigger_state != CH_TRIGGER_STATE_IDLE) {
        return CH_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    ch.trigger_mode[resource] = mode;
    return 0;
}

// BB3 onWaveformChanged
static void on_waveform_changed(ch_funcgen_t *params, uint8_t old_waveform, uint8_t new_waveform) {
    if (new_waveform == CH_WAVEFORM_DC) {
        if (is_rectified(old_waveform)) {
            params->amplitude = params->offset + params->amplitude / 2.0f;
        } else {
            params->amplitude = params->offset;
        }
        params->offset = 0;
    } else if (old_waveform == CH_WAVEFORM_DC) {
        float amplitude = params->amplitude;
        if (is_rectified(new_waveform)) {
            if (amplitude >= 0) {
                params->amplitude = amplitude;
                params->offset = 0;
            } else {
                params->amplitude = -amplitude;
                params->offset = amplitude;
            }
        } else {
            if (amplitude >= 0) {
                params->amplitude = params->offset = amplitude / 2.0f;
            } else {
                params->amplitude = -amplitude / 2.0f;
                params->offset = amplitude / 2.0f;
            }
        }
    } else if (!is_rectified(old_waveform) && is_rectified(new_waveform)) {
        params->offset -= params->amplitude / 2;
    } else if (is_rectified(old_waveform) && !is_rectified(new_waveform)) {
        params->offset += params->amplitude / 2;
    }
}

int tr_set_waveform(uint8_t resource, uint8_t waveform) {
    ch_funcgen_t *params = &ch.funcgen[resource];
    if (params->waveform != waveform) {
        on_waveform_changed(params, params->waveform, waveform);
        params->waveform = waveform;
        on_funcgen_changed(resource);
    }
    return 0;
}

float tr_get_frequency_max(void) {
    return FUNCGEN_FREQUENCY_MAX;
}

int tr_set_frequency(uint8_t resource, float frequency) {
    if (!(frequency >= FUNCGEN_FREQUENCY_MIN - LIMIT_TOLERANCE && frequency <= FUNCGEN_FREQUENCY_MAX + LIMIT_TOLERANCE)) {
        return -222; // SCPI_ERROR_DATA_OUT_OF_RANGE
    }
    ch.funcgen[resource].frequency = frequency;
    on_funcgen_changed(resource);
    return 0;
}

int tr_set_phase_shift(uint8_t resource, float phase_shift) {
    if (!(phase_shift >= 0 && phase_shift <= 360.0f)) {
        return -222;
    }
    ch.funcgen[resource].phase_shift = phase_shift;
    on_funcgen_changed(resource);
    return 0;
}

int tr_set_amplitude(uint8_t resource, float amplitude) {
    ch_funcgen_t *params = &ch.funcgen[resource];

    float min, max;
    get_amplitude_limits(resource, &min, &max);

    if (params->waveform == CH_WAVEFORM_DC) {
        if (amplitude < min - LIMIT_TOLERANCE || amplitude > max + LIMIT_TOLERANCE) {
            return -222;
        }
    } else if (is_rectified(params->waveform)) {
        if (params->offset + amplitude > max + LIMIT_TOLERANCE) {
            return -222;
        }
    } else {
        if (params->offset - amplitude / 2.0f < min - LIMIT_TOLERANCE || params->offset + amplitude / 2.0f > max + LIMIT_TOLERANCE) {
            return -222;
        }
    }

    params->amplitude = amplitude;
    on_funcgen_changed(resource);
    return 0;
}

int tr_set_offset(uint8_t resource, float offset) {
    ch_funcgen_t *params = &ch.funcgen[resource];

    if (params->waveform == CH_WAVEFORM_DC) {
        return -200; // SCPI_ERROR_EXECUTION_ERROR
    }

    float min, max;
    get_amplitude_limits(resource, &min, &max);

    if (is_rectified(params->waveform)) {
        if (offset + params->amplitude > max + LIMIT_TOLERANCE) {
            return -222;
        }
    } else {
        if (offset - params->amplitude / 2.0f < min - LIMIT_TOLERANCE || offset + params->amplitude / 2.0f > max + LIMIT_TOLERANCE) {
            return -222;
        }
    }

    params->offset = offset;
    on_funcgen_changed(resource);
    return 0;
}

int tr_set_duty(uint8_t resource, float duty) {
    if (!(duty >= 0 && duty <= 100.0f)) {
        return -222;
    }
    ch.funcgen[resource].duty = duty;
    on_funcgen_changed(resource);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////

void tr_reset(void) {
    stop(false);

    for (uint8_t resource = 0; resource < 2; resource++) {
        ch.trigger_mode[resource] = CH_TRIGGER_MODE_FIXED;
        set_default_funcgen(resource);
    }
    ch.trigger_level[CH_RESOURCE_U] = ch_params.U_MIN;
    ch.trigger_level[CH_RESOURCE_I] = ch_params.I_MIN;
    ch.ramp_duration[CH_RESOURCE_U] = CH_RAMP_DURATION_DEF_VALUE_U;
    ch.ramp_duration[CH_RESOURCE_I] = CH_RAMP_DURATION_DEF_VALUE_I;
    ch.output_delay = 0;
    ch.trigger_output_state = true;
    ch.trigger_on_list_stop = CH_LIST_STOP_OUTPUT_OFF;
}

void tr_init(void) {
    memset(&tr, 0, sizeof(tr));
    tr.last_us = hw_tick_us();
    tr.new_state = CH_TRIGGER_STATE_IDLE;
}
