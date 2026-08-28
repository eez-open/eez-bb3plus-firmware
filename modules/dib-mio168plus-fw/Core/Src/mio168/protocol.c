#include "mio168.h"

#include <math.h>
#include <string.h>

#include "assets.h"
#include "dib_fields.h"
#include "dib_scpi.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Comm protocol with BB3+: the frames and the custom fields are handled by the
// shared runtime (bb3p-dib-link.h, included at the end), this file provides
// what is specific to the module: the fields received from BB3+ are applied
// as the SCPI commands do (on_field_set), the module state is copied to the
// fields (update_fields) and the module fields are put in every frame
// (put_fields).

// function generator fields: 7 per resource (DOUT1..8, then AOUT1..4), in
// the same order as the funcgen_params_t members after the trigger mode
#define FUNC_FIELDS 7
#define FIRST_FUNC_FIELD DIB_FIELD_DOUT1_TRIGGER_MODE
#define LAST_FUNC_FIELD (FIRST_FUNC_FIELD + FUNCGEN_NUM_RESOURCES * FUNC_FIELDS - 1)

_Static_assert(DIB_FIELD_DOUT2_TRIGGER_MODE == DIB_FIELD_DOUT1_TRIGGER_MODE + FUNC_FIELDS, "DOUT function generator fields");
_Static_assert(DIB_FIELD_AOUT1_TRIGGER_MODE == DIB_FIELD_DOUT1_TRIGGER_MODE + FUNCGEN_RESOURCE_AOUT1 * FUNC_FIELDS, "AOUT function generator fields");
_Static_assert(DIB_FIELD_AOUT4_FUNC_DUTY == LAST_FUNC_FIELD, "function generator fields");

// BB3 function_generator::Waveform is FUNCGEN_WAVEFORM_... + 1
#define BB3_WAVEFORM_OFFSET 1

// AIN fields, 4 per channel
#define AIN_FIELDS 4
_Static_assert(DIB_FIELD_AIN2 == DIB_FIELD_AIN1 + AIN_FIELDS && DIB_FIELD_AIN4_NPLC == DIB_FIELD_AIN1 + 4 * AIN_FIELDS - 1, "AIN fields");

// analog output settings fields
typedef enum {
    AOUT_FIELD_MODE,
    AOUT_FIELD_VOLTAGE_RANGE,
    AOUT_FIELD_CURRENT_RANGE,
    AOUT_FIELD_VOLTAGE,
    AOUT_FIELD_CURRENT,
    AOUT_FIELD_OUTPUT_ENABLED,
    AOUT_FIELD_OUTPUT_RANGE
} aout_field_t;

typedef struct {
    uint16_t index;
    uint8_t aout;
    uint8_t field; // aout_field_t
} aout_field_info_t;

// AOUT_FIELD_OUTPUT_RANGE: the mode, the range and the output enabled of
// AOUT1/2 in one field (the option of the GUI dropdown), 0 .. 3 voltage
// ranges, 4 .. 6 current ranges, AOUT_OUTPUT_RANGE_OFF output disabled
#define AOUT_OUTPUT_RANGE_OFF (AOUT_NUM_VOLTAGE_RANGES + AOUT_NUM_CURRENT_RANGES)

