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

#ifndef CHANNEL_H
#define CHANNEL_H

////////////////////////////////////////////////////////////////////////////////
// Power channel core: set values, limits, current ranges, measurement,
// protections, calibration and the output enable sequence, as in BB3 DCP405
// (psu/channel.cpp and dib-dcp405/dib-dcp405.cpp in modular-psu-firmware).
//
// The core doesn't call the STM32 HAL: the hardware is reached only through
// the functions of hw.h. DCP405+ has one power channel.

#include <stdbool.h>
#include <stdint.h>

// the module runtime (bb3-module.h) and its options
#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// Parameters: the DCP405+ ratings and defaults (channel_params in channel.c), the
// source of truth

// The record has room for these points (the EEPROM layout), two are calibrated: the
// values are converted with the line through the first and the last point
// (cal_remap_value, cal_remap_adc and the transform of the field sample streams,
// channel_get_mon_transform).
#define CH_MAX_CALIBRATION_POINTS 20
#define CH_CALIBRATION_REMARK_MAX_LENGTH 32

typedef struct {
    float U_MIN, U_DEF, U_MAX;
    float U_MIN_STEP, U_DEF_STEP, U_MAX_STEP;

    float I_MIN, I_DEF, I_MAX;
    float I_MIN_STEP, I_DEF_STEP, I_MAX_STEP;

    float I_LOW_RANGE_MAX;

    float U_CAL_POINTS[2];
    float U_CAL_I_SET;

    float I_CAL_POINTS[2];
    float I_CAL_U_SET;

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
} channel_params_t;

extern const channel_params_t channel_params;

// The ratings of the channel as BB3+ sees it: channel_params, or those of the
// coupled channel on the leader of a series (U, P x 2) or parallel (I, P x 2)
// coupling (coupling.c). The range checks of the set values use them.
typedef struct {
    float U_MIN, U_DEF, U_MAX;
    float I_MIN, I_DEF, I_MAX;
    float PTOT;
    float OPP_MIN_LEVEL, OPP_DEFAULT_LEVEL;
} channel_rating_t;

const channel_rating_t *channel_rating(void);

// Full scale of the DAC (set) and of the ADC (mon) values, both with the
// 2.5 V reference, from the post-regulator. The GND offsets (channel_params)
// apply to both.
// U: 2.5 V * 124K / 7.5K, U_mon measured 41.37 V.
#define CH_U_DAC_FULL_SCALE 41.333f
#define CH_U_MON_FULL_SCALE 41.333f
// I: of the high range, see channel_i_dac_full_scale and
// channel_i_mon_full_scale. A calibration is valid only with the scales it was
// made with.
#if BB3_MODULE_REVISION >= 0x0405
// r4B5: 2.5 V / (0R010 * 39K / 820R), the DAC goes to the current amplifier
// without a divider
#define CH_I_DAC_FULL_SCALE 5.256f
#define CH_I_MON_FULL_SCALE 5.256f
#define CH_I_GND_OFFSET 0.1131f
#else
// I_mon: 2.5 V / (0R010 * 36K / 750R), measured 5.204 A
#define CH_I_DAC_FULL_SCALE 5.0f
#define CH_I_MON_FULL_SCALE 5.208f
#define CH_I_GND_OFFSET 0.1042f
#endif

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

// SCPI errors of the core and the commands: the codes of bb3-module.h are used
// as BB3_SCPI_ERROR_..., these are the other BB3 codes the DCP405+ returns
// (src/bb3/scpi/scpi_user_config.h of BB3+)
#define CH_ERROR_CAL_VALUE_OUT_OF_RANGE 107
#define CH_ERROR_CAL_OUTPUT_DISABLED 108
#define CH_ERROR_VOLTAGE_LIMIT_EXCEEDED 151
#define CH_ERROR_CURRENT_LIMIT_EXCEEDED 152
#define CH_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED 202
// the errors of CH1; BB3+ adds the channel as "(@101)" to the error text
#define CH_ERROR_CH1_FAULT_DETECTED -260
#define CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED 510

