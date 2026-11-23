#ifndef CHANNEL_H
#define CHANNEL_H

////////////////////////////////////////////////////////////////////////////////
// Power channel core: set values, limits, current ranges, measurement,
// protections, calibration and the output enable sequence, as in BB3 DCP405
// (psu/channel.cpp and dib-dcp405/dib-dcp405.cpp in modular-psu-firmware).
//
// The core doesn't call the STM32 HAL: the hardware is reached only through
// the hw_... functions declared at the end, implemented in hw.c (STM32) and in
// simulator/src/module.c. DCP405+ has one power channel.

#include <stdbool.h>
#include <stdint.h>

// the module runtime (bb3-module.h) and its options
#include "dcp405.h"

// Takes one line of a DIAGnostic query (cal_diag_lines, hw_diag_..._lines).
typedef void (*diag_line_t)(void *ctx, const char *text);

////////////////////////////////////////////////////////////////////////////////
// Parameters: the DCP405+ ratings and defaults (ch_params in channel.c), the
// source of truth

#define CH_MAX_CALIBRATION_POINTS 20
// Points the calibration editor takes. The values are converted with the
// line through the first and the last point (cal_remap_value, cal_remap_adc
// and the transform of the field sample streams, ch_get_mon_transform), so
// more points would not be used. The record keeps room for
// CH_MAX_CALIBRATION_POINTS (the EEPROM layout).
#define CH_CAL_EDIT_MAX_POINTS 2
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

// The ratings of the channel as BB3+ sees it: ch_params, or those of the
// coupled channel on the leader of a series (U, P x 2) or parallel (I, P x 2)
// coupling (coupling.c). The range checks of the set values use them.
typedef struct {
    float U_MIN, U_DEF, U_MAX;
    float I_MIN, I_DEF, I_MAX;
    float PTOT;
    float OPP_MIN_LEVEL, OPP_DEFAULT_LEVEL;
} ch_rating_t;

const ch_rating_t *ch_rating(void);

// Full scale of the DAC (set) and of the ADC (mon) values, both with the
// 2.5 V reference, from the post-regulator: U 2.5 V * 124K / 7.5K, I_mon
// 2.5 V / (0R010 * 36K / 750R), measured U_mon 41.37 V and I_mon 5.204 A, the
// GND offsets (ch_params) apply to both. The current values are of the high
// range, see ch_i_dac_full_scale and ch_i_mon_full_scale.
#define CH_U_DAC_FULL_SCALE 41.333f
#define CH_I_DAC_FULL_SCALE 5.0f
#define CH_U_MON_FULL_SCALE 41.333f
#define CH_I_MON_FULL_SCALE 5.208f

// the low current range is the high range divided by this (1R shunt), also
// its GND offset
#define CH_I_LOW_RANGE_DIVIDER 100.0f

// the largest DAC code
#define CH_DAC_MAX 65535.0f

// BB3 CurrentRange
#define CH_CURRENT_RANGE_HIGH 0
#define CH_CURRENT_RANGE_LOW 1

// BB3 CurrentRangeSelectionMode; USE_BOTH (Best): the range of I_SET
#define CH_CURRENT_RANGE_SELECTION_USE_BOTH 0
#define CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH 1
#define CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW 2

// OVP type
#define CH_OVP_TYPE_SW 0
#define CH_OVP_TYPE_HW 1

// status field (the module GUI pages): the channel state flags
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
#define CH_STATUS_OTP_TRIPPED       (1U << 16)

// SCPI errors of the core and the commands: the codes of bb3-module.h are used
// as BB3_SCPI_ERROR_..., these are the other BB3 codes the DCP405+ returns
// (src/bb3/scpi/scpi_user_config.h in eez-bb3plus-cm5-firmware)
#define CH_ERROR_CAL_VALUE_OUT_OF_RANGE 107
#define CH_ERROR_CAL_OUTPUT_DISABLED 108
#define CH_ERROR_TOO_FEW_CAL_POINTS 111
#define CH_ERROR_VOLTAGE_LIMIT_EXCEEDED 151
#define CH_ERROR_CURRENT_LIMIT_EXCEEDED 152
#define CH_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED 202
// the errors of CH1, BB3+ changes them to the CHn of the channel
#define CH_ERROR_CH1_FAULT_DETECTED -260
#define CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED 510

// CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED: the output can't be enabled, and
// the trigger can't be initiated, while the output is off and more than this
// voltage is measured on it (BB3 ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF)
#define CH_EXTERNAL_VOLTAGE_MAX 40.0f

// resources of the trigger modes and the function generator
#define CH_RESOURCE_U 0
#define CH_RESOURCE_I 1

// Remote programming (ch.rprog): the set voltage (AUX_USET_SW) or the set
// current (AUX_ISET_SW) comes from the RProg input on the front panel, 0 to
// 2.5 V for 0 to the full scale. The two share the input, so only one of them
// can be on. The hardware gives the control loop the lower of the DAC value
// and the input, so the DAC of the programmed value is set to its full scale.
#define CH_RPROG_OFF 0
#define CH_RPROG_VOLTAGE 1
#define CH_RPROG_CURRENT 2

// BB3 psu/channel.h in modular-psu-firmware. The current ramp and the output
// delay can be 0 (no ramp, no delay), as BB3 allowed on its ramp page.
#define CH_RAMP_DURATION_DEF_VALUE_U 0.01f
#define CH_RAMP_DURATION_DEF_VALUE_I 0.0f
#define CH_RAMP_DURATION_MIN_VALUE_U 0.002f
#define CH_RAMP_DURATION_MIN_VALUE_I 0.0f
#define CH_RAMP_DURATION_MAX_VALUE 10.0f
#define CH_OUTPUT_DELAY_DURATION_MIN_VALUE 0.0f
#define CH_OUTPUT_DELAY_DURATION_MAX_VALUE 10.0f
#define CH_OUTPUT_DELAY_DURATION_DEF_VALUE 0.01f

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

// Over-temperature protection of the power stage, the channel OTP of BB3
// (OTP_CH_DEFAULT_... in psu/conf.h, the ranges OTP_AUX_MIN/MAX_... in
// psu/conf_advanced.h of modular-psu-firmware)
#define CH_OTP_DEFAULT_STATE true
#define CH_OTP_DEFAULT_LEVEL 60.0f
#define CH_OTP_DEFAULT_DELAY 30.0f
#define CH_OTP_MIN_LEVEL 0.0f
#define CH_OTP_MAX_LEVEL 100.0f
#define CH_OTP_MIN_DELAY 0.0f
#define CH_OTP_MAX_DELAY 300.0f

typedef struct {
    bool state;    // enabled
    float level;   // OVP, OPP and OTP
    float delay;   // s
    bool tripped;
    bool alarmed;  // condition is present, waiting for the delay
    uint32_t alarm_start_ms;
} ch_protection_t;

////////////////////////////////////////////////////////////////////////////////
// Measured value: last (one measurement window), calibrated and rounded to the
// resolution, and averaged (moving average of the last values). avg is the
// value of the fields u.mon and i.mon (BB3+ shows it), the field sample
// streams of these fields send the raw readings.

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
// Display view settings of the GUI (module pages), only stored by the module

#define CH_DISPLAY_VALUE_VOLTAGE 0
#define CH_DISPLAY_VALUE_CURRENT 1
#define CH_DISPLAY_VALUE_POWER 2

#define CH_DISPLAY_VALUE_SCALE_LIMIT 0
#define CH_DISPLAY_VALUE_SCALE_MAX 1
#define CH_DISPLAY_VALUE_SCALE_CUSTOM 2

// (the settings are the fields dv and yt_view_rate,
// see module_fields.h)

////////////////////////////////////////////////////////////////////////////////
// Channel state

