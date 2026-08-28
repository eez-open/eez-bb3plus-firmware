#ifndef CHANNEL_H
#define CHANNEL_H

////////////////////////////////////////////////////////////////////////////////
// Power channel core: set values, limits, current ranges, measurement,
// protections, calibration and the output enable sequence, as in BB3+
// PowerChannel / GenericPowerChannel (eez-bb3plus-cm5-firmware, psu/channel.cpp
// and dib-generic/dib-channel.cpp) and BB3 DCP405 (modular-psu-firmware,
// dib-dcp405/dib-dcp405.cpp).
//
// The core doesn't use the STM32 HAL: the hardware is reached only through the
// hw_... functions declared at the end, implemented in hw.c (STM32) and in
// simulator/src/dib-module.c. DCP405+ has one power channel.

#include <stdbool.h>
#include <stdint.h>

// the status registers and the event queue for BB3+, DCP405+ has one channel
#define BB3P_STATUS_NUM_CHANNELS 1
#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-status.h"

////////////////////////////////////////////////////////////////////////////////
// Parameters, same values as the Power channel in the module metadata
// (dib-module-dcp405.eez-project)

#define CH_MAX_CALIBRATION_POINTS 20
#define CH_CALIBRATION_REMARK_MAX_LENGTH 32

typedef struct {
    float U_MIN, U_DEF, U_MAX;
    float U_MIN_STEP, U_DEF_STEP, U_MAX_STEP;

    float I_MIN, I_DEF, I_MAX;
    float I_MIN_STEP, I_DEF_STEP, I_MAX_STEP;

    float I_LOW_RANGE_MAX;

    uint8_t U_CAL_NUM_POINTS;
    float U_CAL_POINTS[2];
    float U_CAL_I_SET;

    uint8_t I_CAL_NUM_POINTS;
    float I_CAL_POINTS[2];
    float I_CAL_U_SET;

    uint8_t I_LOW_RANGE_CAL_NUM_POINTS;
    float I_LOW_RANGE_CAL_POINTS[2];
    float I_LOW_RANGE_CAL_U_SET;

    bool OVP_DEFAULT_STATE;
    float OVP_MIN_DELAY, OVP_DEFAULT_DELAY, OVP_MAX_DELAY;

    bool OCP_DEFAULT_STATE;
    float OCP_MIN_DELAY, OCP_DEFAULT_DELAY, OCP_MAX_DELAY;

    bool OPP_DEFAULT_STATE;
    float OPP_MIN_DELAY, OPP_DEFAULT_DELAY, OPP_MAX_DELAY;
    float OPP_MIN_LEVEL, OPP_DEFAULT_LEVEL;

    float PTOT;

    float U_RESOLUTION, U_RESOLUTION_DURING_CALIBRATION;
    float I_RESOLUTION, I_RESOLUTION_DURING_CALIBRATION;
    float I_LOW_RESOLUTION, I_LOW_RESOLUTION_DURING_CALIBRATION;
    float P_RESOLUTION;

    // added to the DAC value and subtracted from the measured value (not in
    // the simulator)
    float VOLTAGE_GND_OFFSET;
    float CURRENT_GND_OFFSET;

    float CALIBRATION_DATA_TOLERANCE_PERCENT;

    float OCP_TRIP_LEVEL_PERCENT;
    float OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE;
    float OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE;
} ch_params_t;

extern const ch_params_t ch_params;

// Full scale of the DAC (set) and of the ADC (mon) values, both with the
// 2.5 V reference, from the post-regulator: U 2.5 V * 124K / 7.5K, I_mon
// 2.5 V / (0R010 * 36K / 750R), measured U_mon 41.37 V and I_mon 5.204 A, the
// GND offsets (ch_params) apply to both. The low current range is 1/100 of
// the high range (1R shunt).
#define CH_U_DAC_FULL_SCALE 41.333f
#define CH_I_DAC_FULL_SCALE 5.0f
#define CH_U_MON_FULL_SCALE 41.333f
#define CH_I_MON_FULL_SCALE 5.208f

