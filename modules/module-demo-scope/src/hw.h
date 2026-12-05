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

#ifndef HW_H
#define HW_H

#include <stdbool.h>
#include <stdint.h>

#include "scope_config.h"

// The hardware of the scope, as the MCU firmware sees it. On a real board two
// chips are behind these functions:
//
//   - the analog front end (AFE) of each channel: the input attenuator and
//     amplifier (the volts per division), the offset DAC, the AC coupling
//     capacitor, the bandwidth limit filter, and the ADC;
//   - an FPGA: it takes every sample of the ADCs, decimates them to the
//     sample rate of the acquisition, writes them to the sample memory,
//     watches the trigger source for the trigger condition and stops the
//     recording when the record is full.
//
// The MCU sets them up, waits for a record and reads it. simulator/hw_sim.c
// simulates both chips; it is the file a real board replaces.

// The ADC range is 10 divisions, -5 to +5 around the middle of the screen,
// a bit more than the 8 divisions on the screen, as in most scopes. A sample
// is a signed number of units: the ADC code moved to the top bits of 16, so
// that a sample of a high resolution acquisition (an average of codes) keeps
// its fraction. With a 16-bit ADC there is no room for a fraction.
#define HW_SAMPLE_SHIFT (SCOPE_ADC_BITS < 15 ? 15 - SCOPE_ADC_BITS : 0)
#define HW_UNITS_PER_DIVISION ((float)(1u << (SCOPE_ADC_BITS + HW_SAMPLE_SHIFT)) / 10.0f)
#define HW_SAMPLE_MAX ((int32_t)(((1 << (SCOPE_ADC_BITS - 1)) - 1) << HW_SAMPLE_SHIFT))
#define HW_SAMPLE_MIN ((int32_t)(-(1 << (SCOPE_ADC_BITS - 1)) * (1 << HW_SAMPLE_SHIFT)))

// Milliseconds since the start
uint32_t hw_tick_ms(void);

// The unique device ID of the MCU, for the serial number (SYSTem:SNO?)
void hw_get_unique_id(uint32_t id[3]);

////////////////////////////////////////////////////////////////////////////////
// The analog front end of a channel

typedef enum {
    HW_COUPLING_DC,
    HW_COUPLING_AC,  // through a capacitor: a high pass of about 10 Hz
    HW_COUPLING_GND, // the input is disconnected, the ADC gets 0 V
} hw_coupling_t;

typedef struct {
    // the volts per division at the input connector (not at the probe tip)
    float volts_per_division;
    // volts added to the signal before the ADC: the trace of 0 V is this
    // many volts above the middle of the screen
    float offset;
    hw_coupling_t coupling;
    // the bandwidth limit filter (SCOPE_BW_LIMIT) is on
    bool bandwidth_limit;
} hw_afe_t;

void hw_afe_set(uint8_t channel, const hw_afe_t *afe);

////////////////////////////////////////////////////////////////////////////////
// Acquisition: one record of every channel in the mask

typedef enum {
    // a sample is the ADC sample at the start of each interval of
    // decimation ADC samples (the others are dropped)
    HW_ACQUIRE_NORMAL,
    // a sample is the min and the max of the interval, two numbers
    HW_ACQUIRE_PEAK,
    // a sample is the average of the interval (more resolution, less noise)
    HW_ACQUIRE_HIGH_RES,
} hw_acquire_mode_t;

typedef enum {
    HW_SLOPE_RISING,
    HW_SLOPE_FALLING,
    HW_SLOPE_EITHER,
} hw_slope_t;

// What the trigger comparator sees of the trigger source
typedef enum {
    HW_TRIGGER_COUPLING_DC,
    HW_TRIGGER_COUPLING_AC,        // without the DC part of the signal
    HW_TRIGGER_COUPLING_LF_REJECT, // a high pass of 75 kHz
    HW_TRIGGER_COUPLING_HF_REJECT, // a low pass of 75 kHz
} hw_trigger_coupling_t;