// CH_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED: the output can't be enabled, and
// the trigger can't be initiated, while the output is off and more than this
// voltage is measured on it (BB3 ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF)
#define CH_EXTERNAL_VOLTAGE_MAX 40.0f

// resources of the trigger modes and the function generator
#define CH_RESOURCE_U 0
#define CH_RESOURCE_I 1

// Remote programming (channel_state.rprog): the set voltage (AUX_USET_SW) or the set
// current (AUX_ISET_SW) comes from the RProg input on the front panel, 0 to
// 2.5 V for 0 to the full scale. The two share the input, so only one of them
// can be on. The hardware gives the control loop the lower of the DAC value
// and the input, so the DAC of the programmed value is set to its full scale.
// The LED of the switch is on only while the DAC value is above the input.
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
} channel_cal_point_t;

typedef struct {
    uint8_t num_points; // 0 or 1 - not calibrated
    channel_cal_point_t points[CH_MAX_CALIBRATION_POINTS];
} channel_cal_value_t;

#define CH_CAL_VALUE_U 0
#define CH_CAL_VALUE_I_HIGH 1
#define CH_CAL_VALUE_I_LOW 2
#define CH_NUM_CAL_VALUES 3

typedef struct {
    channel_cal_value_t values[CH_NUM_CAL_VALUES];
    uint32_t date; // seconds since 1970, BB3+ local time
    char remark[CH_CALIBRATION_REMARK_MAX_LENGTH + 1];
} channel_cal_conf_t;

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
} channel_protection_t;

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
} channel_mon_t;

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

    channel_protection_t ovp;
    uint8_t ovp_type; // CH_OVP_TYPE_...
    channel_protection_t ocp;
    channel_protection_t opp;
    channel_protection_t otp;

    bool output_enabled;
    bool rsense_enabled;
    uint8_t rprog; // CH_RPROG_...

    uint8_t current_range_selection_mode; // CH_CURRENT_RANGE_SELECTION_...
    uint8_t current_range; // CH_CURRENT_RANGE_..., in use

    bool cal_enabled;
    channel_cal_conf_t cal_conf;

    // transient modes (trigger.c), [CH_RESOURCE_U], [CH_RESOURCE_I]
    bb3_trigger_mode_t trigger_mode[2];
    float trigger_level[2];
    float ramp_duration[2];
    float output_delay;
    bool trigger_output_state;
    bb3_list_stop_t list_stop;
    bb3_waveform_params_t funcgen[2]; // function generator, by CH_RESOURCE_...

    // status
    bool cv_mode;
    bool cc_mode;
    bool rpol;     // remote sense reverse polarity
    bool power_ok; // PWRGOOD of the bias supply, with the isolated side set up
    bool test_ok;  // module test (hw_is_test_ok)

    channel_mon_t u_mon;
    channel_mon_t i_mon;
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
    // remote programming with the output off: the DAC of the programmed value
    // is at the set value, not at the off value (rprog_dac_tick)
    bool rprog_dac_held;
    // STEP: the U DAC is at 0 or ramps to the trigger level, then the output
    // settles from step_ramp_end_us (HW OVP waits for it)
    bool step_ramp_running;
    bool step_ramp_settling;
    uint32_t step_ramp_end_us;
    // FUNCgen: the U DAC outputs a waveform. HW OVP waits (waveform_hold) until the DAC tick
    // waveform_hold_end, the ticks before waveform_next_tick are checked (the last code is
    // waveform_last_code), see is_waveform_hold.
    bool waveform_running;
    bool waveform_hold;
    uint32_t waveform_hold_end;
    uint32_t waveform_next_tick;
    uint16_t waveform_last_code;
    // two modules in parallel: HW OVP waits (pair_rise_hold) for a rise of the output, the last
    // time it was ahead is pair_rise_us (hw_tick_us), see coupling_is_u_rise_ahead
    bool pair_rise_hold;
    uint32_t pair_rise_us;
    bool hw_ovp_active;
    // hw_tick_us() when HW OVP was activated
    uint32_t hw_ovp_active_us;
    bool falling_edge;
    uint32_t falling_edge_timeout_ms;
    float falling_edge_prev_u_mon;
} channel_t;