// BB3 CurrentRange
#define CH_CURRENT_RANGE_HIGH 0
#define CH_CURRENT_RANGE_LOW 1

// BB3 CurrentRangeSelectionMode
#define CH_CURRENT_RANGE_SELECTION_USE_BOTH 0
#define CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH 1
#define CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW 2

// OVP type
#define CH_OVP_TYPE_SW 0
#define CH_OVP_TYPE_HW 1

// QUEStionable / OPERation INSTrument summary bits (BB3P_QUES_...,
// BB3P_OPER_...), BB3+ reads them with STATus:INSTrument:ISUMmary?
#define CH_QUES_VOLT BB3P_QUES_VOLT
#define CH_QUES_CURR BB3P_QUES_CURR
#define CH_QUES_TEMP BB3P_QUES_TEMP
#define CH_QUES_RPOL BB3P_QUES_RPOL
#define CH_QUES_OVP BB3P_QUES_OVP
#define CH_QUES_OCP BB3P_QUES_OCP
#define CH_QUES_OPP BB3P_QUES_OPP
#define CH_QUES_LIST_UNDERRUN BB3P_QUES_LIST_UNDERRUN
#define CH_QUES_FAULT BB3P_QUES_FAULT

#define CH_OPER_CALI BB3P_OPER_CALI
#define CH_OPER_TRIG BB3P_OPER_TRIG
#define CH_OPER_CV BB3P_OPER_CV
#define CH_OPER_CC BB3P_OPER_CC
#define CH_OPER_OE_OFF BB3P_OPER_OE_OFF
#define CH_OPER_RSENS_ON BB3P_OPER_RSENS_ON
#define CH_OPER_RPROG_ON BB3P_OPER_RPROG_ON

// ch_status field (the module GUI pages): the channel state flags
#define CH_STATUS_OUTPUT_ENABLED    (1U << 0)
#define CH_STATUS_CV                (1U << 1)
#define CH_STATUS_CC                (1U << 2)
#define CH_STATUS_OVP_TRIPPED       (1U << 3)
#define CH_STATUS_OCP_TRIPPED       (1U << 4)
#define CH_STATUS_OPP_TRIPPED       (1U << 5)
#define CH_STATUS_CURRENT_RANGE_LOW (1U << 6)
#define CH_STATUS_RPOL              (1U << 7)
#define CH_STATUS_POWER_OK          (1U << 8)
#define CH_STATUS_TEST_OK           (1U << 9)
#define CH_STATUS_CALIBRATING       (1U << 10)
#define CH_STATUS_U_CAL_EXISTS      (1U << 11)
#define CH_STATUS_I_CAL_EXISTS      (1U << 12)
#define CH_STATUS_I_LOW_CAL_EXISTS  (1U << 13)
#define CH_STATUS_INHIBITED         (1U << 14)
#define CH_STATUS_TEMPERATURE_VALID (1U << 15)

// BB3 SCPI errors used by the core and the commands (bb3/scpi/scpi_user_config.h)
#define CH_ERROR_CHANNEL_NOT_FOUND 100
#define CH_ERROR_CALIBRATION_STATE_IS_OFF 101
#define CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS 104
#define CH_ERROR_CAL_VALUE_OUT_OF_RANGE 107
#define CH_ERROR_CAL_OUTPUT_DISABLED 108
#define CH_ERROR_INVALID_CAL_DATA 109
#define CH_ERROR_CAL_PARAMS_MISSING 110
#define CH_ERROR_TOO_FEW_CAL_POINTS 111
#define CH_ERROR_POWER_LIMIT_EXCEEDED 150
#define CH_ERROR_VOLTAGE_LIMIT_EXCEEDED 151
#define CH_ERROR_CURRENT_LIMIT_EXCEEDED 152
#define CH_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION 201
#define CH_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER 308
// the errors of CH1, BB3+ changes them to the CHn of the channel
#define CH_ERROR_CH1_FAULT_DETECTED -260
#define CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED 510