#define AOUT7760_FIELDS(n, aout) \
    { DIB_FIELD_AOUT##n##_MODE, aout, AOUT_FIELD_MODE }, \
    { DIB_FIELD_AOUT##n##_VOLTAGE_RANGE, aout, AOUT_FIELD_VOLTAGE_RANGE }, \
    { DIB_FIELD_AOUT##n##_CURRENT_RANGE, aout, AOUT_FIELD_CURRENT_RANGE }, \
    { DIB_FIELD_AOUT##n##_CURRENT, aout, AOUT_FIELD_CURRENT }, \
    { DIB_FIELD_AOUT##n##_OUTPUT_ENABLED, aout, AOUT_FIELD_OUTPUT_ENABLED }, \
    { DIB_FIELD_AOUT##n##_OUTPUT_RANGE, aout, AOUT_FIELD_OUTPUT_RANGE }

#define AOUT_FIELDS(n, aout) \
    { DIB_FIELD_AOUT##n##_VOLTAGE, aout, AOUT_FIELD_VOLTAGE }

// the input fields of the analog outputs
static const aout_field_info_t aout_fields[] = {
    AOUT7760_FIELDS(1, 0),
    AOUT7760_FIELDS(2, 1),
    AOUT_FIELDS(1, 0),
    AOUT_FIELDS(2, 1),
    AOUT_FIELDS(3, 2),
    AOUT_FIELDS(4, 3)
};

static const aout_field_info_t *find_aout_field(uint16_t index) {
    for (size_t i = 0; i < sizeof(aout_fields) / sizeof(aout_fields[0]); i++) {
        if (aout_fields[i].index == index) {
            return &aout_fields[i];
        }
    }
    return NULL;
}

static bool is_any_pwm_on(void) {
    for (uint8_t i = 0; i < PWM_NUM_CHANNELS; i++) {
        if (pwm_get_state(i)) {
            return true;
        }
    }
    return false;
}

static void set_ioexp1_output(uint8_t output, bool on) {
    uint8_t outputs = ioexp1_get_outputs();
    uint8_t new_outputs = on ? (outputs | output) : (outputs & ~output);
    if (new_outputs != outputs) {
        ioexp1_set_outputs(new_outputs);
    }
}

static bool get_ioexp1_output(uint8_t output) {
    return (ioexp1_get_outputs() & output) != 0;
}

// AIN range as in the fields (and SCPI): 0 auto range, 1 .. number of ranges,
// so the GUI can use the field as the index of the selected option
static uint8_t get_ain_range_setting(uint8_t ain) {
    uint8_t range = ain_get_range(ain);
    return ain_is_auto_range(ain) || range == AIN_RANGE_NOT_SET ? 0 : range + 1;
}

static int32_t get_aout_output_range(uint8_t aout) {
    if (!aout_is_output_enabled(aout)) {
        return AOUT_OUTPUT_RANGE_OFF;
    }
    return aout_get_mode(aout) == AOUT_MODE_VOLTAGE ?
        aout_get_voltage_range(aout) :
        AOUT_NUM_VOLTAGE_RANGES + aout_get_current_range(aout);
}

////////////////////////////////////////////////////////////////////////////////
// Fields received from BB3+ (the input-output fields, e.g. from the module
// GUI pages), applied as the SCPI commands do. The declared ranges are
// already applied, the limits that depend on the module state are here. The
// value stored in the field is the one the module took (the runtime sends it
// back to BB3+ if it differs from the received one). The fields that are
// only stored (yt_view_rate, the efficiency formulas) have no case.

static bool on_func_field(uint16_t index, bb3p_field_value_t *value) {
    uint8_t resource = (uint8_t)((index - FIRST_FUNC_FIELD) / FUNC_FIELDS);
    const funcgen_params_t *params = funcgen_get_params(resource);
    int32_t i = value->i32;

    switch ((index - FIRST_FUNC_FIELD) % FUNC_FIELDS) {
    case 0:
        if ((i == FUNCGEN_TRIGGER_MODE_FIXED || i == FUNCGEN_TRIGGER_MODE_FUNCGEN) && i != funcgen_get_trigger_mode(resource)) {
            funcgen_set_trigger_mode(resource, (uint8_t)i);
        }
        value->i32 = funcgen_get_trigger_mode(resource);
        break;
    case 1:
        i -= BB3_WAVEFORM_OFFSET;
        if (i >= FUNCGEN_WAVEFORM_DC && i <= FUNCGEN_WAVEFORM_SAWTOOTH && i != params->waveform) {
            funcgen_set_waveform(resource, (uint8_t)i);
        }
        value->i32 = params->waveform + BB3_WAVEFORM_OFFSET;
        break;
    case 2:
        if (value->f != params->frequency) {
            funcgen_set_frequency(resource, value->f);
        }
        value->f = params->frequency;
        break;
    case 3:
        if (value->f != params->phase_shift) {
            funcgen_set_phase_shift(resource, value->f);
        }
        value->f = params->phase_shift;
        break;
    case 4:
        if (value->f != params->amplitude) {
            funcgen_set_amplitude(resource, value->f);
        }
        value->f = params->amplitude;
        break;
    case 5:
        if (value->f != params->offset) {
            funcgen_set_offset(resource, value->f);
        }
        value->f = params->offset;
        break;
    case 6:
        if (value->f != params->duty) {
            funcgen_set_duty(resource, value->f);
        }
        value->f = params->duty;
        break;
    }
    return true;
}

static bool on_ain_field(uint16_t index, bb3p_field_value_t *value) {
    uint8_t ain = (uint8_t)((index - DIB_FIELD_AIN1) / AIN_FIELDS);
    uint16_t ain_index = (uint16_t)(index - ain * AIN_FIELDS);
    if (ain_index == DIB_FIELD_AIN1_RANGE) {
        int32_t i = value->i32;
        if (i >= 0 && i <= ain_get_num_ranges(ain) && i != get_ain_range_setting(ain)) {
            ain_set_range(ain, i == 0 ? AIN_RANGE_AUTO : (uint8_t)(i - 1));
        }
        value->i32 = get_ain_range_setting(ain);
    } else if (ain_index == DIB_FIELD_AIN1_NPLC) {
        if (fabsf(value->f - ain_get_nplc(ain)) > 1E-6f) {
            ain_set_nplc(ain, value->f);
        }
        value->f = ain_get_nplc(ain);
    }
    return true;
}

static bool on_aout_field(const aout_field_info_t *info, bb3p_field_value_t *value) {
    uint8_t aout = info->aout;
    int32_t i = value->i32;
    float min, max;

    switch (info->field) {
    case AOUT_FIELD_MODE:
        // the waveform of the function generator is for the mode
        if ((i == AOUT_MODE_CURRENT || i == AOUT_MODE_VOLTAGE) && i != aout_get_mode(aout) &&
            !funcgen_is_running(FUNCGEN_RESOURCE_AOUT1 + aout)) {
            if (aout_set_mode(aout, (uint8_t)i)) {
                funcgen_on_aout_mode_changed(aout);
            }
        }
        value->i32 = aout_get_mode(aout);
        break;
    case AOUT_FIELD_VOLTAGE_RANGE:
        if (i >= 0 && i < AOUT_NUM_VOLTAGE_RANGES && i != aout_get_voltage_range(aout)) {
            aout_set_voltage_range(aout, (uint8_t)i);
        }
        value->i32 = aout_get_voltage_range(aout);
        break;
    case AOUT_FIELD_CURRENT_RANGE:
        if (i >= 0 && i < AOUT_NUM_CURRENT_RANGES && i != aout_get_current_range(aout)) {
            aout_set_current_range(aout, (uint8_t)i);
        }
        value->i32 = aout_get_current_range(aout);
        break;
    case AOUT_FIELD_VOLTAGE:
        aout_get_voltage_limits(aout, &min, &max);
        if (value->f >= min && value->f <= max && value->f != aout_get_voltage(aout)) {
            aout_set_voltage(aout, value->f);
        }
        value->f = aout_get_voltage(aout);
        break;
    case AOUT_FIELD_CURRENT:
        aout_get_current_limits(aout, &min, &max);
        if (value->f >= min && value->f <= max && value->f != aout_get_current(aout)) {
            aout_set_current(aout, value->f);
        }
        value->f = aout_get_current(aout);
        break;
    case AOUT_FIELD_OUTPUT_ENABLED:
        if (value->b != aout_is_output_enabled(aout)) {
            aout_set_output_enabled(aout, value->b);
        }
        value->b = aout_is_output_enabled(aout);
        break;
    case AOUT_FIELD_OUTPUT_RANGE:
        // as the separate fields, in their order: mode, range, output enabled
        if (i >= 0 && i <= AOUT_OUTPUT_RANGE_OFF && i != get_aout_output_range(aout)) {
            aout_field_info_t field = { info->index, aout, AOUT_FIELD_MODE };
            bb3p_field_value_t part;
            if (i < AOUT_OUTPUT_RANGE_OFF) {
                bool voltage = i < AOUT_NUM_VOLTAGE_RANGES;
                part.i32 = voltage ? AOUT_MODE_VOLTAGE : AOUT_MODE_CURRENT;
                on_aout_field(&field, &part);
                field.field = voltage ? AOUT_FIELD_VOLTAGE_RANGE : AOUT_FIELD_CURRENT_RANGE;
                part.i32 = voltage ? i : i - AOUT_NUM_VOLTAGE_RANGES;
                on_aout_field(&field, &part);
            }
            field.field = AOUT_FIELD_OUTPUT_ENABLED;
            part.b = i != AOUT_OUTPUT_RANGE_OFF;
            on_aout_field(&field, &part);
        }
        value->i32 = get_aout_output_range(aout);
        break;
    }
    return true;
}

static bool on_field_set(uint16_t index, bb3p_field_value_t *value) {
    if (index >= FIRST_FUNC_FIELD && index <= LAST_FUNC_FIELD) {
        return on_func_field(index, value);
    }

    if (index >= DIB_FIELD_AIN1 && index <= DIB_FIELD_AIN4_NPLC) {
        return on_ain_field(index, value);
    }

    const aout_field_info_t *aout_field = find_aout_field(index);
    if (aout_field) {
        return on_aout_field(aout_field, value);
    }

    switch (index) {
    case DIB_FIELD_DIN_RANGE:
        set_ioexp1_output(IOEXP1_LEVEL_DIN, value->b);
        value->b = get_ioexp1_output(IOEXP1_LEVEL_DIN);
        return true;
    case DIB_FIELD_DIN_SPEED:
        set_ioexp1_output(IOEXP1_SLOW_DIN, value->b);
        value->b = get_ioexp1_output(IOEXP1_SLOW_DIN);
        return true;
    case DIB_FIELD_DOUT: {
        // the field has the function generator state of the pins it drives
        // (dout_get_output_state), their fixed state is kept
        uint8_t mask = funcgen_get_dout_mask();
        uint8_t state = (uint8_t)(((uint8_t)value->i32 & ~mask) | (dout_get_state() & mask));
        if (state != dout_get_state()) {
            dout_set_state(state);
        }
        value->i32 = dout_get_output_state();
        return true;
    }
    case DIB_FIELD_AIN_LINE_FREQUENCY:
        if ((value->i32 == 50 || value->i32 == 60) && (uint32_t)value->i32 != ain_get_line_frequency()) {
            ain_set_line_frequency((uint32_t)value->i32);
        }
        value->i32 = (int32_t)ain_get_line_frequency();
        return true;
    case DIB_FIELD_ACAN_ENABLED:
        if (ain_is_afe_present() && value->b != acan_is_enabled()) {
            acan_set_enabled(value->b);
        }
        value->b = acan_is_enabled();
        return true;
    case DIB_FIELD_ACAN_PAIR:
        if (ain_is_afe_present() && value->i32 != acan_get_pair()) {
            acan_set_pair((uint8_t)value->i32);
        }
        value->i32 = acan_get_pair();
        return true;
    case DIB_FIELD_ACAN_RESET:
        // a command: the field stays false
        if (value->b) {
            acan_reset();
        }
        value->b = false;
        return true;
    case DIB_FIELD_PWM_FREQUENCY:
        if (value->f != pwm_get_frequency()) {
            pwm_set_frequency(value->f);
        }
        value->f = pwm_get_frequency();
        return true;
    case DIB_FIELD_PWM1_DUTY:
    case DIB_FIELD_PWM2_DUTY: {
        uint8_t pwm = index == DIB_FIELD_PWM1_DUTY ? 0 : 1;
        if (value->f != pwm_get_duty(pwm)) {
            pwm_set_duty(pwm, value->f);
        }
        value->f = pwm_get_duty(pwm);
        return true;
    }
    case DIB_FIELD_PWM1_STATE:
    case DIB_FIELD_PWM2_STATE: {
        uint8_t pwm = index == DIB_FIELD_PWM1_STATE ? 0 : 1;
        // bias outputs are on the PWM pins
        if (value->b != pwm_get_state(pwm) && !(value->b && get_ioexp1_output(IOEXP1_BIAS_EN))) {
            pwm_set_state(pwm, value->b);
        }
        value->b = pwm_get_state(pwm);
        return true;
    }
    case DIB_FIELD_BIAS_ENABLED:
        if (!(value->b && is_any_pwm_on())) {
            set_ioexp1_output(IOEXP1_BIAS_EN, value->b);
        }
        value->b = get_ioexp1_output(IOEXP1_BIAS_EN);
        return true;
    default:
        return true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The module state in the fields, before the runtime compares them with the
// values sent to BB3+

// Set value reported to BB3+: the value written by the function generator
// while it runs (the waveform is in the units of the source mode)
static float aout_reported_value(uint8_t aout, uint8_t mode) {
    float value;
    uint8_t aout_mode = aout_is_dac7760(aout) ? aout_get_mode(aout) : AOUT_MODE_VOLTAGE;
    if (aout_mode == mode && funcgen_get_value(FUNCGEN_RESOURCE_AOUT1 + aout, &value)) {
        return value;
    }
    return mode == AOUT_MODE_VOLTAGE ? aout_get_voltage(aout) : aout_get_current(aout);
}

// efficiency (%) of the AC analysis, NaN if not valid (as MEAS:ACAN:EFF?)
static float acan_efficiency(const acan_results_t *r) {
    uint8_t voltage_ain, current_ain;
    acan_get_pair_channels(acan_get_pair() == ACAN_PAIR_P1 ? ACAN_PAIR_P2 : ACAN_PAIR_P1, &voltage_ain, &current_ain);
    float dc_power = ain_get_value(voltage_ain) * ain_get_value(current_ain);
    bool acdc = !dib_fields.acan_efficiency_formula;
    float numerator = acdc ? r->active_power : dc_power;
    float denominator = acdc ? dc_power : r->active_power;
    if (isnan(numerator) || isnan(denominator) || denominator == 0) {
        return NAN;
    }
    return numerator / denominator * 100.0f;
}

static int32_t get_cal_bits(bool enabled) {
    int32_t bits = 0;
    for (uint8_t channel = CHANNEL_AIN1; channel < CHANNEL_AOUT1 + AOUT_NUM_CHANNELS; channel++) {
        const cal_conf_t *conf = cal_get_channel_conf(channel, NULL);
        if (conf && (enabled ? conf->enabled : conf->valid)) {
            bits |= 1 << channel;
        }
    }
    return bits;
}

// the function generator fields of the resource, 7 consecutive fields from
// DIB_FIELD_<resource>_TRIGGER_MODE
static void update_func_fields(uint8_t resource) {
    const funcgen_params_t *params = funcgen_get_params(resource);

    // the 7 fields are consecutive members of dib_fields_t, the same layout
    // for every resource (see the static asserts)
    uint8_t *base = (uint8_t *)&dib_fields + dib_field_defs[FIRST_FUNC_FIELD + resource * FUNC_FIELDS].offset;
    int32_t i;
    float f;
    i = funcgen_get_trigger_mode(resource);
    memcpy(base + 0 * sizeof(int32_t), &i, sizeof(i));
    i = params->waveform + BB3_WAVEFORM_OFFSET;
    memcpy(base + 1 * sizeof(int32_t), &i, sizeof(i));
    f = params->frequency;
    memcpy(base + 2 * sizeof(float), &f, sizeof(f));
    f = params->phase_shift;
    memcpy(base + 3 * sizeof(float), &f, sizeof(f));
    f = params->amplitude;
    memcpy(base + 4 * sizeof(float), &f, sizeof(f));
    f = params->offset;
    memcpy(base + 5 * sizeof(float), &f, sizeof(f));
    f = params->duty;
    memcpy(base + 6 * sizeof(float), &f, sizeof(f));
}

_Static_assert(offsetof(dib_fields_t, dout1_func_duty) == offsetof(dib_fields_t, dout1_trigger_mode) + 6 * sizeof(int32_t), "function generator field members");
_Static_assert(offsetof(dib_fields_t, aout4_func_duty) == offsetof(dib_fields_t, aout4_trigger_mode) + 6 * sizeof(int32_t), "function generator field members");

static void update_ain_fields(uint8_t ain, float *value, int32_t *range, int32_t *active_range, float *nplc) {
    *value = ain_get_value(ain);
    *range = get_ain_range_setting(ain);
    *active_range = ain_get_range(ain);
    *nplc = ain_get_nplc(ain);
}

static void update_aout7760_fields(uint8_t aout, int32_t *mode, int32_t *voltage_range, int32_t *current_range, float *current, bool *output_enabled, int32_t *output_range, float *i_min, float *i_max) {
    *mode = aout_get_mode(aout);
    *voltage_range = aout_get_voltage_range(aout);
    *current_range = aout_get_current_range(aout);
    *current = aout_reported_value(aout, AOUT_MODE_CURRENT);
    *output_enabled = aout_is_output_enabled(aout);
    *output_range = get_aout_output_range(aout);
    aout_get_current_limits(aout, i_min, i_max);
}

static void update_aout_fields(uint8_t aout, float *voltage, float *u_min, float *u_max, float *func_freq_max, float *func_amp_min, float *func_amp_max) {
    *voltage = aout_reported_value(aout, AOUT_MODE_VOLTAGE);
    aout_get_voltage_limits(aout, u_min, u_max);
    // BB3 getFunctionGeneratorFrequencyInfo, getFunctionGeneratorAmplitudeInfo
    // (see funcgen.c)
    bool current = aout_is_dac7760(aout) && aout_get_mode(aout) == AOUT_MODE_CURRENT;
    *func_freq_max = aout_is_dac7760(aout) ? 120.0f : 200.0f;
    *func_amp_min = current ? 0 : -10.0f;
    *func_amp_max = current ? 0.024f : 10.0f;
}

static void update_fields(void) {
    dib_fields_t *f = &dib_fields;

    // read once per window by the ADC interrupt (readings.c)
    f->din = readings_get_din();
    f->din_range = get_ioexp1_output(IOEXP1_LEVEL_DIN);
    f->din_speed = get_ioexp1_output(IOEXP1_SLOW_DIN);
    // with the pins driven by the function generator
    f->dout = dout_get_output_state();

    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        update_func_fields(resource);
    }
    f->dout_func_freq_max = 8000.0f;

    int32_t running = 0;
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (funcgen_is_running(resource)) {
            running |= 1 << resource;
        }
    }
    f->funcgen_running = running;

    update_ain_fields(0, &f->ain1, &f->ain1_range, &f->ain1_active_range, &f->ain1_nplc);
    update_ain_fields(1, &f->ain2, &f->ain2_range, &f->ain2_active_range, &f->ain2_nplc);
    update_ain_fields(2, &f->ain3, &f->ain3_range, &f->ain3_active_range, &f->ain3_nplc);
    update_ain_fields(3, &f->ain4, &f->ain4_range, &f->ain4_active_range, &f->ain4_nplc);

    f->ain_line_frequency = (int32_t)ain_get_line_frequency();
    int32_t overflow = 0;
    for (uint8_t ain = 0; ain < AIN_NUM_CHANNELS; ain++) {
        uint8_t range = ain_get_range(ain);
        if (range != AIN_RANGE_NOT_SET && fabsf(ain_get_value(ain)) >= ain_get_full_scale(ain, range)) {
            overflow |= 1 << ain;
        }
    }
    f->ain_overflow = overflow;
    f->afe_id = ain_get_afe_id();

    // AC analysis
    acan_results_t acan;
    if (!acan_is_enabled() || !acan_get_results(&acan)) {
        memset(&acan, 0, sizeof(acan));
    }
    f->acan_enabled = acan_is_enabled();
    f->acan_pair = acan_get_pair();
    f->acan_valid = acan.valid;
    f->acan_voltage_rms = acan.valid ? acan.voltage_rms : NAN;
    f->acan_current_rms = acan.valid ? acan.current_rms : NAN;
    f->acan_active_power = acan.valid ? acan.active_power : NAN;
    f->acan_reactive_power = acan.valid ? acan.reactive_power : NAN;
    f->acan_apparent_power = acan.valid ? acan.apparent_power : NAN;
    f->acan_power_factor = acan.valid ? acan.power_factor : NAN;
    f->acan_charge_ah = acan.valid ? acan.charge_ah : NAN;
    f->acan_energy_wh = acan.valid ? acan.energy_wh : NAN;
    f->acan_running_time = acan.valid ? acan.running_time : 0;
    f->acan_efficiency = acan.valid ? acan_efficiency(&acan) : NAN;

    update_aout7760_fields(0, &f->aout1_mode, &f->aout1_voltage_range, &f->aout1_current_range, &f->aout1_current, &f->aout1_output_enabled, &f->aout1_output_range, &f->aout1_i_min, &f->aout1_i_max);
    update_aout7760_fields(1, &f->aout2_mode, &f->aout2_voltage_range, &f->aout2_current_range, &f->aout2_current, &f->aout2_output_enabled, &f->aout2_output_range, &f->aout2_i_min, &f->aout2_i_max);
    update_aout_fields(0, &f->aout1_voltage, &f->aout1_u_min, &f->aout1_u_max, &f->aout1_func_freq_max, &f->aout1_func_amp_min, &f->aout1_func_amp_max);
    update_aout_fields(1, &f->aout2_voltage, &f->aout2_u_min, &f->aout2_u_max, &f->aout2_func_freq_max, &f->aout2_func_amp_min, &f->aout2_func_amp_max);
    update_aout_fields(2, &f->aout3_voltage, &f->aout3_u_min, &f->aout3_u_max, &f->aout3_func_freq_max, &f->aout3_func_amp_min, &f->aout3_func_amp_max);
    update_aout_fields(3, &f->aout4_voltage, &f->aout4_u_min, &f->aout4_u_max, &f->aout4_func_freq_max, &f->aout4_func_amp_min, &f->aout4_func_amp_max);

    f->pwm_frequency = pwm_get_frequency();
    f->pwm1_duty = pwm_get_duty(0);
    f->pwm2_duty = pwm_get_duty(1);
    f->pwm1_state = pwm_get_state(0);
    f->pwm2_state = pwm_get_state(1);
    f->bias_enabled = get_ioexp1_output(IOEXP1_BIAS_EN);

    f->cal_valid = get_cal_bits(false);
    f->cal_enabled = get_cal_bits(true);
    f->cal_channel = cal_is_active() ? cal_get_channel() + 1 : 0;
}

////////////////////////////////////////////////////////////////////////////////
// The module fields in every frame: the trigger flags and the ranges of the
// channels with the values for the BB3+ data logging (DIN and AIN1 .. AIN4).
// BB3+ gets the values from the fields (din, ain<n>), so a channel range is
// sent only when it changes (and after the assets).

#define NUM_CHANNEL_VALUES (1 + AIN_NUM_CHANNELS)

static struct {
    float min;
    float max;
    uint8_t unit;
    uint8_t version;
} channel_values[NUM_CHANNEL_VALUES];

// the versions sent over each link (bb3p_link_t.user)
typedef struct {
    uint8_t channel_value_versions[NUM_CHANNEL_VALUES];
} link_data_t;

#define MAX_LINKS 2
static link_data_t link_data[MAX_LINKS];
static uint8_t num_links;

static link_data_t *get_link_data(bb3p_link_t *link) {
    if (!link->user) {
        link->user = &link_data[num_links < MAX_LINKS ? num_links++ : MAX_LINKS - 1];
    }
    return (link_data_t *)link->user;
}

static void update_channel_value(uint8_t i, float min, float max, uint8_t unit) {
    if (min != channel_values[i].min || max != channel_values[i].max || unit != channel_values[i].unit || channel_values[i].version == 0) {
        channel_values[i].min = min;
        channel_values[i].max = max;
        channel_values[i].unit = unit;
        if (++channel_values[i].version == 0) {
            channel_values[i].version = 1;
        }
    }
}

// Puts BB3P_FIELD_TAG_CHANNEL_VALUE (channel index, f32 value, f32 min, f32 max,
// u8 unit) in the frame.
static bool put_channel_value(bb3p_writer_t *writer, uint8_t channel, float value, float min, float max, uint8_t unit) {
    uint8_t data[3 * sizeof(float) + 1];
    memcpy(data, &value, sizeof(float));
    memcpy(data + 4, &min, sizeof(float));
    memcpy(data + 8, &max, sizeof(float));
    data[12] = unit;
    return bb3p_put_channel_field(writer, BB3P_FIELD_TAG_CHANNEL_VALUE, channel, data, sizeof(data));
}

static void put_channel_values(bb3p_writer_t *writer, bb3p_link_t *link) {
    link_data_t *data = get_link_data(link);

    update_channel_value(0, 0, 255, BB3P_UNIT_NONE);
    for (uint8_t ain = 0; ain < AIN_NUM_CHANNELS; ain++) {
        uint8_t range = ain_get_range(ain);
        if (range != AIN_RANGE_NOT_SET) {
            float full_scale = ain_get_full_scale(ain, range);
            // AIN2 and AIN4 measure the current
            update_channel_value(1 + ain, -full_scale, full_scale, ain == 1 || ain == 3 ? BB3P_UNIT_AMPER : BB3P_UNIT_VOLT);
        }
    }

    for (uint8_t i = 0; i < NUM_CHANNEL_VALUES; i++) {
        if (channel_values[i].version == 0 || data->channel_value_versions[i] == channel_values[i].version) {
            continue;
        }
        uint8_t channel = i == 0 ? CHANNEL_DIN : CHANNEL_AIN1 + i - 1;
        float value = i == 0 ? readings_get_din() : ain_get_value(i - 1);
        if (!put_channel_value(writer, channel, value, channel_values[i].min, channel_values[i].max, channel_values[i].unit)) {
            break;
        }
        data->channel_value_versions[i] = channel_values[i].version;
    }
}

static void put_fields(bb3p_writer_t *writer, bb3p_link_t *link) {
    uint8_t trigger_flags = funcgen_is_armed() ? BB3P_TRIGGER_ARMED : 0;
    bb3p_put_field(writer, BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS, &trigger_flags, sizeof(trigger_flags));

    put_channel_values(writer, link);
}

static void on_assets_requested(bb3p_link_t *link) {
    memset(get_link_data(link), 0, sizeof(link_data_t));
}

static const bb3p_link_callbacks_t callbacks = {
    .tick_ms = HAL_GetTick,
    .on_field_set = on_field_set,
    .update_fields = update_fields,
    .put_fields = put_fields,
    .on_assets_requested = on_assets_requested,
    .on_datetime = datetime_set,
    .on_trigger_state = funcgen_set_trigger_state,
    // the ADC rate for the streams, before DIB_SYNC_ACK goes out in the next
    // frame: the streams armed by the frame start at the following pulse
    .on_streams_changed = fs_update_rate,
};

void protocol_init(void) {
    bb3p_link_init(&callbacks, assets, sizeof(assets));
}

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-dib-link.c"