extern channel_t channel_state;

////////////////////////////////////////////////////////////////////////////////
// Core API. The channel_set_... setters don't check the values (the SCPI handlers
// and on_field_set in protocol.c check them, with BB3 errors), they apply them
// to the hardware. Values are rounded to the resolution (except while
// calibrating). The cal_... and tr_... functions below check the values and
// the state themselves and return the SCPI error.

void channel_init(void);

// BB3 *RST: output off, values to min, protections to the defaults, remote
// sense/programming off, current range selection BEST, calibration enabled if
// it exists.
void channel_reset(void);

// Called from the main loop, handles the measurement, protections, CC/CV and
// the automatic current range.
void channel_tick(void);

bool channel_is_ok(void);

float channel_get_voltage_resolution(void);
float channel_get_current_resolution(float value);
float channel_get_current_resolution_of_range(void);
float channel_round_voltage(float value);
float channel_round_current(float value);
float channel_round_power(float value);

void channel_set_voltage(float value);
void channel_set_current(float value);
void channel_set_voltage_step(float step);
void channel_set_current_step(float step);
void channel_set_voltage_limit(float limit);
void channel_set_current_limit(float limit);
void channel_set_power_limit(float limit);
float channel_get_max_current_limit(void);

bool channel_is_voltage_limit_exceeded(float u);
bool channel_is_current_limit_exceeded(float i);
bool channel_is_power_limit_exceeded(float u, float i);

// BB3_RECORD_TAG_INHIBIT
void channel_set_inhibited(bool inhibited);
// BB3_RECORD_TAG_ALL_OUTPUTS_OFF
void channel_all_outputs_off(void);
// BB3_RECORD_TAG_COUPLING: the output off, the coupled LED (the output LED red
// instead of green) for a role other than NONE, the leader or the follower
// of a series or parallel coupling (coupling.c)
void channel_set_coupling_role(bb3_coupling_role_t role, bb3_coupling_type_t type);
// the down programmer off on the follower in parallel (coupling.c), see
// dp_tick in channel.c for the other reason it is off
void channel_set_dp_coupling_off(bool off);

// A protection of the other module of a coupled pair tripped (the ..._TRIPPED
// bits of the status field, MODULE_ENUM_CHANNEL_STATUS_... in module_fields.h):
// the same protection trips here.
void channel_trip(uint32_t status_bits);

// The status bits of the channel (BB3_QUES_..., BB3_OPER_...) for BB3+ are set
// with bb3_status_set_ques/_oper(CHANNEL_POWER, ...).
// Event of the channel for BB3+, e.g. "OCP tripped".
void channel_push_event(bb3_event_type_t type, const char *text);

// Returns 0 or the SCPI error, e.g. tripped protection (BB3 testOutputEnable
// without the trigger). For the module itself (the trigger, the calibration)
// and the field output_enable: the page's flow action
// channel_toggle_output handles the trigger before it sets the field, as BB3
// doChannelToggleOutput.
bb3_scpi_error_t channel_output_enable(bool enable);
// OUTPut[:STATe]: channel_output_enable, but while the trigger is INITIATED or
// EXECUTING a channel in a non-fixed trigger mode follows
// bb3_trigger_check_output_enable: enabling the output is refused, disabling
// it aborts the trigger first.
bb3_scpi_error_t channel_output_enable_command(bool enable);

void channel_set_ovp_state(bool state);
void channel_set_ovp_type(uint8_t type);
void channel_set_ovp_level(float level);
void channel_set_ovp_delay(float delay);
void channel_set_ocp_state(bool state);
void channel_set_ocp_delay(float delay);
void channel_set_opp_state(bool state);
void channel_set_opp_level(float level);
void channel_set_opp_delay(float delay);
void channel_set_otp_state(bool state);
void channel_set_otp_level(float level);
void channel_set_otp_delay(float delay);
bool channel_is_tripped(void);
// all the protections, also of the follower of a coupling
void channel_clear_protection(void);
// SYSTem:TEMPerature:PROTection:CLEar: channel_clear_protection if only the OTP
// has tripped, otherwise only the OTP of this module
void channel_clear_otp(void);
// max OVP level: U_MAX
float channel_get_u_max_ovp_level(void);

