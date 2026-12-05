/*
 * EEZ BB3+ Demo Scope module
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

#include <stdbool.h>
#include <stdint.h>

#include <bb3-module.h>

#include "module_fields.h"
#include "module_scpi.h"
#include "scope_config.h"

// The input channels of the scope, BB3+ sees them as analog input channels
#define NUM_CHANNELS SCOPE_NUM_CHANNELS

// The project has the fields of 4 channels (the group ch); a 2-channel scope
// doesn't use the last two
#define PROJECT_CHANNELS MODULE_FIELD_CH_COUNT

// The points of a trace across the screen: Trace points of ch.trace in the
// project
#define TRACE_POINTS 601

// The divisions of the screen
#define HORIZONTAL_DIVISIONS 10
#define VERTICAL_DIVISIONS 8

// The ADC range: this many divisions above and below the middle of the screen
// (see hw.h)
#define ADC_DIVISIONS 5.0f

// The field trigger_source: a channel index, or this for the trigger input
// (the BB3+ trigger). The pages list the channels of the scope and then EXT.
#define TRIGGER_SOURCE_EXT NUM_CHANNELS

// At this timebase and slower, in RUN with the AUTO sweep, the scope rolls:
// the trace moves left as the samples come in, without a trigger
#define ROLL_TIMEBASE 0.1f

// The measurements of the pages: the group meas
#define NUM_MEASUREMENTS MODULE_FIELD_MEAS_COUNT

// The limits of the settings
#define VOLTS_PER_DIVISION_MIN 0.001f // at the input connector
#define VOLTS_PER_DIVISION_MAX 10.0f
#define TIMEBASE_MAX 50.0f
#define HOLDOFF_MAX 10.0f
#define AVERAGES_MIN 2
#define AVERAGES_MAX 1024

////////////////////////////////////////////////////////////////////////////////
// protocol.c: the runtime

bool protocol_init(void);

////////////////////////////////////////////////////////////////////////////////
// module.c: what main() does on a real board

bool module_init(void);
void module_tick(void);

////////////////////////////////////////////////////////////////////////////////
// settings.c: the settings, kept in the fields (module_fields). The set
// functions take a value from a page or a SCPI command, fit it to what the
// scope can do (e.g. 1-2-5 steps) and store it.

// *RST: the default settings
void settings_reset(void);

float settings_probe_ratio(uint8_t channel);
// volts per division and offset at the probe tip (what the user sets)
float settings_scale(uint8_t channel);
float settings_offset(uint8_t channel);

// the smallest timebase: 10 samples on the screen at the full rate
float settings_timebase_min(void);

// the nearest value of the 1-2-5 sequence
float settings_round_125(float value);
// the next value of the 1-2-5 sequence up (steps 1) or down (steps -1)
float settings_step_125(float value, int steps);

void settings_set_scale(uint8_t channel, float value);
void settings_set_offset(uint8_t channel, float value);
void settings_set_probe(uint8_t channel, int32_t probe);
void settings_set_timebase_scale(float value);
void settings_set_timebase_position(float value);
void settings_set_trigger_level(float value);
void settings_set_trigger_holdoff(float value);
void settings_set_average_count(int32_t value);
// fits the trigger level and the timebase position to the other settings
void settings_fit(void);
// The user changed a setting (a page or a SCPI command): the scope starts
// again with it, an autoscale in progress is cancelled
void settings_changed(void);

////////////////////////////////////////////////////////////////////////////////
// scope.c: acquisitions, the traces and the run state

void scope_init(void);
void scope_tick(void);

// A setting changed: a running scope starts a new acquisition, a stopped one
// shows the record it has with the new settings
void scope_on_settings_changed(void);

void scope_run(void);
void scope_stop(void);
void scope_single(void);
void scope_force_trigger(void);
// the averages and the roll start again
void scope_clear(void);

// The acquisition the settings give: the sample rate (samples per second of
// each channel) and the record length (samples on the screen)
double scope_get_sample_rate(void);
uint32_t scope_get_record_length(void);

// The samples of memory a channel has with the channels that are on
uint32_t scope_get_memory_per_channel(void);

// The last capture: a record that can be read (RAW waveform data)
typedef struct {
    bool valid;
    uint8_t channels;
    bool peak;
    uint32_t length;
    double sample_rate;
    // the time of the first sample, seconds from the trigger point
    double time_origin;
    // volts at the probe tip of a sample: units * volts_per_unit - offset
    float volts_per_unit[NUM_CHANNELS];
    float offset[NUM_CHANNELS];
} scope_record_t;

const scope_record_t *scope_get_record(void);

// The screen points of a channel (the trace before the conversion to
// divisions): the min and the max in volts of each point, NAN if none.
// False if the channel has no trace.
bool scope_get_screen_points(uint8_t channel, const float **min, const float **max);

// Reads count samples of the record of a channel (2 * count in peak mode)
void scope_read_record(uint8_t channel, uint32_t first, uint32_t count, int16_t *samples);

// The trigger of the BB3+ trigger (EXT)
void scope_trigger_init(void);

////////////////////////////////////////////////////////////////////////////////
// autoscale.c

void autoscale_start(void);
bool autoscale_is_running(void);
// a setting changed by the user stops it
void autoscale_cancel(void);
// from scope_tick: the autoscale takes its captures through the scope
void autoscale_tick(void);
// a capture of the autoscale is complete
void autoscale_on_capture(void);

////////////////////////////////////////////////////////////////////////////////
// measure.c: the measurements of the screen of a channel

typedef enum {
    MEASURE_VPP,
    MEASURE_VMAX,
    MEASURE_VMIN,
    MEASURE_VAVG,
    MEASURE_VRMS,
    MEASURE_VAMP,
    MEASURE_VTOP,
    MEASURE_VBASE,
    MEASURE_FREQUENCY,
    MEASURE_PERIOD,
    MEASURE_POSITIVE_WIDTH,
    MEASURE_NEGATIVE_WIDTH,
    MEASURE_POSITIVE_DUTY,
    MEASURE_RISE_TIME,
    MEASURE_FALL_TIME,
    NUM_MEASURE_ITEMS
} measure_item_t;

// The samples on the screen of each channel go through these, in order:
//   time_step  seconds from a sample to the next one
//   count      about how many samples will come
//   low, high  the volts the samples can have (the range of the ADC)
void measure_begin(uint8_t channel, double time_step, uint32_t count, float low, float high);
void measure_add(uint8_t channel, float volts);
void measure_end(uint8_t channel);

// The measurement of the last capture, false if it can't be measured (e.g.
// the frequency of a signal without two edges on the screen)
bool measure_get(uint8_t channel, measure_item_t item, float *value);

// The results of a channel stay until the end of the next capture that has it
// (measure_end). Clears them: a capture without the channel, a reset.
void measure_clear(uint8_t channel);

// The fields of the measurements of the pages (meas[i])
void measure_update_fields(void);

#endif // MODULE_H