typedef struct {
    // settings
    float u_set;
    float i_set;
    float u_step;
    float i_step;
    float u_limit;
    // the current limit in use: i_limit_user, at most the max of the current
    // range selection (50 mA with ALWAYS_LOW)
    float i_limit;
    // the current limit set by the user (GUI, SCPI, profile), it comes back
    // when the range selection allows it again
    float i_limit_user;
    float p_limit;

    ch_protection_t ovp;
    uint8_t ovp_type; // CH_OVP_TYPE_...
    ch_protection_t ocp;
    ch_protection_t opp;
    ch_protection_t otp;

    bool output_enabled;
    bool rsense_enabled;
    uint8_t rprog; // CH_RPROG_...

    uint8_t current_range_selection_mode; // CH_CURRENT_RANGE_SELECTION_...
    uint8_t current_range; // CH_CURRENT_RANGE_..., in use

    bool cal_enabled;
    ch_cal_conf_t cal_conf;

    // transient modes (transient.c), [CH_RESOURCE_U], [CH_RESOURCE_I]
    bb3_trigger_mode_t trigger_mode[2];
    float trigger_level[2];
    float ramp_duration[2];
    float output_delay;
    bool trigger_output_state;
    bb3_list_stop_t trigger_on_list_stop;
    bb3_waveform_params_t funcgen[2]; // function generator, by CH_RESOURCE_...

    // status
    bool cv_mode;
    bool cc_mode;
    bool rpol;     // remote sense reverse polarity
    bool power_ok; // pre-regulator PWRGOOD
    bool test_ok;  // module test: the IOEXP answered (hw_is_test_ok)

    ch_mon_t u_mon;
    ch_mon_t i_mon;
    // last measured values before the calibration (DIAG:INFO:ADC?)
    float u_mon_adc;
    float i_mon_adc;
    float temperature; // C, NAN if not measured

    // DAC of the resource is driven by a transient mode (ramp, waveform), not
    // by the set value
    bool transient_dac[2];

    // BB3+ inhibit input (BB3_RECORD_TAG_INHIBIT): the hardware output is
    // off, output_enabled is not changed (enabled again when released)
    bool inhibited;

    // internal
    uint32_t last_mon_ms;
    // after the output enable the DACs stay at the off values until the ramp
    // to the set values starts (oe_ramp_tick): the sync pulse that latched the
    // output enable came (at oe_ramp_sync_us), the ramp starts after a delay,
    // then the output settles (HW OVP waits for it)
    bool oe_ramp_pending;
    bool oe_ramp_synced;
    bool oe_ramp_settling;
    uint32_t oe_ramp_sync_us;
    bool hw_ovp_active;
    // hw_tick_us() when HW OVP was activated
    uint32_t hw_ovp_active_us;
    bool falling_edge;
    uint32_t falling_edge_timeout_ms;
    float falling_edge_prev_u_mon;
} ch_t;

extern ch_t ch;

////////////////////////////////////////////////////////////////////////////////
// Core API. The ch_set_... setters don't check the values (the SCPI handlers
// and on_field_set in protocol.c check them, with BB3 errors), they apply them
// to the hardware. Values are rounded to the resolution (except while
// calibrating). The cal_... and tr_... functions below check the values and
// the state themselves and return the SCPI error.

void ch_init(void);

// BB3 *RST: output off, values to min, protections to the defaults, remote
// sense/programming off, current range selection BEST, calibration enabled if
// it exists.
void ch_reset(void);

// Called from the main loop, handles the measurement, protections, CC/CV and
// the automatic current range.
void ch_tick(void);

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

// BB3_RECORD_TAG_INHIBIT
void ch_set_inhibited(bool inhibited);
// BB3_RECORD_TAG_ALL_OUTPUTS_OFF
void ch_all_outputs_off(void);
// BB3_RECORD_TAG_COUPLING: the output off, the coupled LED (the output LED red
// instead of green) for a role other than NONE, the leader or the follower
// of a series or parallel coupling (coupling.c)
void ch_set_coupling_role(bb3_coupling_role_t role, bb3_coupling_type_t type);
// the down programmer off on the follower in parallel (coupling.c), see
// dp_tick in channel.c for the other reason it is off
void ch_set_dp_coupling_off(bool off);

// A protection of the other module of a coupled pair tripped (CH_STATUS_..._TRIPPED
// bits): the same protection trips here.
void ch_trip(uint32_t status_bits);

// The status bits of the channel (BB3_QUES_..., BB3_OPER_...) for BB3+ are set
// with bb3_status_set_ques/_oper(CHANNEL_POWER, ...).
// Event of the channel for BB3+, e.g. "OCP tripped".
void ch_push_event(bb3_event_type_t type, const char *text);