void channel_set_remote_sense(bool enable);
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
bb3_scpi_error_t channel_set_remote_programming(uint8_t resource, bool on);
// the value of the resource (CH_RESOURCE_...) is programmed remotely
bool channel_is_rprog(uint8_t resource);

// With remote programming of the current (only a fixed range) the current
// limit and the current go to the max of the range.
void channel_set_current_range_selection_mode(uint8_t mode);
// Used by the calibration procedure to select the range directly.
void channel_set_current_range(uint8_t range);

// The value of x on the line through (x1, y1) and (x2, y2)
float channel_remap(float x, float x1, float y1, float x2, float y2);

// Set value to the DAC value (calibrated), not clamped to the DAC range.
float channel_voltage_to_dac(float value);
float channel_current_to_dac(float value, uint8_t range);
// The DAC code of a DAC value, rounded and clamped to 0 .. CH_DAC_MAX (NAN
// gives 0). Also used by the DAC tick (dac_output.c).
uint16_t channel_dac_clamp(float dac);
// full scale of the DAC and of the ADC value of the current in a range
// (CH_CURRENT_RANGE_...)
float channel_i_dac_full_scale(uint8_t range);
float channel_i_mon_full_scale(uint8_t range);
// Writes the set values to the DAC (for the resources not driven by a
// transient mode) and the current range to the hardware; the leader of a
// coupling at the next sync pulse (channel_write_dacs then).
void channel_apply_dacs(void);
// The U ramp of a STEP (trigger.c): start sets the U DAC to 0, where it stays until
// hw_set_dac_ramp. end is called when the ramp is done or stopped.
void channel_start_step_ramp(void);
void channel_end_step_ramp(void);
// The U DAC gets a waveform (trigger.c): start is called before it is set, also when its
// parameters change while it runs, end before the DAC gets the set value again.
void channel_start_waveform(void);
void channel_end_waveform(void);
void channel_write_dacs(void);
// the U DAC is below the set voltage, e.g. it waits for the sync pulse
bool channel_is_u_dac_below_set(void);

bool channel_is_voltage_calibration_exists(void);
bool channel_is_current_calibration_exists(uint8_t range);
bool channel_is_calibration_exists(void);
void channel_set_calibration_enabled(bool enable);

// Raw ADC reading (see hw_get_mon_reading) of U (CH_RESOURCE_U) or I
// (CH_RESOURCE_I) to the calibrated value, as measured by the channel:
// value = offset + scale * raw for the reading seq (the current range in
// effect at it). The transform is the same up to *end_seq (the next current
// range change), if *has_end. The calibration is the line through its first
// and last point, as in measure() (cal_remap_adc).
bool channel_get_mon_transform(uint8_t resource, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end);

// "CV", "CC" or "UR"
const char *channel_get_mode_str(void);

// The ADS131A04 data rates (the ADS131_Sps values of the driver): fMOD / OSR
// for OSR 4096 .. 32, rounded down, slowest first.
#define CH_MON_F_MOD 4096000U
#define CH_MON_NUM_RATES 16
// the rate of the index (0 .. CH_MON_NUM_RATES - 1)
uint32_t channel_mon_rate(uint8_t index);
// readings per second of the rate (fMOD / OSR, not rounded), 0 if the ADC
// doesn't have the rate
double channel_mon_exact_rate(uint32_t rate);

////////////////////////////////////////////////////////////////////////////////
// Series and parallel coupling (coupling.c): the leader is the coupled channel,
// the follower gets its share through the coupling fields

