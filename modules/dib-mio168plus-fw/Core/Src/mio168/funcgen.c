#include <math.h>
#include <string.h>

#include "mio168.h"

////////////////////////////////////////////////////////////////////////////////
// Function generator, same waveforms, parameters, limits and errors as BB3
// MIO168 (function_generator.cpp in modular-psu-firmware), but generated on
// the module (dib-mio168-fw funcgen.cpp did it too, with the parameters
// computed by BB3).
//
// The waveforms run from the trigger start until ABORt, the BB3+ trigger
// drives them with the internal SCPI commands (see "Trigger" in
// bb3p-dib-module.h): INITiate, *TRG (the waveforms start at the DIB SYNC
// pulse that follows the next DIB_SYNC field, together with the other
// modules), ABORt. The sample timer interrupt (FUNCGEN_SAMPLE_RATE) calls
// funcgen_on_sample(): all the
// running digital outputs are written (only if changed) and one of the running
// analog outputs, round robin, so each analog output is updated at
// FUNCGEN_SAMPLE_RATE / number of running analog outputs.
//
// The interrupt uses a snapshot of the running waveforms (run_t), built in
// the main loop and swapped with the interrupt masked, so the parameters can
// be changed while running.

#define PI_F 3.14159265358979f

typedef struct {
    uint8_t trigger_mode;
    funcgen_params_t params;
} resource_t;

static resource_t resources[FUNCGEN_NUM_RESOURCES];

static uint8_t trigger_state = BB3P_TRIGGER_STATE_IDLE;

// *TRG received, waiting for the DIB_SYNC field
static bool trg_pending;
// the DIB_SYNC field after *TRG received, waiting for its pulse
static volatile bool trg_armed;
// the pulse came, the waveforms start in funcgen_tick()
static volatile bool start_requested;

// DOUT state when not driven by the function generator
static uint8_t dout_fixed_state;

////////////////////////////////////////////////////////////////////////////////
// Snapshot of the running waveforms, used by the interrupt

typedef struct {
    uint8_t waveform;
    float phase;   // cycles, 0 .. 1
    float dphase;  // per update
    float amplitude;
    float offset;
    float duty;    // 0 .. 1
} wave_t;

typedef struct {
    // running resources
    bool running[FUNCGEN_NUM_RESOURCES];

    wave_t waves[FUNCGEN_NUM_RESOURCES];

    // digital outputs driven by the function generator
    uint8_t dout_mask;

    // running analog outputs, updated round robin
    uint8_t num_aouts;
    uint8_t aouts[AOUT_NUM_CHANNELS];
    uint8_t next_aout;
} run_t;

static run_t runs[2];
static run_t *volatile current_run = &runs[0];

// last DOUT bits computed by the interrupt (only the dout_mask bits)
static volatile uint8_t dout_funcgen_bits;

// last analog output values computed by the interrupt
static volatile float aout_funcgen_values[AOUT_NUM_CHANNELS];

////////////////////////////////////////////////////////////////////////////////
// Waveforms, t is the phase in cycles (0 .. 1), result is -1 .. 1 (the
// rectified ones 0 .. 2)

static float waveform_value(const wave_t *wave, float t) {
    switch (wave->waveform) {
    case FUNCGEN_WAVEFORM_SINE:
        return sinf(2.0f * PI_F * t);
    case FUNCGEN_WAVEFORM_HALF_RECTIFIED:
        return t < 0.5f ? 2.0f * sinf(2.0f * PI_F * t) : 0.0f;
    case FUNCGEN_WAVEFORM_FULL_RECTIFIED:
        return 2.0f * sinf(PI_F * t);
    case FUNCGEN_WAVEFORM_TRIANGLE:
        if (t < 0.25f) {
            return 4.0f * t;
        }
        if (t < 0.75f) {
            return 2.0f - 4.0f * t;
        }
        return 4.0f * t - 4.0f;
    case FUNCGEN_WAVEFORM_SQUARE:
        return t < 0.5f ? 1.0f : -1.0f;
    case FUNCGEN_WAVEFORM_PULSE:
        return t < wave->duty ? 1.0f : -1.0f;
    case FUNCGEN_WAVEFORM_SAWTOOTH:
        return -1.0f + 2.0f * t;
    }
    return 0.0f;
}

