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

#ifndef MODULE_H
#define MODULE_H

// The main header of the Demo PSU.

#include <bb3-module.h>
#include "module_fields.h"
#include "module_scpi.h"

// The module channels, in the order of the response of SYSTem:CHANnel:CATalog?
#define CHANNEL_POWER 0
#define CHANNEL_DIN 1
#define DEMO_NUM_CHANNELS 2

// Sampled fields streamed to BB3+ (u.mon, i.mon, din in streams.c)
#define DEMO_NUM_STREAMS 3

// What the power channel can do. The ranges of the fields in the project are
// the same.
#define U_MAX 40.0f
#define U_DEF 5.0f
#define I_MAX 5.0f
#define I_DEF 1.0f
#define P_MAX 100.0f
#define LOAD_MIN 1.0f
#define LOAD_MAX 1000.0f
#define LOAD_DEF 10.0f

////////////////////////////////////////////////////////////////////////////////
// channel.c: the power channel

typedef struct {
    float u_set;
    float i_set;

    bool output_enabled;
    bool inhibited;

    bool ovp_enabled;
    float ovp_level;
    bool ovp_tripped;

    bool ocp_enabled;
    bool ocp_tripped;
} channel_t;

extern channel_t channel_state;

void channel_init(void);
void channel_reset(void);
void channel_tick(void);

// The highest values the power limit allows with the other set value
float channel_get_max_voltage(void);
float channel_get_max_current(void);

// The new value wins, and the other one gives way (the power limit). The OVP
// level is at least the set voltage, as in the DCP405+.
void channel_set_voltage(float voltage);
void channel_set_current(float current);
void channel_set_ovp_level(float level);

bool channel_is_tripped(void);
void channel_clear_protection(void);

// Returns 0, or the error why the output can't turn on (a tripped protection)
bb3_scpi_error_t channel_output_enable(bool enable);

// OUTPut[:STATe] has "Apply on sync": the output changes at the sync pulse
void channel_output_enable_on_sync(bool enable);
bool channel_is_output_enabled(void);

void channel_set_inhibited(bool inhibited);
void channel_all_outputs_off(void);
// BB3_RECORD_TAG_COUPLING: the coupling role changed, the output off (the demo
// has no coupled LED)
void channel_set_coupling_role(bb3_coupling_role_t role, bb3_coupling_type_t type);

// Parallel coupling (the demo supports it as the example of the coupling
// fields): the leader is the channel, the follower is driven by it.
bool channel_is_follower(void);
// the current of the module's own power stage: half of the set current on the
// leader
float channel_get_i_set_share(void);
// the measured current of the channel: the sum of both on the leader
float channel_get_i_mon(float own);
// a coupling field received from the leader (the follower applies it at the
// pulse)
void channel_on_coupling_field(void);

////////////////////////////////////////////////////////////////////////////////
// trigger.c: the trigger, ramps, lists and the function generator

#define RAMP_DURATION_MIN 0.001f
#define RAMP_DURATION_MAX 10.0f
#define RAMP_DURATION_DEF 0.01f
#define OUTPUT_DELAY_MAX 10.0f

#define FUNCGEN_FREQUENCY_MIN 0.01f
#define FUNCGEN_FREQUENCY_MAX 1000.0f
#define FUNCGEN_FREQUENCY_DEF 10.0f
#define FUNCGEN_DUTY_DEF 25.0f

#define LIST_BUFFER_STEPS 16
#define LIST_DWELL_MIN 0.0001f
#define LIST_DWELL_MAX 65535.0f

typedef struct {
    // VOLTage:MODE and CURRent:MODE. INITiate refuses different modes when
    // one of them isn't fixed (BB3_SCPI_ERROR_INCOMPATIBLE_TRANSIENT_MODES),
    // so a run has one mode, trigger_get_mode().
    bb3_trigger_mode_t u_mode;
    bb3_trigger_mode_t i_mode;

    // step mode
    float u_level;
    float i_level;
    float u_ramp;
    float i_ramp;
    float output_delay;

    bool output_state;   // the output state after the trigger
    bb3_list_stop_t list_stop;

    // function generator, the voltage
    bb3_waveform_params_t funcgen;
} trigger_settings_t;

extern trigger_settings_t trigger_settings;

// The runtime keeps the trigger state (bb3_trigger_...), trigger.c runs the
// outputs. The set values and the trigger mode can't change while
// bb3_trigger_is_locked().
void trigger_init(void);
void trigger_reset(void);
void trigger_tick(void);

// The hardware calls this READINGS_PER_SECOND times per second
void output_tick(void);

void trigger_on_output_disabled(void);

// The mode of the run: the voltage mode, or the current mode if the voltage
// is fixed. Also the value of the field trigger_mode, which sets both.
bb3_trigger_mode_t trigger_get_mode(void);
// a resource isn't in the fixed mode: the channel takes part in the run
bool trigger_is_armed_mode(void);

// New function generator parameters, returns 0 or a SCPI error
bb3_scpi_error_t trigger_set_funcgen(const bb3_waveform_params_t *params);

// LIST:BUFFer:DEFine and :DATA return 0 or a SCPI error
bb3_scpi_error_t trigger_list_define(uint32_t steps, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length);
bb3_scpi_error_t trigger_list_data(uint32_t first_step, const uint8_t *data, uint32_t length);
void trigger_list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free_steps, bool *underrun);

////////////////////////////////////////////////////////////////////////////////
// streams.c: the sample streams

void streams_init(void);
void streams_tick(void);

// The hardware calls this with each reading of the ADC, with the pin states
// at the reading
void streams_on_reading(int32_t u_raw, int32_t i_raw, uint8_t din);

////////////////////////////////////////////////////////////////////////////////
// protocol.c: the runtime

// The runtime (bb3_init), the sample streams and the trigger, before the link
// is used. Returns false if the runtime refused its configuration.
bool protocol_init(void);

////////////////////////////////////////////////////////////////////////////////
// module.c: what main() does on a real board

// module_init returns false if the runtime refused its configuration
// (bb3_init): a firmware stops in its error handler then.
bool module_init(void);
void module_tick(void);

////////////////////////////////////////////////////////////////////////////////
// hw_sim.c: a setting of the simulation

extern float sim_ambient_temperature;

#endif // MODULE_H