void coupling_set_role(bb3_coupling_role_t role, bb3_coupling_type_t type);
bool coupling_is_leader(void);
bool coupling_is_follower(void);
// the outputs of the pair are in parallel
bool coupling_is_parallel(void);
// the coupled value per the module's own share: 2 on the leader (U in series,
// I in parallel), else 1
float coupling_u_factor(void);
float coupling_i_factor(void);
// the module's own share of a value of the coupled channel
float coupling_share_u(float value);
float coupling_share_i(float value);
// the share of the set values for the DACs: on the leader the value of the
// balancing while it runs
float coupling_set_share_u(float u_set);
float coupling_set_share_i(float i_set);
// the mon transform of the coupled channel on the leader: the own reading
// times the factor (the pair is balanced, the follower measures the same)
void coupling_mon_transform(uint8_t resource, float *offset, float *scale);
// remote sense is refused in series (the sense of the leader would see the
// top of the stack)
bool coupling_is_remote_sense_allowed(void);
// the measurement of the coupled channel from the module's own (the sum with
// the follower's on the leader)
float coupling_u_mon(float own);
float coupling_i_mon(float own);
// channel_apply_dacs: true if the DACs wait for the sync pulse (the leader)
bool coupling_defer_dacs(void);
// trigger_funcgen_changed: true if the change of the waveform waits for the sync pulse (both
// modules of a pair)
bool coupling_defer_waveform(uint8_t resource);
// In parallel one module of the pair lifts the output before the other one has set its DAC.
// True in both from before the output can rise until the module sets its own DAC.
bool coupling_is_u_rise_ahead(void);
// a protection tripped, the protections are cleared
void coupling_on_trip(void);
void coupling_on_clear_protection(void);
// a coupling field received from BB3+ (on_field_set), returns true to store it
bool coupling_on_field(uint16_t index, bb3_field_value_t *value);
// main loop
void coupling_tick(void);

////////////////////////////////////////////////////////////////////////////////
// Calibration data storage and procedure (cal.c)

// Loads the calibration from the EEPROM, returns the saved calibration
// enabled flag.
bool cal_init(void);
// mapping of the value to the DAC value and of the measured value (ADC)
float cal_remap_value(float value, const channel_cal_value_t *cal);
float cal_remap_adc(float value, const channel_cal_value_t *cal);

// Calibration in progress
bool cal_is_active(void);
// Stops the calibration, nothing if none is in progress (CALibration OFF, *RST). The
// points not saved are lost.
void cal_stop(void);
// The output is disabled (channel.c), also by a protection or a fault: no value is
// calibrated. The points set so far stay.
void cal_on_output_disabled(void);

// SCPI CALibration commands, see scpi.c. The functions that return bb3_scpi_error_t
// return 0 or the SCPI error. value is one of CH_CAL_VALUE_.... The levels and the
// values are float, as the points are stored (scpi.c converts the SCPI numbers).

// "Current 0 - 5 A"
const char *cal_get_value_name(uint8_t value);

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
    uint8_t source; // CAL_SOURCE_...
    uint8_t mode; // CAL_MODE_...
} cal_value_info_t;

void cal_get_value_info(uint8_t value, cal_value_info_t *info);

typedef enum {
    CAL_VALUE_STATE_NOT_CALIBRATED,
    CAL_VALUE_STATE_CALIBRATED,
    // CALibration:STATe OFF
    CAL_VALUE_STATE_NOT_USED,
    // new points, not saved yet
    CAL_VALUE_STATE_NEW,
} cal_value_state_t;

cal_value_state_t cal_get_value_state(uint8_t value);

bb3_scpi_error_t cal_set_mode(bool enable);

#define CAL_VALUE_NONE -1

// The value to calibrate, the output is on. CAL_VALUE_NONE to end with the selected
// one, the output is off.
bb3_scpi_error_t cal_select_value(int32_t value);
int32_t cal_get_selected_value(void);

// The points of the selected value: point 1 or 2.
bb3_scpi_error_t cal_set_point_level(int32_t point, float level);
// NAN if no value is selected
float cal_get_point_level(void);
bb3_scpi_error_t cal_set_point_data(float data);
// the new points of a value, also of one that is not selected
bb3_scpi_error_t cal_delete_points(uint8_t value);