// Value at the current phase
static float current_value(const wave_t *wave) {
    if (wave->waveform == FUNCGEN_WAVEFORM_DC) {
        return wave->amplitude;
    }
    return wave->offset + wave->amplitude * waveform_value(wave, wave->phase) / 2.0f;
}

// Value at the current phase, then the phase advances.
static float next_value(wave_t *wave) {
    float value = current_value(wave);

    float phase = wave->phase + wave->dphase;
    if (phase >= 1.0f) {
        phase -= floorf(phase);
    }
    wave->phase = phase;

    return value;
}

void funcgen_on_sample(void) {
    run_t *run = current_run;

    if (run->dout_mask) {
        uint8_t bits = 0;
        for (uint8_t pin = 0; pin < FUNCGEN_NUM_DOUT; pin++) {
            if (run->dout_mask & (1 << pin)) {
                if (next_value(&run->waves[FUNCGEN_RESOURCE_DOUT1 + pin]) > 0.5f) {
                    bits |= 1 << pin;
                }
            }
        }
        dout_funcgen_bits = bits;

        uint8_t state = (dout_fixed_state & ~run->dout_mask) | bits;
        if (state != get_dout()) {
            write_dout(state);
        }
    }

    if (run->num_aouts > 0) {
        uint8_t aout = run->aouts[run->next_aout];
        if (++run->next_aout >= run->num_aouts) {
            run->next_aout = 0;
        }
        float value = next_value(&run->waves[FUNCGEN_RESOURCE_AOUT1 + aout]);
        aout_funcgen_values[aout] = value;
        aout_funcgen_write(aout, value);
    }
}

////////////////////////////////////////////////////////////////////////////////

static bool is_dout(uint8_t resource) {
    return resource < FUNCGEN_RESOURCE_AOUT1;
}

static uint8_t get_aout(uint8_t resource) {
    return resource - FUNCGEN_RESOURCE_AOUT1;
}

#define FUNCGEN_FREQUENCY_DEF 10.0f
#define FUNCGEN_DUTY_DEF 25.0f

// BB3 getFunctionGeneratorFrequencyInfo
static void get_frequency_limits(uint8_t resource, float *min, float *max) {
    *min = 0.01f;
    if (is_dout(resource)) {
        *max = 8000.0f;
    } else if (aout_is_dac7760(get_aout(resource))) {
        *max = 120.0f;
    } else {
        *max = 200.0f;
    }
}

// BB3 getFunctionGeneratorAmplitudeInfo
static void get_amplitude_limits(uint8_t resource, float *min, float *max) {
    if (is_dout(resource)) {
        *min = 0;
        *max = 1.0f;
    } else if (aout_is_dac7760(get_aout(resource))) {
        if (aout_get_mode(get_aout(resource)) == AOUT_MODE_VOLTAGE) {
            *min = -10.0f;
            *max = 10.0f;
        } else {
            *min = 0;
            *max = 0.024f;
        }
    } else {
        *min = AOUT_DAC7563_MIN;
        *max = AOUT_DAC7563_MAX;
    }
}

static bool is_rectified(uint8_t waveform) {
    return waveform == FUNCGEN_WAVEFORM_HALF_RECTIFIED || waveform == FUNCGEN_WAVEFORM_FULL_RECTIFIED;
}

// waveform min and max value, BB3 getMin and getMax
static void get_waveform_limits(const funcgen_params_t *params, float *min, float *max) {
    if (params->waveform == FUNCGEN_WAVEFORM_DC) {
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
static void set_default_params(uint8_t resource) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);

    funcgen_params_t *params = &resources[resource].params;
    params->waveform = is_dout(resource) ? FUNCGEN_WAVEFORM_SQUARE : FUNCGEN_WAVEFORM_DC;
    params->frequency = FUNCGEN_FREQUENCY_DEF;
    params->phase_shift = 0;
    if (params->waveform == FUNCGEN_WAVEFORM_DC) {
        params->amplitude = (min + max) / 2.0f;
        params->offset = 0;
    } else {
        params->amplitude = max - min;
        params->offset = (min + max) / 2.0f;
    }
    params->duty = FUNCGEN_DUTY_DEF;
}