// BB3P_TRIGGER_STATE_... (TRIGger:STATe?)
#define CH_TRIGGER_STATE_IDLE BB3P_TRIGGER_STATE_IDLE
#define CH_TRIGGER_STATE_INITIATED BB3P_TRIGGER_STATE_INITIATED
#define CH_TRIGGER_STATE_EXECUTING BB3P_TRIGGER_STATE_EXECUTING
#define CH_TRIGGER_STATE_FINISHED BB3P_TRIGGER_STATE_FINISHED

// BB3 TriggerMode
#define CH_TRIGGER_MODE_FIXED 0
#define CH_TRIGGER_MODE_LIST 1
#define CH_TRIGGER_MODE_STEP 2
#define CH_TRIGGER_MODE_FUNCGEN 3

// BB3 TriggerOnListStop
#define CH_LIST_STOP_OUTPUT_OFF 0
#define CH_LIST_STOP_SET_TO_FIRST_STEP 1
#define CH_LIST_STOP_SET_TO_LAST_STEP 2
#define CH_LIST_STOP_STANDBY 3

// BB3P_WAVEFORM_... (BB3 function_generator::Waveform)
#define CH_WAVEFORM_DC 1
#define CH_WAVEFORM_SINE 2
#define CH_WAVEFORM_HALF_RECTIFIED 3
#define CH_WAVEFORM_FULL_RECTIFIED 4
#define CH_WAVEFORM_TRIANGLE 5
#define CH_WAVEFORM_SQUARE 6
#define CH_WAVEFORM_PULSE 7
#define CH_WAVEFORM_SAWTOOTH 8

// resources of the trigger modes and the function generator
#define CH_RESOURCE_U 0
#define CH_RESOURCE_I 1

// BB3 psu/channel.h
#define CH_RAMP_DURATION_DEF_VALUE_U 0.01f
#define CH_RAMP_DURATION_DEF_VALUE_I 0.0f
#define CH_U_RAMP_DURATION_MIN_VALUE 0.002f
#define CH_RAMP_DURATION_MIN_VALUE 0.002f
#define CH_RAMP_DURATION_MAX_VALUE 10.0f
#define CH_OUTPUT_DELAY_DURATION_MIN_VALUE 0.001f
#define CH_OUTPUT_DELAY_DURATION_MAX_VALUE 10.0f
#define CH_OUTPUT_DELAY_DURATION_DEF_VALUE 0.01f

#define CH_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED 202
#define CH_ERROR_INCOMPATIBLE_TRANSIENT_MODES 304

////////////////////////////////////////////////////////////////////////////////
// Calibration data of one value (voltage, current high range, current low
// range): BB3 CalibrationValueConfiguration. dac - the value set (before
// calibration), value - the measured value, adc - the value measured by the
// module.

typedef struct {
    float dac;
    float value;
    float adc;
} ch_cal_point_t;

typedef struct {
    uint8_t num_points; // 0 or 1 - not calibrated
    ch_cal_point_t points[CH_MAX_CALIBRATION_POINTS];
} ch_cal_value_t;

#define CH_CAL_VALUE_U 0
#define CH_CAL_VALUE_I_HIGH 1
#define CH_CAL_VALUE_I_LOW 2
#define CH_NUM_CAL_VALUES 3

typedef struct {
    ch_cal_value_t values[CH_NUM_CAL_VALUES];
    uint32_t date; // seconds since 1970, BB3+ local time
    char remark[CH_CALIBRATION_REMARK_MAX_LENGTH + 1];
} ch_cal_conf_t;

////////////////////////////////////////////////////////////////////////////////
// Protection

typedef struct {
    bool state;    // enabled
    float level;   // OVP and OPP
    float delay;   // s
    bool tripped;
    bool alarmed;  // condition is present, waiting for the delay
    uint32_t alarm_start_ms;
} ch_protection_t;

////////////////////////////////////////////////////////////////////////////////
// Measured value: last (one measurement window), calibrated and rounded to the
// resolution, and averaged (moving average of the last values, displayed)

#define CH_MON_AVERAGING_VALUES 10

typedef struct {
    float last;
    float avg;
    bool measured;

    float avg_prev;
    float values[CH_MON_AVERAGING_VALUES];
    uint8_t num_values;
    uint8_t next_value;
} ch_mon_t;