// The trigger source that is not a channel: the trigger input, wired to the
// sync line of BB3+. A sync pulse triggers when the MCU tells it to, see
// hw_acquisition_trigger_at_pulse.
#define HW_TRIGGER_SOURCE_EXT 0xFF

typedef struct {
    // the channels recorded, bit 0 is the first channel
    uint8_t channels;
    hw_acquire_mode_t mode;
    // ADC samples for each sample (1: the full rate)
    uint32_t decimation;
    // samples of each channel in the record (in HW_ACQUIRE_PEAK each has two
    // numbers)
    uint32_t length;
    // samples recorded before the trigger point; negative: the record starts
    // this many samples after it (a delayed record)
    int64_t pre_trigger;

    // The trigger: a sample of the source on the other side of the level,
    // after one that was past the level by the hysteresis
    uint8_t trigger_source;
    hw_slope_t trigger_slope;
    hw_trigger_coupling_t trigger_coupling;
    // units of the source channel (the same as its samples)
    int32_t trigger_level;
    int32_t trigger_hysteresis;
    // seconds after a trigger in which the trigger doesn't fire again
    double trigger_holdoff;
} hw_acquisition_t;

typedef enum {
    HW_STATE_IDLE,
    // the samples before the trigger point are recorded, the trigger is not
    // armed until there are enough of them
    HW_STATE_PRE_TRIGGER,
    // armed, the record is a ring until the trigger fires
    HW_STATE_WAIT_TRIGGER,
    // the trigger fired, the rest of the record comes in
    HW_STATE_POST_TRIGGER,
    // the record is complete, it can be read
    HW_STATE_DONE,
} hw_state_t;

// Starts an acquisition. A running one is stopped first. The FPGA writes the
// new record after the record of the last DONE acquisition, in a ring, so that
// one stays in the memory until the new one is DONE, if both fit: a record of
// more than half of the memory of a channel overwrites it.
void hw_acquisition_start(const hw_acquisition_t *acquisition);

// The trigger fires now, the condition or not (AUTO, :TFORce)
void hw_acquisition_force_trigger(void);

// The trigger fires at the last sync pulse (an EXT trigger: BB3+ *TRG)
void hw_acquisition_trigger_at_pulse(void);

// Stops the acquisition. A DONE acquisition stays DONE. Otherwise the record
// so far is dropped, and the acquisition before it is DONE again if its
// record is still in the memory (see hw_acquisition_start), else the state is
// IDLE.
void hw_acquisition_stop(void);

hw_state_t hw_acquisition_get_state(void);

// Where the trigger fired, in a DONE (or POST_TRIGGER) acquisition. The FPGA
// keeps the two ADC samples of the source around the crossing, the MCU puts
// the trigger point between them (a fraction of an ADC sample).
typedef struct {
    // the trigger fired without the condition (force, auto)
    bool forced;
    // the first ADC sample past the level, ADC samples from the first sample
    // of the record (negative for a delayed record)
    int64_t adc_index;
    // the source at the ADC sample before it and at it, units
    int32_t before;
    int32_t after;
} hw_trigger_info_t;

void hw_acquisition_get_trigger(hw_trigger_info_t *info);

// The samples of the record written so far (all of them when DONE), for
// the slow timebases: the record can be shown while it comes in
uint32_t hw_acquisition_get_written(void);

// Reads count samples of a channel from the record, from the sample first:
// in HW_ACQUIRE_PEAK the min and the max of each, 2 * count numbers
void hw_memory_read(uint8_t channel, uint32_t first, uint32_t count, int16_t *samples);

////////////////////////////////////////////////////////////////////////////////
// Roll mode: the FPGA records the min and the max of each interval of
// decimation ADC samples, without a trigger, and the MCU takes them as they
// come

void hw_roll_start(uint8_t channels, uint32_t decimation);

// The number of new intervals of every channel since the last
// hw_roll_consume
uint32_t hw_roll_available(void);

// The min and the max of count new intervals of the channel, the oldest first
void hw_roll_read(uint8_t channel, uint32_t count, int16_t *pairs);

// The count oldest new intervals are taken
void hw_roll_consume(uint32_t count);

void hw_roll_stop(void);

#endif // HW_H