void funcgen_get_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def) {
    switch (parameter) {
    case FUNCGEN_PARAMETER_FREQUENCY:
        get_frequency_limits(resource, min, max);
        *def = FUNCGEN_FREQUENCY_DEF;
        break;
    case FUNCGEN_PARAMETER_PHASE_SHIFT:
        *min = 0;
        *max = 360.0f;
        *def = 0;
        break;
    case FUNCGEN_PARAMETER_AMPLITUDE:
        get_amplitude_limits(resource, min, max);
        *def = (*min + *max) / 2.0f;
        break;
    case FUNCGEN_PARAMETER_OFFSET:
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

////////////////////////////////////////////////////////////////////////////////
// Running

static bool is_executing(void) {
    return trigger_state == BB3P_TRIGGER_STATE_EXECUTING;
}

static bool should_run(uint8_t resource) {
    return is_executing() && resources[resource].trigger_mode == FUNCGEN_TRIGGER_MODE_FUNCGEN;
}

// Builds the snapshot of the waveforms that should run now and switches the
// interrupt to it. Phases of the waveforms that keep running continue.
static void update_run(void) {
    run_t *old_run = current_run;
    run_t *new_run = old_run == &runs[0] ? &runs[1] : &runs[0];

    memset(new_run, 0, sizeof(run_t));

    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (!should_run(resource)) {
            continue;
        }

        new_run->running[resource] = true;
        if (is_dout(resource)) {
            new_run->dout_mask |= 1 << resource;
        } else {
            new_run->aouts[new_run->num_aouts++] = get_aout(resource);
        }
    }

    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (!new_run->running[resource]) {
            continue;
        }

        const funcgen_params_t *params = &resources[resource].params;
        wave_t *wave = &new_run->waves[resource];

        // digital outputs are updated in each sample, analog outputs in
        // every num_aouts-th sample
        uint32_t samples_per_update = is_dout(resource) ? 1 : new_run->num_aouts;

        wave->waveform = params->waveform;
        wave->phase = params->phase_shift / 360.0f;
        wave->dphase = params->frequency * samples_per_update / FUNCGEN_SAMPLE_RATE;
        wave->amplitude = params->amplitude;
        wave->offset = params->offset;
        wave->duty = params->duty / 100.0f;
    }

    // analog outputs that start, or keep running (the range may have to
    // change with the new parameters)
    for (uint8_t aout = 0; aout < AOUT_NUM_CHANNELS; aout++) {
        uint8_t resource = FUNCGEN_RESOURCE_AOUT1 + aout;
        if (new_run->running[resource]) {
            float min, max;
            get_waveform_limits(&resources[resource].params, &min, &max);
            aout_funcgen_begin(aout, min, max);
        }
    }

    bool running = new_run->dout_mask || new_run->num_aouts;

    // switch with the interrupt masked, the phases of the waveforms that keep
    // running are taken over
    io_lock();
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (new_run->running[resource] && old_run->running[resource]) {
            new_run->waves[resource].phase = old_run->waves[resource].phase;
        }
        if (new_run->running[resource] && !is_dout(resource)) {
            // until the first sample is written
            aout_funcgen_values[get_aout(resource)] = current_value(&new_run->waves[resource]);
        }
    }
    current_run = new_run;
    io_unlock();

    funcgen_tim7_enable(running);

    for (uint8_t aout = 0; aout < AOUT_NUM_CHANNELS; aout++) {
        uint8_t resource = FUNCGEN_RESOURCE_AOUT1 + aout;
        if (!new_run->running[resource] && old_run->running[resource]) {
            aout_funcgen_end(aout);
        }
    }

    if (old_run->dout_mask & ~new_run->dout_mask) {
        // pins that stopped get the fixed state
        dout_set_state(dout_fixed_state);
    }
}

// A running waveform gets the changed parameters immediately.
static void on_params_changed(uint8_t resource) {
    if (funcgen_is_running(resource)) {
        update_run();
    }
}

////////////////////////////////////////////////////////////////////////////////

void funcgen_init(void) {
    trigger_state = BB3P_TRIGGER_STATE_IDLE;
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        resources[resource].trigger_mode = FUNCGEN_TRIGGER_MODE_FIXED;
        set_default_params(resource);
    }
    memset(runs, 0, sizeof(runs));
    current_run = &runs[0];
    dout_fixed_state = get_dout();
}