////////////////////////////////////////////////////////////////////////////////
// Function generator waveform of a resource (BB3 WaveformParameters)

typedef struct {
    uint8_t waveform; // CH_WAVEFORM_...
    float frequency;
    float phase_shift; // degrees
    float amplitude;
    float offset;
    float duty; // %
} ch_funcgen_t;

////////////////////////////////////////////////////////////////////////////////
// Display view settings of the GUI (module pages), only stored by the module

#define CH_DISPLAY_VALUE_VOLTAGE 0
#define CH_DISPLAY_VALUE_CURRENT 1
#define CH_DISPLAY_VALUE_POWER 2

#define CH_DISPLAY_VALUE_SCALE_LIMIT 0
#define CH_DISPLAY_VALUE_SCALE_MAX 1
#define CH_DISPLAY_VALUE_SCALE_CUSTOM 2

// (the settings are the fields ch_dv1_*, ch_dv2_* and ch_yt_view_rate,
// see dib_fields.h)

////////////////////////////////////////////////////////////////////////////////
// Channel state

typedef struct {
    // settings
    float u_set;
    float i_set;
    float u_step;
    float i_step;
    float u_limit;
    float i_limit;
    float p_limit;

    ch_protection_t ovp;
    uint8_t ovp_type; // CH_OVP_TYPE_...
    ch_protection_t ocp;
    ch_protection_t opp;

    bool output_enabled;
    bool rsense_enabled;
    bool rprog_enabled;

    uint8_t current_range_selection_mode; // CH_CURRENT_RANGE_SELECTION_...
    bool auto_select_current_range;
    uint8_t current_range; // CH_CURRENT_RANGE_..., in use

    bool cal_enabled;
    ch_cal_conf_t cal_conf;

    // transient modes (transient.c), [CH_RESOURCE_U], [CH_RESOURCE_I]
    uint8_t trigger_mode[2]; // CH_TRIGGER_MODE_...
    float trigger_level[2];
    float ramp_duration[2];
    float output_delay;
    bool trigger_output_state;
    uint8_t trigger_on_list_stop; // CH_LIST_STOP_...
    ch_funcgen_t funcgen[2];

    // status
    bool cv_mode;
    bool cc_mode;
    bool rpol;     // remote sense reverse polarity
    bool power_ok; // pre-regulator PWRGOOD
    bool test_ok;  // module test (IOEXP, ADC, EEPROM)

    ch_mon_t u_mon;
    ch_mon_t i_mon;
    // last measured values before the calibration (DIAG:ADC?)
    float u_mon_adc;
    float i_mon_adc;
    float temperature; // C, NAN if not measured

    uint8_t trigger_state; // CH_TRIGGER_STATE_... (transient.c)

    // DAC of the resource is driven by a transient mode (ramp, waveform), not
    // by the set value
    bool transient_dac[2];

    // BB3+ inhibit input (BB3P_FIELD_TAG_INHIBIT): the hardware output is
    // off, output_enabled is not changed (enabled again when released)
    bool inhibited;

    // the output enable changed, BB3+ is asked for DIB SYNC
    // (BB3P_FIELD_TAG_DIB_SYNC_REQUEST)
    bool dib_sync_request;

    // internal
    uint32_t last_mon_ms;
    uint32_t auto_range_check_ms;
    bool hw_ovp_active;
    bool falling_edge;
    uint32_t falling_edge_timeout_ms;
    float falling_edge_prev_u_mon;
} ch_t;

extern ch_t ch;

////////////////////////////////////////////////////////////////////////////////
// Core API. Setters don't check the values (the SCPI handlers check them, with
// BB3 errors), they apply them to the hardware. Values are rounded to the
// resolution (except while calibrating).

void ch_init(void);

// BB3 *RST: output off, values to min, protections to the defaults, remote
// sense/programming off, current range selection BEST, calibration enabled if
// it exists.
void ch_reset(void);

// Called from the main loop, handles the measurement, protections, CC/CV and
// the automatic current range.
void ch_tick(void);

