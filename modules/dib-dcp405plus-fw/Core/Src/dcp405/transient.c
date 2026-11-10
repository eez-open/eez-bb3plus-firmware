#include "channel.h"

#include <math.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Transient modes, as in BB3 (psu/trigger.cpp, psu/ramp.cpp,
// psu/list_program.cpp and function_generator.cpp in modular-psu-firmware),
// run by the BB3+ trigger through the internal SCPI commands (see "Trigger" in
// docs/module_protocol.md). The module runtime keeps the trigger state and
// calls the callbacks of this file (bb3_trigger_callbacks_t):
// INITiate checks the channel and waits for the trigger, *TRG starts the
// execution at the sync pulse that follows the next SYNC field (all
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

    // the current range the I DAC codes of the function generator or of the
    // STEP ramp are for, see tr_write_dacs
    uint8_t i_dac_range;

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
} tr;

static uint64_t now_us(void) {
    uint32_t us = hw_tick_us();
    tr.now_us += (uint32_t)(us - tr.last_us);
    tr.last_us = us;
    return tr.now_us;
}

////////////////////////////////////////////////////////////////////////////////
// Function generator parameters (BB3 function_generator.cpp)

// BB3 getFunctionGeneratorAmplitudeInfo
static void get_amplitude_limits(uint8_t resource, float *min, float *max) {
    if (resource == CH_RESOURCE_U) {
        *min = ch_rating()->U_MIN;
        *max = ch_rating()->U_MAX;
    } else {
        *min = ch_rating()->I_MIN;
        *max = ch_rating()->I_MAX;
    }
}

// BB3 initWaveformParameters
static void set_default_funcgen(uint8_t resource) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);

    bb3_waveform_params_t *params = &ch.funcgen[resource];
    params->waveform = BB3_WAVEFORM_DC;
    params->frequency = FUNCGEN_FREQUENCY_DEF;
    params->phase_shift = 0;
    bb3_waveform_set_range(params, min, max);
    params->duty = FUNCGEN_DUTY_DEF;
}

////////////////////////////////////////////////////////////////////////////////
// Current range during the execution: as in BB3, with the BEST selection the
// range is fixed for the whole execution by its max current

static void select_execution_range(float max_current) {
    if (ch.current_range_selection_mode != CH_CURRENT_RANGE_SELECTION_USE_BOTH || tr.range_modified) {
        return;
    }
    tr.range_modified = true;
    // the module's own share on the leader of a coupling
    ch_set_current_range_selection_mode(cpl_share_i(max_current) > ch_params.I_LOW_RANGE_MAX ?
        CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH : CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW);
}