// Returns 0 or the SCPI error, e.g. tripped protection (BB3 testOutputEnable
// without the trigger). For the module itself (the trigger, the calibration)
// and the field output_enable: the page's flow action
// channel_toggle_output handles the trigger before it sets the field, as BB3
// doChannelToggleOutput.
int ch_output_enable(bool enable);
// OUTPut[:STATe]: ch_output_enable, but while the trigger is INITIATED or
// EXECUTING a channel in a non-fixed trigger mode follows
// bb3_trigger_check_output_enable: enabling the output is refused, disabling
// it aborts the trigger first.
int ch_output_enable_command(bool enable);

void ch_set_ovp_state(bool state);
void ch_set_ovp_type(uint8_t type);
void ch_set_ovp_level(float level);
void ch_set_ovp_delay(float delay);
void ch_set_ocp_state(bool state);
void ch_set_ocp_delay(float delay);
void ch_set_opp_state(bool state);
void ch_set_opp_level(float level);
void ch_set_opp_delay(float delay);
void ch_set_otp_state(bool state);
void ch_set_otp_level(float level);
void ch_set_otp_delay(float delay);
bool ch_is_tripped(void);
// all the protections, also of the follower of a coupling
void ch_clear_protection(void);
// SYSTem:TEMPerature:PROTection:CLEar: ch_clear_protection if only the OTP
// has tripped, otherwise only the OTP of this module
void ch_clear_otp(void);
// max OVP level: U_MAX
float ch_get_u_max_ovp_level(void);

void ch_set_remote_sense(bool enable);
// Remote programming of the voltage or the current (CH_RESOURCE_...) on or off
// (nothing if the other one is on), returns 0 or the SCPI error: settings
// conflict if the other one is on or while calibrating, the fault while the
// channel is not ok (turning it on). A trigger run of the channel is aborted. Voltage: the
// voltage limit, the voltage and the OVP level to max, OVP on, the power limit
// to max. Current: the current range fixed (the low range if it is selected,
// else the high range), the current limit and the current to the max of the
// range, OCP off, the power limit to max, the voltage lowered to the power
// limit. While it is on, the programmed value follows its limit: the limit is
// the max of the input. Off: the programmed value to its min. *RST, a power
// fault and (of the voltage) a tripped OVP turn it off.
int ch_set_remote_programming(uint8_t resource, bool on);
// the value of the resource (CH_RESOURCE_...) is programmed remotely
bool ch_is_rprog(uint8_t resource);

// With remote programming of the current (only a fixed range) the current
// limit and the current go to the max of the range.
void ch_set_current_range_selection_mode(uint8_t mode);
// Used by the calibration procedure to select the range directly.
void ch_set_current_range(uint8_t range);

// The value of x on the line through (x1, y1) and (x2, y2)
float ch_remap(float x, float x1, float y1, float x2, float y2);

// Set value to the DAC value (calibrated), not clamped to the DAC range.
float ch_voltage_to_dac(float value);
float ch_current_to_dac(float value, uint8_t range);
// The DAC code of a DAC value, rounded and clamped to 0 .. CH_DAC_MAX (NAN
// gives 0). Also used by the DAC tick (dac_output.c).
uint16_t ch_dac_clamp(float dac);
// full scale of the DAC and of the ADC value of the current in a range
// (CH_CURRENT_RANGE_...)
float ch_i_dac_full_scale(uint8_t range);
float ch_i_mon_full_scale(uint8_t range);
// Writes the set values to the DAC (for the resources not driven by a
// transient mode) and the current range to the hardware; the leader of a
// coupling at the next sync pulse (ch_write_dacs then).
void ch_apply_dacs(void);
void ch_write_dacs(void);

bool ch_is_voltage_calibration_exists(void);
bool ch_is_current_calibration_exists(uint8_t range);
bool ch_is_calibration_exists(void);
void ch_set_calibration_enabled(bool enable);

// Raw ADC reading (see hw_get_mon_reading) of U (CH_RESOURCE_U) or I
// (CH_RESOURCE_I) to the calibrated value, as measured by the channel:
// value = offset + scale * raw for the reading seq (the current range in
// effect at it). The transform is the same up to *end_seq (the next current
// range change), if *has_end. The calibration is the line through its first
// and last point, as in measure() (cal_remap_adc).
bool ch_get_mon_transform(uint8_t resource, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end);