// The measurement window ends now (the readings taken so far), e.g. before
// the ADC rate changes (field_stream.c).
void ch_measure_now(void);

bool ch_is_ok(void);

float ch_get_voltage_resolution(void);
float ch_get_current_resolution(float value);
float ch_get_current_resolution_of_range(void);
float ch_round_voltage(float value);
float ch_round_current(float value);
float ch_round_power(float value);

void ch_set_voltage(float value);
void ch_set_current(float value);
void ch_set_voltage_step(float step);
void ch_set_current_step(float step);
void ch_set_voltage_limit(float limit);
void ch_set_current_limit(float limit);
void ch_set_power_limit(float limit);
float ch_get_max_current_limit(void);

bool ch_is_voltage_limit_exceeded(float u);
bool ch_is_current_limit_exceeded(float i);
bool ch_is_power_limit_exceeded(float u, float i);

// BB3P_FIELD_TAG_INHIBIT
void ch_set_inhibited(bool inhibited);
// BB3P_FIELD_TAG_ALL_OUTPUTS_OFF
void ch_all_outputs_off(void);

// The status bits of the channel (CH_QUES_..., CH_OPER_...) for BB3+.
void ch_set_ques_bits(uint16_t mask, bool on);
void ch_set_oper_bits(uint16_t mask, bool on);
// Event of the channel for BB3+ (BB3P_EVENT_TYPE_...), e.g. "OCP tripped".
void ch_push_event(uint8_t type, const char *text);

// Returns 0 or the SCPI error, as BB3 testOutputEnable.
int ch_test_output_enable(bool enable);
// Returns 0 or the SCPI error.
int ch_output_enable(bool enable);

void ch_set_ovp_state(bool state);
void ch_set_ovp_type(uint8_t type);
void ch_set_ovp_level(float level);
void ch_set_ovp_delay(float delay);
void ch_set_ocp_state(bool state);
void ch_set_ocp_delay(float delay);
void ch_set_opp_state(bool state);
void ch_set_opp_level(float level);
void ch_set_opp_delay(float delay);
bool ch_is_tripped(void);
void ch_clear_protection(void);
// max OVP level: U_MAX
float ch_get_u_max_ovp_level(void);

void ch_set_remote_sense(bool enable);
// Remote programming sets the voltage limit, voltage and OVP to max.
void ch_set_remote_programming(bool enable);

void ch_set_current_range_selection_mode(uint8_t mode);
void ch_set_auto_select_current_range(bool enable);
// Used by the calibration procedure to select the range directly.
void ch_set_current_range(uint8_t range);
float ch_get_dual_range_max(void);

// Set value to the DAC value (calibrated), not clamped to the DAC range.
float ch_voltage_to_dac(float value);
float ch_current_to_dac(float value, uint8_t range);
// DAC value of the set value, clamped
uint16_t ch_dac_clamp(float dac);
// Writes the set values to the DAC (for the resources not driven by a
// transient mode) and the current range to the hardware.
void ch_apply_dacs(void);

bool ch_is_voltage_calibration_exists(void);
bool ch_is_current_calibration_exists(uint8_t range);
bool ch_is_calibration_exists(void);
void ch_set_calibration_enabled(bool enable);

// Raw ADC reading (see hw_get_mon_reading) of U (CH_RESOURCE_U) or I
// (CH_RESOURCE_I) to the calibrated value, as measured by the channel:
// value = offset + scale * raw for the reading seq (the current range in
// effect at it). The transform is the same up to *end_seq (the next current
// range change), if *has_end. Returns false if the calibration is not linear
// (more than two points), then use ch_mon_raw_to_value.
bool ch_get_mon_transform(uint8_t resource, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end);
float ch_mon_raw_to_value(uint8_t resource, uint32_t seq, float raw);

// Power from the averaged values
float ch_get_power(void);

// "CV", "CC" or "UR"
const char *ch_get_mode_str(void);

////////////////////////////////////////////////////////////////////////////////
// Calibration data storage and procedure (cal.c)