// the channel of the resource, for its status bits
static uint8_t get_channel(uint8_t resource) {
    return is_dout(resource) ? CHANNEL_DOUT : (uint8_t)(CHANNEL_AOUT1 + get_aout(resource));
}

static void set_trigger_state(uint8_t state) {
    trigger_state = state;
    // waiting for trigger: the channels with the resources in FUNCgen mode
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        bb3p_status_set_oper(get_channel(resource), BB3P_OPER_TRIG, false);
    }
    if (state == BB3P_TRIGGER_STATE_INITIATED) {
        for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
            if (resources[resource].trigger_mode == FUNCGEN_TRIGGER_MODE_FUNCGEN) {
                bb3p_status_set_oper(get_channel(resource), BB3P_OPER_TRIG, true);
            }
        }
    }
    update_run();
}

static bool is_armed(void) {
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (resources[resource].trigger_mode != FUNCGEN_TRIGGER_MODE_FIXED) {
            return true;
        }
    }
    return false;
}

int funcgen_initiate(void) {
    if (trigger_state == BB3P_TRIGGER_STATE_EXECUTING) {
        return FUNCGEN_ERROR_INIT_IGNORED;
    }
    trg_pending = false;
    trg_armed = false;
    start_requested = false;
    set_trigger_state(is_armed() ? BB3P_TRIGGER_STATE_INITIATED : BB3P_TRIGGER_STATE_IDLE);
    return 0;
}

int funcgen_trigger(void) {
    if (trigger_state == BB3P_TRIGGER_STATE_INITIATED) {
        trg_pending = true;
    }
    return 0;
}

void funcgen_on_dib_sync_field(void) {
    if (trg_pending) {
        trg_pending = false;
        trg_armed = true;
    }
}

void funcgen_on_dib_sync_pulse(void) {
    if (trg_armed) {
        trg_armed = false;
        start_requested = true;
    }
}

void funcgen_abort(void) {
    trg_pending = false;
    trg_armed = false;
    start_requested = false;
    if (trigger_state != BB3P_TRIGGER_STATE_IDLE) {
        set_trigger_state(BB3P_TRIGGER_STATE_IDLE);
    }
}

void funcgen_tick(void) {
    if (start_requested) {
        start_requested = false;
        if (trigger_state == BB3P_TRIGGER_STATE_INITIATED) {
            // the waveforms run until ABORt, they never finish
            set_trigger_state(BB3P_TRIGGER_STATE_EXECUTING);
        }
    }
}

uint8_t funcgen_get_trigger_state(void) {
    return trigger_state;
}

void funcgen_reset(void) {
    funcgen_abort();
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        resources[resource].trigger_mode = FUNCGEN_TRIGGER_MODE_FIXED;
        set_default_params(resource);
    }
}

bool funcgen_is_running(uint8_t resource) {
    return resource < FUNCGEN_NUM_RESOURCES && current_run->running[resource];
}

bool funcgen_is_active(void) {
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (current_run->running[resource]) {
            return true;
        }
    }
    return false;
}

uint8_t funcgen_get_trigger_mode(uint8_t resource) {
    return resources[resource].trigger_mode;
}

