#ifndef MODULE_H
#define MODULE_H

// The main header of the Demo PSU. The order of the includes matters, see
// "Step 5" in docs/module_firmware.md.

#define BB3_FS_MAX_STREAMS 4      // the sampled fields, see streams.c
#define BB3_STATUS_NUM_CHANNELS 2 // the module channels, see below

#include "module_fields.h"
#include "module_scpi.h"
#include <bb3-module.h>

#include "hardware.h"

// The module channels, in the order of the response of SYSTem:CHANnel:CATalog?
#define CHANNEL_POWER 0
#define CHANNEL_DIN 1

// What the power channel can do. The ranges of the fields in the project are
// the same.
#define U_MAX 40.0f
#define U_DEF 5.0f
#define I_MAX 5.0f
#define I_DEF 1.0f
#define P_MAX 100.0f
#define OVP_LEVEL_MAX 42.0f
#define LOAD_MIN 1.0f
#define LOAD_MAX 1000.0f
#define LOAD_DEF 10.0f

// Errors BB3+ knows by their number, besides the MODULE_SCPI_ERROR_... ones
#define ERROR_POWER_LIMIT_EXCEEDED 150
#define ERROR_CLEAR_PROTECTION_FIRST 201
#define ERROR_TRIGGER_ACTIVE 308
#define ERROR_INIT_IGNORED -213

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

extern channel_t ch;

void ch_init(void);
void ch_reset(void);
void ch_tick(void);

// The highest values the power limit allows with the other set value
float ch_get_max_voltage(void);
float ch_get_max_current(void);

// For the fields: the new value wins, and the other one gives way
void ch_set_voltage(float voltage);
void ch_set_current(float current);

bool ch_is_tripped(void);
void ch_clear_protection(void);

// Returns false if the output can't turn on (a tripped protection)
bool ch_output_enable(bool enable);

// OUTPut[:STATe] has "Apply on sync": the output changes at the sync pulse
void ch_output_enable_on_sync(bool enable);
bool ch_is_output_enabled(void);
void ch_on_sync_field(void);
void ch_on_sync_pulse(void);

void ch_set_inhibited(bool inhibited);
void ch_all_outputs_off(void);

////////////////////////////////////////////////////////////////////////////////
// trigger.c: the trigger, ramps, lists and the function generator

// The values of the TriggerMode enum in the SCPI section of the project
#define TRIGGER_MODE_FIXED 0
#define TRIGGER_MODE_LIST 1
#define TRIGGER_MODE_STEP 2
#define TRIGGER_MODE_FUNCGEN 3

// The values of the ListStop enum in the SCPI section of the project
#define LIST_STOP_OUTPUT_OFF 0
#define LIST_STOP_FIRST_STEP 1
#define LIST_STOP_LAST_STEP 2
#define LIST_STOP_STANDBY 3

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
    // This channel has one trigger mode. BB3+ sets VOLTage:MODE and
    // CURRent:MODE, and here both change it.
    uint8_t mode; // TRIGGER_MODE_...

    // step mode
    float u_level;
    float i_level;
    float u_ramp;
    float i_ramp;
    float output_delay;

    bool output_state;   // the output state after the trigger
    uint8_t list_stop;   // LIST_STOP_...

    // function generator
    uint8_t waveform;    // BB3_WAVEFORM_...
    float frequency;
    float phase_shift;
    float amplitude;
    float offset;
    float duty;
} trigger_settings_t;

extern trigger_settings_t trg;

void trigger_reset(void);
void trigger_tick(void);

// The hardware calls this READINGS_PER_SECOND times per second
void output_tick(void);

uint8_t trigger_get_state(void);

// The set values and the trigger mode can't change while a run is pending
bool trigger_is_locked(void);

// INITiate, *TRG and ABORt. trigger_initiate() returns 0 or a SCPI error.
int trigger_initiate(void);
void trigger_start_on_sync(void);
void trigger_abort(void);

void trigger_on_sync_field(void);
void trigger_on_sync_pulse(void);
void trigger_on_output_disabled(void);

// The function generator, the last two return 0 or a SCPI error
void trigger_set_waveform(uint8_t waveform);
int trigger_set_amplitude(float amplitude);
int trigger_set_offset(float offset);

// LIST:BUFFer:DEFine and :DATA return 0 or a SCPI error
int list_define(uint32_t steps, float first_u, float first_i, float last_u, float last_i, uint32_t cyclic_length);
int list_data(uint32_t first_step, const uint8_t *data, uint32_t length);
void list_get_state(uint32_t *step, uint32_t *next_step, uint32_t *free_steps, bool *underrun);

////////////////////////////////////////////////////////////////////////////////
// streams.c: the sample streams

void streams_init(void);
void streams_tick(void);

////////////////////////////////////////////////////////////////////////////////
// protocol.c: what main() does on a real board

extern bb3_link_t module_link;

void module_init(void);
void module_tick(void);

////////////////////////////////////////////////////////////////////////////////
// hardware_sim.c: a setting of the simulation

extern float sim_ambient_temperature;

#endif // MODULE_H