// Loads the calibration from the EEPROM, returns the saved calibration
// enabled flag.
bool cal_init(void);
// mapping of the value to the DAC value and of the measured value (ADC)
float cal_remap_value(float value, const ch_cal_value_t *cal);
float cal_remap_adc(float value, const ch_cal_value_t *cal);

// Calibration procedure (BB3 CalibrationEditor) in progress
bool cal_is_calibrating(void);
// Called when the output is disabled (stops the calibration procedure).
void cal_on_output_disabled(void);

// SCPI CALibration commands, return 0 or the SCPI error
int cal_mode(bool enable);
int cal_level(bool voltage, int32_t point, float level);
int cal_data(bool voltage, float data);
int cal_current_range(uint8_t range);
int cal_set_remark(const char *remark, uint16_t length);
// editor remark while calibrating, else the saved one
const char *cal_get_remark(void);
int cal_save(void);
int cal_set_state(bool enable);
int cal_clear(void);

// DIAGnostic:CALibration? lines
typedef void (*cal_line_t)(void *ctx, const char *text);
void cal_diag_lines(cal_line_t line, void *ctx);

////////////////////////////////////////////////////////////////////////////////
// Transient modes (transient.c): STEP (trigger levels, ramps, output delay),
// LIST (steps streamed from BB3+) and the function generator, run by the BB3+
// trigger (the internal SCPI commands INITiate, *TRG, ABORt, TRIGger:STATe?).

void tr_init(void);
void tr_reset(void);
void tr_tick(void);

// INITiate, returns 0 or the SCPI error (BB3 checkTrigger)
int tr_initiate(void);
// *TRG: the execution starts at the DIB SYNC pulse after the next DIB_SYNC
// field
int tr_trigger(void);
// DIB_SYNC field received, from the comm protocol
void tr_on_dib_sync_field(void);
// DIB SYNC pulse, from the interrupt (the simulator dib_sync)
void tr_on_dib_sync_pulse(void);
// ABORt
void tr_abort(void);
// CH_TRIGGER_STATE_...
uint8_t tr_get_state(void);
// IDLE or FINISHED: the trigger modes and the set values can be changed
bool tr_is_idle(void);

// LIST:BUFFer commands, return 0 or the SCPI error
int tr_list_define(uint32_t num_steps, float max_i, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length);
int tr_list_data(uint32_t first_step, const uint8_t *data, uint32_t length);
void tr_list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free, bool *underrun);
void tr_list_get_capability(uint32_t *size, float *min_dwell, float *max_dwell);

// The output is disabled (e.g. protection), the transient execution stops.
void tr_on_output_disabled(void);
// The transient modes are running (trigger EXECUTING, not finished)
bool tr_is_running(void);

// SCPI, return 0 or the SCPI error
int tr_set_trigger_mode(uint8_t resource, uint8_t mode);
int tr_set_waveform(uint8_t resource, uint8_t waveform);
// max. function generator frequency (Hz)
float tr_get_frequency_max(void);
int tr_set_frequency(uint8_t resource, float frequency);
int tr_set_phase_shift(uint8_t resource, float phase_shift);
int tr_set_amplitude(uint8_t resource, float amplitude);
int tr_set_offset(uint8_t resource, float offset);
int tr_set_duty(uint8_t resource, float duty);
// MIN, MAX and DEF of a function generator parameter (TR_FUNCGEN_...)
#define TR_FUNCGEN_FREQUENCY 0
#define TR_FUNCGEN_PHASE_SHIFT 1
#define TR_FUNCGEN_AMPLITUDE 2
#define TR_FUNCGEN_OFFSET 3
#define TR_FUNCGEN_DUTY 4
void tr_get_funcgen_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def);
// the function generator parameters of the resource were changed directly
// (BB3+ custom fields), applied if running
void tr_funcgen_changed(uint8_t resource);
// Value (V or A) the DAC outputs now while the function generator runs, it is
// reported as the set value (as BB3 set it in the function generator tick),
// false if the function generator doesn't drive the resource
bool tr_get_funcgen_value(uint8_t resource, float *value);