// The points of the value, NAN for a value not set yet: the new ones, else the saved
// ones, else the default ones while calibrating. Returns the number of points (0 or
// 2).
int cal_get_points(uint8_t value, float levels[2], float values[2]);
// the selected value measured by the module, not calibrated, NAN if none is selected
float cal_get_measured_value(void);

bb3_scpi_error_t cal_set_remark(const char *remark, uint16_t length);
bb3_scpi_error_t cal_save(void);

// The saved calibration: the remark (the new one while calibrating, "" if not set), the
// date in seconds since 1970 (0 if unknown), the calibration is used
// (CALibration:STATe?). They are of all the values.
const char *cal_get_remark(void);
uint32_t cal_get_date(void);
bool cal_get_state(void);
bb3_scpi_error_t cal_set_state(bool enable);
bb3_scpi_error_t cal_clear(void);

// DIAGnostic:CALibration? lines
void cal_diag_lines(diag_line_t line, void *ctx);

////////////////////////////////////////////////////////////////////////////////
// Transient modes (trigger.c): STEP (trigger levels, ramps, output delay),
// LIST (steps streamed from BB3+) and the function generator, run by the BB3+
// trigger (the internal SCPI commands INITiate, *TRG, ABORt, TRIGger:STATe?,
// see "Trigger" in docs/module_protocol.md). The module runtime keeps the
// trigger state (bb3_trigger_... in bb3-module.h).

void trigger_init(void);
void trigger_reset(void);
void trigger_tick(void);

// LIST:BUFFer commands, return 0 or the SCPI error
bb3_scpi_error_t trigger_list_define(uint32_t num_steps, float max_i, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length);
bb3_scpi_error_t trigger_list_data(uint32_t first_step, const uint8_t *data, uint32_t length);
void trigger_list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free, bool *underrun);
void trigger_list_get_capability(uint32_t *size, float *min_dwell, float *max_dwell);

// The output is disabled (e.g. protection), the transient execution stops.
void trigger_on_output_disabled(void);
// The transient modes are running (trigger EXECUTING, not finished)
bool trigger_is_running(void);
// a resource is in a non-fixed trigger mode
bool trigger_is_armed_mode(void);

// SCPI, return 0 or the SCPI error
bb3_scpi_error_t trigger_set_mode(uint8_t resource, bb3_trigger_mode_t mode);
bb3_scpi_error_t trigger_set_waveform(uint8_t resource, bb3_waveform_shape_t waveform);
// max. function generator frequency (Hz)
float trigger_get_frequency_max(void);
bb3_scpi_error_t trigger_set_frequency(uint8_t resource, float frequency);
bb3_scpi_error_t trigger_set_phase_shift(uint8_t resource, float phase_shift);
bb3_scpi_error_t trigger_set_amplitude(uint8_t resource, float amplitude);
bb3_scpi_error_t trigger_set_offset(uint8_t resource, float offset);
bb3_scpi_error_t trigger_set_duty(uint8_t resource, float duty);
// MIN, MAX and DEF of a function generator parameter (TR_FUNCGEN_...)
#define TR_FUNCGEN_FREQUENCY 0
#define TR_FUNCGEN_PHASE_SHIFT 1
#define TR_FUNCGEN_AMPLITUDE 2
#define TR_FUNCGEN_OFFSET 3
#define TR_FUNCGEN_DUTY 4
void trigger_get_funcgen_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def);
// the function generator parameters of the resource were changed directly
// (BB3+ module fields), applied if running
void trigger_funcgen_changed(uint8_t resource);
// the change that waited for the sync pulse (coupling_defer_waveform)
void trigger_apply_waveform(uint8_t resource);
// a list runs and its step ends in less than this time
bool trigger_is_list_step_end(uint32_t within_us);
// The current range selection can't be changed: a transient mode of the
// channel (step, list, function generator) is initiated or runs (SCPI error
// 308, the module page shows the range read-only)
bool trigger_is_current_range_locked(void);
// Value (V or A) the DAC outputs now while the function generator runs, it is
// reported as the set value (as BB3 set it in the function generator tick),
// false if the function generator doesn't drive the resource
bool trigger_get_funcgen_value(uint8_t resource, float *value);

#endif // CHANNEL_H