// "CV", "CC" or "UR"
const char *ch_get_mode_str(void);

// The ADS131A04 data rates (the ADS131_Sps values of the driver): fMOD / OSR
// for OSR 4096 .. 32, rounded down, slowest first.
#define CH_MON_F_MOD 4096000U
#define CH_MON_NUM_RATES 16
// the rate of the index (0 .. CH_MON_NUM_RATES - 1)
uint32_t ch_mon_rate(uint8_t index);
// readings per second of the rate (fMOD / OSR, not rounded), 0 if the ADC
// doesn't have the rate
double ch_mon_exact_rate(uint32_t rate);

////////////////////////////////////////////////////////////////////////////////
// Series and parallel coupling (coupling.c): the leader is the coupled channel,
// the follower gets its share through the coupling fields

void cpl_set_role(bb3_coupling_role_t role, bb3_coupling_type_t type);
bool cpl_is_leader(void);
bool cpl_is_follower(void);
// the coupled value per the module's own share: 2 on the leader (U in series,
// I in parallel), else 1
float cpl_u_factor(void);
float cpl_i_factor(void);
// the module's own share of a value of the coupled channel
float cpl_share_u(float value);
float cpl_share_i(float value);
// the share of the set values for the DACs: on the leader the value of the
// balancing while it runs
float cpl_set_share_u(float u_set);
float cpl_set_share_i(float i_set);
// the mon transform of the coupled channel on the leader: the own reading
// times the factor (the pair is balanced, the follower measures the same)
void cpl_mon_transform(uint8_t resource, float *offset, float *scale);
// remote sense is refused in series (the sense of the leader would see the
// top of the stack)
bool cpl_is_remote_sense_allowed(void);
// the measurement of the coupled channel from the module's own (the sum with
// the follower's on the leader)
float cpl_u_mon(float own);
float cpl_i_mon(float own);
// ch_apply_dacs: true if the DACs wait for the sync pulse (the leader)
bool cpl_defer_dacs(void);
// a protection tripped, the protections are cleared
void cpl_on_trip(void);
void cpl_on_clear_protection(void);
// a coupling field received from BB3+ (on_field_set), returns true to store it
bool cpl_on_coupling_field(uint16_t index, bb3_field_value_t *value);
// main loop
void cpl_tick(void);

////////////////////////////////////////////////////////////////////////////////
// Calibration data storage and procedure (cal.c)

// Loads the calibration from the EEPROM, returns the saved calibration
// enabled flag.
bool cal_init(void);
// mapping of the value to the DAC value and of the measured value (ADC)
float cal_remap_value(float value, const ch_cal_value_t *cal);
float cal_remap_adc(float value, const ch_cal_value_t *cal);

// Calibration procedure (BB3 CalibrationEditor) in progress
bool cal_is_active(void);
// Stops the calibration procedure, nothing if none is in progress
// (CALibration OFF, and the output is disabled: the procedure needs it on).
void cal_stop(void);

// SCPI CALibration commands, return 0 or the SCPI error. The levels and the
// values are float, as the points are stored (scpi.c converts the SCPI
// numbers).
int cal_set_mode(bool enable);
int cal_set_level(bool voltage, int32_t point, float level);
int cal_set_data(bool voltage, float data);
int cal_set_current_range(uint8_t range);

// Calibrated values (CH_CAL_VALUE_...) and their points by the level (the
// BB3+ calibration pages): CALibration:VALue and CALibration:POINt commands
int cal_select_value(int32_t type);
int cal_get_selected_value(void);
// NULL if there is no such value
const char *cal_get_value_name(int type);

// who measures the value: the user enters it, or the module measures it
#define CAL_SOURCE_USER 0
#define CAL_SOURCE_MODULE 1
// the channel mode needed to calibrate the value
#define CAL_MODE_ANY 0
#define CAL_MODE_CV 1
#define CAL_MODE_CC 2

typedef struct {
    const char *unit; // "V" or "A"
    float min; // of the level
    float max;
    float resolution;
    uint8_t max_points;
    uint8_t source; // CAL_SOURCE_...
    uint8_t mode; // CAL_MODE_...
} cal_value_info_t;