static void restore_execution_range(void) {
    if (tr.range_modified) {
        tr.range_modified = false;
        ch_set_current_range_selection_mode(CH_CURRENT_RANGE_SELECTION_USE_BOTH);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Function generator execution

static float value_to_dac(uint8_t resource, float value) {
    return resource == CH_RESOURCE_U ? ch_voltage_to_dac(value) : ch_current_to_dac(value, ch.current_range);
}

// The DAC outputs the waveform in DAC codes. The conversion is linear (a scale
// and an offset), so only the amplitude and the offset are converted.
static void funcgen_apply(uint8_t resource) {
    const bb3_waveform_params_t *params = &ch.funcgen[resource];

    bb3_waveform_params_t dac_params = *params;
    dac_params.offset = value_to_dac(resource, params->offset);
    dac_params.amplitude = value_to_dac(resource, params->amplitude);
    if (params->waveform != BB3_WAVEFORM_DC) {
        // peak to peak, a difference (DC: the level)
        dac_params.amplitude -= value_to_dac(resource, 0);
    }

    if (resource == CH_RESOURCE_I) {
        tr.i_dac_range = ch.current_range;
    }
    hw_set_dac_waveform(resource, &dac_params);
}

static void funcgen_start(void) {
    float min, max;
    bb3_waveform_get_range(&ch.funcgen[CH_RESOURCE_I], &min, &max);
    select_execution_range(max);

    hw_start_dac_waveforms();
    for (uint8_t resource = 0; resource < 2; resource++) {
        ch.transient_dac[resource] = true;
        funcgen_apply(resource);
    }
}

void tr_funcgen_changed(uint8_t resource) {
    if (tr.running && tr.mode == BB3_TRIGGER_MODE_FUNCGEN && ch.output_enabled) {
        funcgen_apply(resource);
    }
}

bool tr_get_funcgen_value(uint8_t resource, float *value) {
    if (!tr.running || tr.mode != BB3_TRIGGER_MODE_FUNCGEN || !ch.transient_dac[resource]) {
        return false;
    }

    if (!hw_get_dac_waveform_value(resource, &ch.funcgen[resource], value)) {
        // e.g. inhibited
        return false;
    }

    *value = resource == CH_RESOURCE_U ? ch_round_voltage(*value) : ch_round_current(*value);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// STEP execution (BB3 ramp.cpp)

static bool step_has_ramp(uint8_t resource) {
    return ch.output_delay > 0 || ch.ramp_duration[resource] > 0;
}

static void step_set_level(uint8_t resource) {
    if (resource == CH_RESOURCE_U) {
        ch_set_voltage(ch.trigger_level[CH_RESOURCE_U]);
    } else {
        ch_set_current(ch.trigger_level[CH_RESOURCE_I]);
    }
}

// the DAC code where the ramp of the resource ends
static uint16_t step_ramp_end_dac(uint8_t resource) {
    if (resource == CH_RESOURCE_U) {
        return ch_dac_clamp(ch_voltage_to_dac(ch.trigger_level[resource]));
    }
    tr.i_dac_range = ch.current_range;
    return ch_dac_clamp(ch_current_to_dac(ch.trigger_level[resource], ch.current_range));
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
                hw_set_dac_ramp(resource, ch.output_delay, ch.ramp_duration[resource], step_ramp_end_dac(resource));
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
// Current range changed during the execution. The same DAC code is a 100
// times bigger current in the 5 A range than in the 50 mA range: without this,
// 25 mA of the function generator would be 2.5 A after the switch to the 5 A
// range.

void tr_write_dacs(void) {
    if (!tr.running || !ch.transient_dac[CH_RESOURCE_I] || tr.i_dac_range == ch.current_range) {
        return;
    }
    if (tr.mode == BB3_TRIGGER_MODE_FUNCGEN) {
        funcgen_apply(CH_RESOURCE_I);
    } else if (tr.mode == BB3_TRIGGER_MODE_STEP && tr.step_started) {
        // before the start the DAC is 0, the ramp is set with the range then
        hw_set_dac_ramp_end(CH_RESOURCE_I, step_ramp_end_dac(CH_RESOURCE_I));
    }
}

////////////////////////////////////////////////////////////////////////////////
// LIST execution (BB3 list_program.cpp): the steps come from BB3+ into a
// small ring (LIST:BUFFer:DATA), BB3+ keeps refilling it while the list runs.
// With the cyclic length all the steps are in the ring, the module loops over
// them.

static void list_reset(void) {
    tr.list_defined = false;
    tr.list_next_needed = 0;
    tr.list_step = 0;
    tr.list_applied = false;
}

static list_point_t *list_point(uint32_t step) {
    if (tr.list_cyclic_length > 0) {
        return &tr.ring[step % tr.list_cyclic_length];
    }
    return &tr.ring[step % LIST_RING_SIZE];
}

// the step is in the ring
static bool list_has_step(uint32_t step) {
    if (tr.list_cyclic_length > 0) {
        return tr.list_next_needed >= tr.list_cyclic_length;
    }
    return step < tr.list_next_needed;
}

static void list_start(void) {
    tr.list_step = 0;
    tr.list_applied = false;
    if (tr.list_defined) {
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
    bb3_trigger_finish();
    for (uint8_t resource = 0; resource < 2; resource++) {
        ch.transient_dac[resource] = false;
    }
    restore_execution_range();
    ch_apply_dacs();
}

// BB3 onTriggerFinished
static void list_stop_action(void) {
    switch (ch.trigger_on_list_stop) {
    case BB3_LIST_STOP_SET_TO_FIRST_STEP:
        list_set_value(tr.list_first_u, tr.list_first_i);
        break;
    case BB3_LIST_STOP_SET_TO_LAST_STEP:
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

// The next step is not in the ring when it is needed: the run is aborted with
// the list stop action, BB3+ sees the QUES bit and the event.
static void list_underrun(void) {
    tr.list_underrun = true;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, true);
    ch_push_event(BB3_EVENT_TYPE_ERROR, "List underrun");
    finish();
    list_stop_action();
}

// returns true when finished
static bool list_tick(void) {
    uint64_t now = now_us();

    for (int n = 0; n < LIST_RING_SIZE; n++) {
        if (!tr.list_applied) {
            if (!tr.list_defined || !list_has_step(tr.list_step)) {
                list_underrun();
                return false;
            }

            const list_point_t *point = list_point(tr.list_step);
            if (!list_set_value(point->u, point->i)) {
                stop(true);
                return false;
            }
            tr.list_applied = true;

            uint64_t dwell_us = (uint64_t)(point->dwell * 1000000.0f);
            tr.list_dwell_end_us = (tr.list_step == 0 ? now : tr.list_dwell_end_us) + dwell_us;
        }

        if ((int64_t)(now - tr.list_dwell_end_us) < 0) {
            return false;
        }

        uint32_t next = tr.list_step + 1;
        if (tr.list_num_steps != 0 && next >= tr.list_num_steps) {
            return true;
        }

        tr.list_step = next;
        tr.list_applied = false;
    }

    return false;
}

static float read_f32(const uint8_t *p) {
    float value;
    memcpy(&value, p, sizeof(value));
    return value;
}

#define LIST_POINT_SIZE (3U * 4U)

int tr_list_define(uint32_t num_steps, float max_i, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length) {
    if (bb3_trigger_get_state() == BB3_TRIGGER_STATE_EXECUTING) {
        return BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    if (cyclic_length > LIST_RING_SIZE || (num_steps != 0 && cyclic_length > num_steps)) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    list_reset();
    tr.list_defined = true;
    tr.list_num_steps = num_steps;
    tr.list_cyclic_length = cyclic_length;
    tr.list_max_i = max_i;
    tr.list_first_u = first_u;
    tr.list_first_i = first_i;
    tr.list_last_u = last_u;
    tr.list_last_i = last_i;
    return 0;
}

int tr_list_data(uint32_t first_step, const uint8_t *data, uint32_t length) {
    if (!tr.list_defined) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }
    if (length % LIST_POINT_SIZE != 0) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    uint32_t n = length / LIST_POINT_SIZE;
    for (uint32_t j = 0; j < n; j++, data += LIST_POINT_SIZE) {
        uint32_t step = first_step + j;
        if (step != tr.list_next_needed) {
            // sent before, or a gap
            continue;
        }
        if (tr.list_cyclic_length > 0 ? step >= tr.list_cyclic_length : step - tr.list_step >= LIST_RING_SIZE) {
            // no room
            break;
        }
        if (tr.list_num_steps != 0 && step >= tr.list_num_steps) {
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
        tr.list_next_needed++;
    }
    return 0;
}

void tr_list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free, bool *underrun) {
    *step = tr.list_step;
    *next_step = tr.list_next_needed;
    if (tr.list_cyclic_length > 0) {
        *free = tr.list_cyclic_length - (tr.list_next_needed < tr.list_cyclic_length ? tr.list_next_needed : tr.list_cyclic_length);
    } else {
        uint32_t held = tr.list_next_needed - tr.list_step;
        *free = held < LIST_RING_SIZE ? LIST_RING_SIZE - held : 0;
    }
    *underrun = tr.list_underrun;
}

void tr_list_get_capability(uint32_t *size, float *min_dwell, float *max_dwell) {
    *size = LIST_RING_SIZE;
    *min_dwell = LIST_DWELL_MIN;
    *max_dwell = LIST_DWELL_MAX;
}

////////////////////////////////////////////////////////////////////////////////
// Execution

bool tr_is_armed_mode(void) {
    return ch.trigger_mode[CH_RESOURCE_U] != BB3_TRIGGER_MODE_FIXED || ch.trigger_mode[CH_RESOURCE_I] != BB3_TRIGGER_MODE_FIXED;
}

// The trigger started the execution (bb3_trigger_callbacks_t start), the state
// is EXECUTING already.
static void start(void) {
    // BB3 outputEnableOnNextSync(triggerOutputState): disabled before the
    // start (it would stop the execution), enabled after the start values are
    // set
    if (!ch.trigger_output_state && ch.output_enabled) {
        ch_output_enable(false);
    }

    tr.mode = ch.trigger_mode[CH_RESOURCE_U];
    tr.running = true;

    if (tr.mode == BB3_TRIGGER_MODE_STEP) {
        step_start();
    } else if (tr.mode == BB3_TRIGGER_MODE_LIST) {
        list_start();
    } else if (tr.mode == BB3_TRIGGER_MODE_FUNCGEN) {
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

// BB3 checkTrigger for this channel (the lists are checked by BB3+)
static int get_init_error(void) {
    if (ch_is_tripped()) {
        return BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
    }

    if (!ch.output_enabled && ch.u_mon.avg > CH_EXTERNAL_VOLTAGE_MAX) {
        return CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED;
    }

    if (!tr_is_armed_mode()) {
        return 0;
    }

    // the commands of the channel are refused the same way (scpi.c
    // check_power_channel), the output couldn't be turned on
    if (!ch.test_ok) {
        return BB3_SCPI_ERROR_HARDWARE_ERROR;
    }
    if (!ch.power_ok) {
        return CH_ERROR_CH1_FAULT_DETECTED;
    }

    if (ch.trigger_mode[CH_RESOURCE_U] != ch.trigger_mode[CH_RESOURCE_I]) {
        return BB3_SCPI_ERROR_INCOMPATIBLE_TRANSIENT_MODES;
    }

    if (ch.rprog != CH_RPROG_OFF) {
        return CH_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED;
    }

    float u, i;
    if (ch.trigger_mode[CH_RESOURCE_U] == BB3_TRIGGER_MODE_STEP) {
        u = ch.trigger_level[CH_RESOURCE_U];
        i = ch.trigger_level[CH_RESOURCE_I];
    } else if (ch.trigger_mode[CH_RESOURCE_U] == BB3_TRIGGER_MODE_FUNCGEN) {
        float min;
        bb3_waveform_get_range(&ch.funcgen[CH_RESOURCE_U], &min, &u);
        bb3_waveform_get_range(&ch.funcgen[CH_RESOURCE_I], &min, &i);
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
        return BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED;
    }

    return 0;
}

// INITiate (bb3_trigger_callbacks_t initiate, not while EXECUTING): the
// channel takes part in the run if a resource is in a transient mode
static int initiate(uint32_t *channels) {
    int err = get_init_error();
    if (err) {
        return err;
    }

    // the list steps come again (LIST:BUFFer:DEFine and :DATA after INITiate)
    list_reset();
    tr.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    *channels = tr_is_armed_mode() ? 1 : 0;
    return 0;
}

// ABORt (bb3_trigger_callbacks_t abort), the state is IDLE already
static void abort_execution(void) {
    stop(true);
    list_reset();
}

static const bb3_trigger_callbacks_t trigger_callbacks = {
    .initiate = initiate,
    .start = start,
    .abort = abort_execution,
};

void tr_tick(void) {
    // start() after the sync pulse that followed *TRG
    bb3_trigger_tick();

    if (!tr.running) {
        return;
    }

    if (tr.mode == BB3_TRIGGER_MODE_STEP) {
        if (step_tick()) {
            finish();
        }
    } else if (tr.mode == BB3_TRIGGER_MODE_LIST) {
        if (list_tick()) {
            finish();
            list_stop_action();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// SCPI

int tr_set_trigger_mode(uint8_t resource, bb3_trigger_mode_t mode) {
    if (bb3_trigger_is_locked()) {
        return BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    ch.trigger_mode[resource] = mode;
    return 0;
}

int tr_set_waveform(uint8_t resource, bb3_waveform_shape_t waveform) {
    bb3_waveform_params_t *params = &ch.funcgen[resource];
    if (params->waveform != waveform) {
        bb3_waveform_set_shape(params, waveform);
        tr_funcgen_changed(resource);
    }
    return 0;
}

float tr_get_frequency_max(void) {
    return FUNCGEN_FREQUENCY_MAX;
}

int tr_set_frequency(uint8_t resource, float frequency) {
    if (!(frequency >= FUNCGEN_FREQUENCY_MIN - LIMIT_TOLERANCE && frequency <= FUNCGEN_FREQUENCY_MAX + LIMIT_TOLERANCE)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    ch.funcgen[resource].frequency = frequency;
    tr_funcgen_changed(resource);
    return 0;
}

int tr_set_phase_shift(uint8_t resource, float phase_shift) {
    if (!(phase_shift >= 0 && phase_shift <= 360.0f)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    ch.funcgen[resource].phase_shift = phase_shift;
    tr_funcgen_changed(resource);
    return 0;
}

// The new parameters, if the waveform stays within the limits of the resource
static int set_funcgen(uint8_t resource, const bb3_waveform_params_t *params) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);
    if (!bb3_waveform_is_in_range(params, min, max)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    ch.funcgen[resource] = *params;
    tr_funcgen_changed(resource);
    return 0;
}

int tr_set_amplitude(uint8_t resource, float amplitude) {
    bb3_waveform_params_t params = ch.funcgen[resource];
    params.amplitude = amplitude;
    return set_funcgen(resource, &params);
}

int tr_set_offset(uint8_t resource, float offset) {
    bb3_waveform_params_t params = ch.funcgen[resource];

    if (params.waveform == BB3_WAVEFORM_DC) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }

    params.offset = offset;
    return set_funcgen(resource, &params);
}

int tr_set_duty(uint8_t resource, float duty) {
    if (!(duty >= 0 && duty <= 100.0f)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    ch.funcgen[resource].duty = duty;
    tr_funcgen_changed(resource);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////

// MIN, MAX and DEF of the function generator parameters (SCPI), the
// amplitude and the offset are within the limits of the resource
void tr_get_funcgen_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def) {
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

void tr_reset(void) {
    bb3_trigger_abort();
    tr.list_underrun = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_LIST_UNDERRUN, false);

    for (uint8_t resource = 0; resource < 2; resource++) {
        ch.trigger_mode[resource] = BB3_TRIGGER_MODE_FIXED;
        set_default_funcgen(resource);
    }
    ch.trigger_level[CH_RESOURCE_U] = ch_params.U_MIN;
    ch.trigger_level[CH_RESOURCE_I] = ch_params.I_MIN;
    ch.ramp_duration[CH_RESOURCE_U] = CH_RAMP_DURATION_DEF_VALUE_U;
    ch.ramp_duration[CH_RESOURCE_I] = CH_RAMP_DURATION_DEF_VALUE_I;
    ch.output_delay = 0;
    ch.trigger_output_state = true;
    ch.trigger_on_list_stop = BB3_LIST_STOP_OUTPUT_OFF;
}

void tr_init(void) {
    memset(&tr, 0, sizeof(tr));
    tr.last_us = hw_tick_us();
    // before tr_reset, which aborts the trigger
    bb3_trigger_init(&trigger_callbacks);
}