int funcgen_set_trigger_mode(uint8_t resource, uint8_t mode) {
    if (trigger_state != BB3P_TRIGGER_STATE_IDLE) {
        return FUNCGEN_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    resources[resource].trigger_mode = mode;
    return 0;
}

const funcgen_params_t *funcgen_get_params(uint8_t resource) {
    return &resources[resource].params;
}

// BB3 onWaveformChanged
static void on_waveform_changed(funcgen_params_t *params, uint8_t old_waveform, uint8_t new_waveform) {
    if (new_waveform == FUNCGEN_WAVEFORM_DC) {
        if (is_rectified(old_waveform)) {
            params->amplitude = params->offset + params->amplitude / 2.0f;
        } else {
            params->amplitude = params->offset;
        }
        params->offset = 0;
    } else if (old_waveform == FUNCGEN_WAVEFORM_DC) {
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

int funcgen_set_waveform(uint8_t resource, uint8_t waveform) {
    funcgen_params_t *params = &resources[resource].params;
    if (params->waveform == waveform) {
        return 0;
    }

    if (is_dout(resource)) {
        if (waveform != FUNCGEN_WAVEFORM_DC && waveform != FUNCGEN_WAVEFORM_SQUARE && waveform != FUNCGEN_WAVEFORM_PULSE) {
            return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
        }
    } else {
        on_waveform_changed(params, params->waveform, waveform);
    }

    params->waveform = waveform;
    on_params_changed(resource);
    return 0;
}

int funcgen_set_frequency(uint8_t resource, double frequency) {
    float min, max;
    get_frequency_limits(resource, &min, &max);
    if (!(frequency >= min - 1E-6 && frequency <= max + 1E-6)) {
        return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
    }
    resources[resource].params.frequency = (float)frequency;
    on_params_changed(resource);
    return 0;
}

int funcgen_set_phase_shift(uint8_t resource, double phase_shift) {
    if (!(phase_shift >= 0 && phase_shift <= 360.0)) {
        return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
    }
    resources[resource].params.phase_shift = (float)phase_shift;
    on_params_changed(resource);
    return 0;
}

// small tolerance, values come from the decimal text
#define LIMIT_TOLERANCE 1E-6

int funcgen_set_amplitude(uint8_t resource, double amplitude) {
    funcgen_params_t *params = &resources[resource].params;

    float min, max;
    get_amplitude_limits(resource, &min, &max);

    if (params->waveform == FUNCGEN_WAVEFORM_DC) {
        if (amplitude < min - LIMIT_TOLERANCE || amplitude > max + LIMIT_TOLERANCE) {
            return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
        }
    } else if (is_rectified(params->waveform)) {
        if (params->offset + amplitude > max + LIMIT_TOLERANCE) {
            return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
        }
    } else {
        if (params->offset - amplitude / 2.0 < min - LIMIT_TOLERANCE || params->offset + amplitude / 2.0 > max + LIMIT_TOLERANCE) {
            return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
        }
    }

    params->amplitude = (float)amplitude;
    on_params_changed(resource);
    return 0;
}

int funcgen_set_offset(uint8_t resource, double offset) {
    funcgen_params_t *params = &resources[resource].params;

    if (params->waveform == FUNCGEN_WAVEFORM_DC) {
        return FUNCGEN_ERROR_EXECUTION_ERROR;
    }

    float min, max;
    get_amplitude_limits(resource, &min, &max);

    if (is_rectified(params->waveform)) {
        if (offset + params->amplitude > max + LIMIT_TOLERANCE) {
            return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
        }
    } else {
        if (offset - params->amplitude / 2.0 < min - LIMIT_TOLERANCE || offset + params->amplitude / 2.0 > max + LIMIT_TOLERANCE) {
            return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
        }
    }

    params->offset = (float)offset;
    on_params_changed(resource);
    return 0;
}

int funcgen_set_duty(uint8_t resource, double duty) {
    if (!(duty >= 0 && duty <= 100.0)) {
        return FUNCGEN_ERROR_DATA_OUT_OF_RANGE;
    }
    resources[resource].params.duty = (float)duty;
    on_params_changed(resource);
    return 0;
}

void funcgen_on_aout_mode_changed(uint8_t aout) {
    set_default_params(FUNCGEN_RESOURCE_AOUT1 + aout);
}

////////////////////////////////////////////////////////////////////////////////

bool dout_set_state(uint8_t state) {
    dout_fixed_state = state;
    uint8_t mask = current_run->dout_mask;
    return write_dout((uint8_t)((state & ~mask) | (dout_funcgen_bits & mask)));
}

uint8_t dout_get_state(void) {
    return dout_fixed_state;
}

uint8_t funcgen_get_dout_mask(void) {
    return current_run->dout_mask;
}

uint8_t dout_get_output_state(void) {
    uint8_t mask = current_run->dout_mask;
    return (uint8_t)((dout_fixed_state & ~mask) | (dout_funcgen_bits & mask));
}

bool funcgen_get_value(uint8_t resource, float *value) {
    if (!funcgen_is_running(resource)) {
        return false;
    }
    if (is_dout(resource)) {
        *value = (dout_funcgen_bits >> resource) & 1 ? 1.0f : 0.0f;
    } else {
        *value = aout_funcgen_values[get_aout(resource)];
    }
    return true;
}