// false if there is no such value
bool cal_get_value_info(int type, cal_value_info_t *info);

int cal_set_point_level(float level);
float cal_get_point_level(void);
// the point at the level is added or replaced
int cal_set_point_data(float data);
int cal_delete_point(void);
// points of the value: while calibrating the edited ones, else the saved
// ones (none if the value is not calibrated), NULL if there is no such value
const ch_cal_value_t *cal_get_points(int type);
// the value measured by the module (not calibrated while calibrating)
float cal_get_measured_value(int type);
// of the saved calibration, seconds since 1970 (0 if unknown)
uint32_t cal_get_date(void);

int cal_set_remark(const char *remark, uint16_t length);
// editor remark while calibrating, else the saved one
const char *cal_get_remark(void);
int cal_save(void);
int cal_set_state(bool enable);
int cal_clear(void);

// DIAGnostic:CALibration? lines
void cal_diag_lines(diag_line_t line, void *ctx);

////////////////////////////////////////////////////////////////////////////////
// Transient modes (transient.c): STEP (trigger levels, ramps, output delay),
// LIST (steps streamed from BB3+) and the function generator, run by the BB3+
// trigger (the internal SCPI commands INITiate, *TRG, ABORt, TRIGger:STATe?,
// see "Trigger" in docs/module_protocol.md). The module runtime keeps the
// trigger state (bb3_trigger_... in bb3-module.h).

void tr_init(void);
void tr_reset(void);
void tr_tick(void);

// LIST:BUFFer commands, return 0 or the SCPI error
int tr_list_define(uint32_t num_steps, float max_i, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length);
int tr_list_data(uint32_t first_step, const uint8_t *data, uint32_t length);
void tr_list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free, bool *underrun);
void tr_list_get_capability(uint32_t *size, float *min_dwell, float *max_dwell);

// The output is disabled (e.g. protection), the transient execution stops.
void tr_on_output_disabled(void);
// The transient modes are running (trigger EXECUTING, not finished)
bool tr_is_running(void);
// a resource is in a non-fixed trigger mode
bool tr_is_armed_mode(void);

// SCPI, return 0 or the SCPI error
int tr_set_trigger_mode(uint8_t resource, bb3_trigger_mode_t mode);
int tr_set_waveform(uint8_t resource, bb3_waveform_shape_t waveform);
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
// (BB3+ module fields), applied if running
void tr_funcgen_changed(uint8_t resource);
// The current range selection can't be changed: a transient mode of the
// channel (step, list, function generator) is initiated or runs (SCPI error
// 308, the module page shows the range read-only)
bool tr_is_current_range_locked(void);
// Value (V or A) the DAC outputs now while the function generator runs, it is
// reported as the set value (as BB3 set it in the function generator tick),
// false if the function generator doesn't drive the resource
bool tr_get_funcgen_value(uint8_t resource, float *value);

////////////////////////////////////////////////////////////////////////////////
// Hardware, implemented in hw.c (STM32) and simulator/src/module.c

uint32_t hw_tick_ms(void);
// microseconds, wraps around, called at least every few seconds
uint32_t hw_tick_us(void);

// What the DACs output, executed by the DAC tick (dac_output.c, also in the
// simulator). The values are DAC codes.
// a fixed value (16-bit)
void hw_set_u_dac(uint16_t value);
void hw_set_i_dac(uint16_t value);
// the U code the DAC tick wrote last, i.e. what the DAC outputs now
uint16_t hw_get_u_dac(void);
// ramp from 0 to the value after the delay (s)
void hw_set_dac_ramp(uint8_t resource, float delay, float duration, uint16_t value);
// the I DAC outputs what it is set to now, not at the next DAC tick (dac.c,
// simulator/src/module.c)
void hw_write_i_dac_now(void);
// the waveforms start: the DAC ticks are counted from here
void hw_start_dac_waveforms(void);
// a waveform, amplitude and offset in DAC codes. The waveform doesn't restart,
// its value comes from the DAC ticks since hw_start_dac_waveforms().
void hw_set_dac_waveform(uint8_t resource, const bb3_waveform_params_t *params);
// the value of a waveform with these parameters (e.g. in V) at the current DAC
// tick, false if the DAC doesn't output a waveform now (e.g. inhibited)
bool hw_get_dac_waveform_value(uint8_t resource, const bb3_waveform_params_t *params, float *value);