// Date and time from BB3+ (SYSTem:DATE and SYSTem:TIME), seconds since
// 1970, 0 if not received yet.
void datetime_set_date(int year, int month, int day);
void datetime_set_time(int hour, int minute, int second);
uint32_t datetime_now(void);

////////////////////////////////////////////////////////////////////////////////
// Hardware, implemented in hw.c (STM32) and simulator/src/dib-module.c

uint32_t hw_tick_ms(void);
// microseconds, wraps around, called at least every few seconds
uint32_t hw_tick_us(void);

// DAC values (16-bit), the DAC tick writes them (dac_output.c)
void hw_set_u_dac(uint16_t value);
void hw_set_i_dac(uint16_t value);
// ramp from 0 to the value after the delay (s), executed by the DAC tick
void hw_set_dac_ramp(uint8_t resource, float delay, float duration, uint16_t value);
// waveform offset_dac + amplitude_dac * f(phi) / 2 (BB3P_OutputValue
// WAVEFORM), executed by the DAC tick
void hw_set_dac_waveform(uint8_t resource, uint8_t waveform, float frequency, float phase_shift, float amplitude_dac, float offset_dac, float duty);
// f(phi) of the waveform value the DAC outputs now, false if the DAC doesn't
// execute a waveform
bool hw_get_dac_waveform_shape(uint8_t resource, float *shape);

void hw_set_output_enable(bool enable);
void hw_set_current_range(uint8_t range);
void hw_set_ovp_enable(bool enable);
void hw_set_remote_sense(bool enable);
void hw_set_remote_programming(bool enable);

// IOEXP inputs
bool hw_is_cc_active(void);
bool hw_is_cv_active(void);
bool hw_is_power_good(void);
bool hw_is_rsense_error(void);
bool hw_is_ovp_fault(void);

// Average of the ADC samples taken since the last call, as a fraction of the
// full scale (-1 .. 1), the number of samples and the number of samples taken
// so far (hw_mon_write_seq() of the last of them + 1, the field sample streams
// time base), returns false if there are no new samples.
bool hw_read_mon(float *u_mon, float *i_mon, uint32_t *num_samples, uint32_t *end_seq);

// ADC samples per second of hw_read_mon: CH_MON_SAMPLE_RATE_DEFAULT from the
// start, the field sample streams switch to faster ones when they need them
// (field_stream.c). The ADS131A04 data rates are CH_MON_F_MOD / OSR (OSR 32 ..
// 4096), rounded down (e.g. 85333).
#define CH_MON_F_MOD 4096000U
#define CH_MON_SAMPLE_RATE_DEFAULT 1000U
uint32_t hw_mon_sample_rate(void);

// Changes the ADC samples per second: *seq is the number of the readings
// taken at the old rate, the readings from it on are at the new rate (the
// readings at the change are invalid, hw_get_mon_reading). Between begin and
// end no readings are taken, false if the rate is not changed (end is still
// called).
bool hw_mon_rate_switch_begin(uint32_t rate, uint32_t *seq);
void hw_mon_rate_switch_end(void);

// Raw ADC readings of U_mon and I_mon, signed, CH_MON_RAW_MAX is the full
// scale, numbered from 0 (wraps around), for the field sample streams above
// 1 kSPS (field_stream.c): the number of readings taken so far, the oldest
// reading still kept and the reading seq, false if it is not taken yet or
// not kept any more.
#define CH_MON_RAW_MAX ((1 << 23) - 1)
uint32_t hw_mon_write_seq(void);
uint32_t hw_mon_oldest_seq(void);
bool hw_get_mon_reading(uint32_t seq, int32_t *u_raw, int32_t *i_raw);

// Channel temperature in C, returns false if it can't be read.
bool hw_read_temperature(float *temperature);

// DIAGnostic:INFOrmation:ADC? lines of the hardware: ADC capture and CPU load
void hw_diag_lines(cal_line_t line, void *ctx);

// EEPROM (M24C32, 4 KB), return false on error
#define HW_EEPROM_SIZE 4096
bool hw_eeprom_read(uint16_t address, void *data, uint16_t size);
bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size);

#endif // CHANNEL_H