void hw_set_output_enable(bool enable);
// the down programmer (SET_DP), channel.c decides when it is on
void hw_set_dp_enable(bool enable);
// the output LED is red instead of green while the module is coupled
void hw_set_coupled_led(bool coupled);

// ~DIB_FAULT, the line shared by all the slots: pulled low by this module
// (released with false), and a falling edge seen since the last call
void hw_set_dib_fault(bool pull_low);
bool hw_take_dib_fault_edge(void);
// the switch of the current range on (CURR_HI or CURR_LO), the other one off;
// both off while the output is off (the output is disconnected)
void hw_set_current_range(uint8_t range);
void hw_set_current_range_off(void);
void hw_set_ovp_enable(bool enable);
void hw_set_remote_sense(bool enable);
// the switch of the programmed value on (CH_RPROG_...), the other one off
void hw_set_remote_programming(uint8_t rprog);

// IOEXP inputs
bool hw_is_cc_active(void);
bool hw_is_cv_active(void);
bool hw_is_power_good(void);
bool hw_is_rsense_error(void);
// the HW OVP comparator fired since the last call (also a short pulse, which
// clears the output enable in the hardware)
bool hw_take_ovp_fault(void);

// the module test passed: the IOEXP answered at init (true in the simulator)
bool hw_is_test_ok(void);

// Average of the ADC readings taken since the last call, as a fraction of the
// full scale (-1 .. 1), returns false if there are no new readings.
bool hw_read_mon(float *u_mon, float *i_mon);

// ADC readings per second of hw_read_mon (one of the ch_mon_rate values):
// CH_MON_READING_RATE_DEFAULT from the start, the field sample streams switch
// to faster ones when they need them (streams.c).
#define CH_MON_READING_RATE_DEFAULT 1000U
uint32_t hw_mon_reading_rate(void);

// The begin and the end of a switch of the ADC rate. begin true: the capture
// is stopped, *reading is the number of the readings taken at the old rate,
// the readings from it on are at the new rate (the readings at the change are
// invalid, hw_get_mon_reading), call end after the runtime knows
// (bb3_streams_change_rate). begin false: no switch, the capture runs, end is
// not called.
bool hw_mon_rate_switch_begin(uint32_t rate, uint32_t *reading);
void hw_mon_rate_switch_end(void);

// Raw ADC readings of U_mon and I_mon, signed, of CH_MON_RAW_BITS bits at
// every rate, CH_MON_RAW_MAX is the full scale, numbered from 0 (wraps around), for the field sample streams
// (streams.c): the number of readings taken so far, the oldest reading still
// kept, the position of the sync pulse (the reading in progress and the part
// of it done, from the sync interrupt) and one reading, false if it is not
// taken yet or not kept any more.
#define CH_MON_RAW_BITS 24
#define CH_MON_RAW_MAX ((1 << (CH_MON_RAW_BITS - 1)) - 1)
uint32_t hw_mon_readings_taken(void);
uint32_t hw_mon_oldest_reading(void);
uint32_t hw_mon_sync_position(float *fraction);
bool hw_get_mon_reading(uint32_t reading, int32_t *u_raw, int32_t *i_raw);

// Channel temperature in C, returns false if it can't be read.
bool hw_read_temperature(float *temperature);

// The unique device ID of the MCU (96 bits), for the serial number
void hw_get_unique_id(uint32_t id[3]);

// The lines of the hardware for DIAGnostic:INFOrmation:ADC? (the ADC capture,
// after the set and measured values), CPU? (the CPU load and the loop
// counters) and REGS? (the chips on SPI3: the temperature sensor, the IOEXP)
void hw_diag_adc_lines(diag_line_t line, void *ctx);
void hw_diag_cpu_lines(diag_line_t line, void *ctx);
void hw_diag_regs_lines(diag_line_t line, void *ctx);

// EEPROM (M24C32, 4 KB), return false on error
#define HW_EEPROM_SIZE 4096
bool hw_eeprom_read(uint16_t address, void *data, uint16_t size);
bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size);

#endif // CHANNEL_H
