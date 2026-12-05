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

#include <math.h>
#include <string.h>

#include "module.h"
#include "hw.h"

////////////////////////////////////////////////////////////////////////////////
// The SCPI commands, in the style of the scopes most people know: CHANnel<n>,
// TIMebase, ACQuire, TRIGger, RUN/STOP/SINGle, MEASure and WAVeform. They are
// defined in the SCPI section of module-demo-scope.eez-project (addressing
// Module: BB3+ sends them to the scope, or to the module of the selected
// channel if there are more scopes), and Studio generates the prototypes in
// module_scpi.h.

// What :MEASure:ITEM? returns for a measurement that can't be made
#define MEASURE_INVALID 9.9e37

// The most numbers :WAVeform:DATA? returns: MODULE_SCPI_MAX_MESSAGE_SIZE has
// room for them
#define WAVEFORM_WORD_MAX 8000
#define WAVEFORM_ASCII_MAX 1000

// The channel of the header suffix (CHANnel<n>), false with the error pushed
static bool get_channel(bb3_scpi_req_t *req, int32_t suffix, uint8_t *channel) {
    if (suffix < 1 || suffix > NUM_CHANNELS) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_HEADER_SUFFIX_OUT_OF_RANGE);
        return false;
    }
    *channel = (uint8_t)(suffix - 1);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// CHANnel<n>

bb3_scpi_result_t scpi_cmd_channelDisplay(bb3_scpi_req_t *req, int32_t suffix1, bool state) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    module_fields.ch[channel].enabled = state;
    settings_fit();
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_channelDisplayQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_bool(req, module_fields.ch[channel].enabled);
}

bb3_scpi_result_t scpi_cmd_channelScale(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t scale) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    float probe = settings_probe_ratio(channel);
    float value = module_fields.ch[channel].scale;
    if (!bb3_scpi_get_number(req, &scale, &value, VOLTS_PER_DIVISION_MIN * probe, VOLTS_PER_DIVISION_MAX * probe, probe, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    // any value: the fine adjustment of the volts per division
    settings_set_scale(channel, value);
    settings_fit();
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_channelScaleQ(bb3_scpi_req_t *req, int32_t suffix1, const bb3_scpi_number_t *value) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    float probe = settings_probe_ratio(channel);
    return bb3_scpi_result_value(req, value, module_fields.ch[channel].scale, VOLTS_PER_DIVISION_MIN * probe, VOLTS_PER_DIVISION_MAX * probe, probe);
}

bb3_scpi_result_t scpi_cmd_channelOffset(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t offset) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    // the range depends on the scale: the setter fits the value to it
    float value = module_fields.ch[channel].offset;
    if (!bb3_scpi_get_number(req, &offset, &value, -1e6f, 1e6f, 0, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    settings_set_offset(channel, value);
    settings_fit();
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_channelOffsetQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_number(req, module_fields.ch[channel].offset);
}

bb3_scpi_result_t scpi_cmd_channelCoupling(bb3_scpi_req_t *req, int32_t suffix1, int32_t coupling) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    // the members of the SCPI enum ChannelCoupling are in the order of the
    // enum Channel_coupling of the fields
    module_fields.ch[channel].coupling = coupling;
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_channelCouplingQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_choice(req, module_fields.ch[channel].coupling);
}

bb3_scpi_result_t scpi_cmd_channelProbe(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t ratio) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    float value = settings_probe_ratio(channel);
    if (!bb3_scpi_get_number(req, &ratio, &value, 1, 100, 10, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    int32_t probe;
    if (value == 1.0f) {
        probe = MODULE_ENUM_PROBE_X1;
    } else if (value == 10.0f) {
        probe = MODULE_ENUM_PROBE_X10;
    } else if (value == 100.0f) {
        probe = MODULE_ENUM_PROBE_X100;
    } else {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    settings_set_probe(channel, probe);
    settings_fit();
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_channelProbeQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_number(req, settings_probe_ratio(channel));
}

bb3_scpi_result_t scpi_cmd_channelBwlimit(bb3_scpi_req_t *req, int32_t suffix1, bool state) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    module_fields.ch[channel].bw_limit = state;
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_channelBwlimitQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_bool(req, module_fields.ch[channel].bw_limit);
}

bb3_scpi_result_t scpi_cmd_channelInvert(bb3_scpi_req_t *req, int32_t suffix1, bool state) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    module_fields.ch[channel].invert = state;
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_channelInvertQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    if (!get_channel(req, suffix1, &channel)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_bool(req, module_fields.ch[channel].invert);
}

////////////////////////////////////////////////////////////////////////////////
// TIMebase

bb3_scpi_result_t scpi_cmd_timebaseMainScale(bb3_scpi_req_t *req, bb3_scpi_number_t scale) {
    float value = module_fields.timebase_scale;
    if (!bb3_scpi_get_number(req, &scale, &value, settings_timebase_min(), TIMEBASE_MAX, 500e-6f, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    settings_set_timebase_scale(value);
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_timebaseMainScaleQ(bb3_scpi_req_t *req, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, module_fields.timebase_scale, settings_timebase_min(), TIMEBASE_MAX, 500e-6f);
}

bb3_scpi_result_t scpi_cmd_timebaseMainOffset(bb3_scpi_req_t *req, bb3_scpi_number_t offset) {
    float value = module_fields.timebase_position;
    if (!bb3_scpi_get_number(req, &offset, &value, -1e6f, 1e6f, 0, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    settings_set_timebase_position(value);
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_timebaseMainOffsetQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_number(req, module_fields.timebase_position);
}

////////////////////////////////////////////////////////////////////////////////
// ACQuire

bb3_scpi_result_t scpi_cmd_acquireType(bb3_scpi_req_t *req, int32_t type) {
    // the members of AcquireType are in the order of Acquire_mode
    module_fields.acquire_mode = type;
    settings_fit();
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_acquireTypeQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_choice(req, module_fields.acquire_mode);
}

bb3_scpi_result_t scpi_cmd_acquireAverages(bb3_scpi_req_t *req, int32_t count) {
    if (count < AVERAGES_MIN || count > AVERAGES_MAX || (count & (count - 1)) != 0) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    settings_set_average_count(count);
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_acquireAveragesQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req, module_fields.average_count);
}

bb3_scpi_result_t scpi_cmd_acquireMdepth(bb3_scpi_req_t *req, bb3_scpi_number_t depth) {
    int32_t value;
    if (depth.special == BB3_SCPI_NUMBER_AUTO) {
        value = MODULE_ENUM_MEMORY_DEPTH_AUTO;
    } else if (depth.special == BB3_SCPI_NUMBER_MAX) {
        value = MODULE_ENUM_MEMORY_DEPTH_MAX;
    } else if (depth.special != BB3_SCPI_NUMBER_VALUE) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    } else if (depth.value == 1e3) {
        value = MODULE_ENUM_MEMORY_DEPTH_POINTS_1K;
    } else if (depth.value == 1e4) {
        value = MODULE_ENUM_MEMORY_DEPTH_POINTS_10K;
    } else if (depth.value == 1e5) {
        value = MODULE_ENUM_MEMORY_DEPTH_POINTS_100K;
    } else if (depth.value == 1e6) {
        value = MODULE_ENUM_MEMORY_DEPTH_POINTS_1_M;
    } else {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    module_fields.memory_depth = value;
    settings_fit();
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_acquireMdepthQ(bb3_scpi_req_t *req) {
    if (module_fields.memory_depth == MODULE_ENUM_MEMORY_DEPTH_AUTO) {
        return bb3_scpi_result_raw(req, "AUTO", 4);
    }
    return bb3_scpi_result_int32(req, (int32_t)scope_get_record_length());
}

bb3_scpi_result_t scpi_cmd_acquireSrateQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_number(req, scope_get_sample_rate());
}

bb3_scpi_result_t scpi_cmd_acquirePointsQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req, (int32_t)scope_get_record_length());
}

bb3_scpi_result_t scpi_cmd_acquireStatusQ(bb3_scpi_req_t *req) {
    // the members of AcquisitionStatus are in the order of Acquisition_status
    return bb3_scpi_result_choice(req, module_fields.acq_status);
}

////////////////////////////////////////////////////////////////////////////////
// TRIGger

bb3_scpi_result_t scpi_cmd_triggerSweep(bb3_scpi_req_t *req, int32_t sweep) {
    if (sweep == SCPI_TRIGGER_SWEEP_SINGLE) {
        autoscale_cancel();
        scope_single();
        return BB3_SCPI_RESULT_OK;
    }
    module_fields.trigger_sweep = sweep == SCPI_TRIGGER_SWEEP_NORMAL ? MODULE_ENUM_TRIGGER_SWEEP_NORMAL : MODULE_ENUM_TRIGGER_SWEEP_AUTO;
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerSweepQ(bb3_scpi_req_t *req) {
    if (module_fields.run_state == MODULE_ENUM_RUN_STATE_SINGLE) {
        return bb3_scpi_result_choice(req, SCPI_TRIGGER_SWEEP_SINGLE);
    }
    return bb3_scpi_result_choice(req, module_fields.trigger_sweep == MODULE_ENUM_TRIGGER_SWEEP_NORMAL ? SCPI_TRIGGER_SWEEP_NORMAL : SCPI_TRIGGER_SWEEP_AUTO);
}

bb3_scpi_result_t scpi_cmd_triggerEdgeSource(bb3_scpi_req_t *req, int32_t source) {
    int32_t value;
    if (source == SCPI_TRIGGER_SOURCE_EXTERNAL) {
        value = TRIGGER_SOURCE_EXT;
    } else if (source < NUM_CHANNELS) {
        value = source;
    } else {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    module_fields.trigger_source = value;
    settings_fit();
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerEdgeSourceQ(bb3_scpi_req_t *req) {
    int32_t source = module_fields.trigger_source;
    return bb3_scpi_result_choice(req, source == TRIGGER_SOURCE_EXT ? SCPI_TRIGGER_SOURCE_EXTERNAL : source);
}

bb3_scpi_result_t scpi_cmd_triggerEdgeSlope(bb3_scpi_req_t *req, int32_t slope) {
    // the members of TriggerSlope are in the order of Trigger_slope
    module_fields.trigger_slope = slope;
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerEdgeSlopeQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_choice(req, module_fields.trigger_slope);
}

bb3_scpi_result_t scpi_cmd_triggerEdgeLevel(bb3_scpi_req_t *req, bb3_scpi_number_t level) {
    float value = module_fields.trigger_level;
    if (!bb3_scpi_get_number(req, &level, &value, -1e6f, 1e6f, 0, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    settings_set_trigger_level(value);
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerEdgeLevelQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_number(req, module_fields.trigger_level);
}

bb3_scpi_result_t scpi_cmd_triggerCoupling(bb3_scpi_req_t *req, int32_t coupling) {
    // the members of TriggerCoupling are in the order of Trigger_coupling
    module_fields.trigger_coupling = coupling;
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerCouplingQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_choice(req, module_fields.trigger_coupling);
}

bb3_scpi_result_t scpi_cmd_triggerNreject(bb3_scpi_req_t *req, bool state) {
    module_fields.trigger_noise_reject = state;
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerNrejectQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_bool(req, module_fields.trigger_noise_reject);
}

bb3_scpi_result_t scpi_cmd_triggerHoldoff(bb3_scpi_req_t *req, bb3_scpi_number_t holdoff) {
    float value = module_fields.trigger_holdoff;
    if (!bb3_scpi_get_number(req, &holdoff, &value, 0, HOLDOFF_MAX, 0, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    settings_set_trigger_holdoff(value);
    settings_changed();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerHoldoffQ(bb3_scpi_req_t *req, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, module_fields.trigger_holdoff, 0, HOLDOFF_MAX, 0);
}

////////////////////////////////////////////////////////////////////////////////
// Run control

bb3_scpi_result_t scpi_cmd_run(bb3_scpi_req_t *req) {
    autoscale_cancel();
    scope_run();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_stop(bb3_scpi_req_t *req) {
    autoscale_cancel();
    scope_stop();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_single(bb3_scpi_req_t *req) {
    autoscale_cancel();
    scope_single();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_tforce(bb3_scpi_req_t *req) {
    scope_force_trigger();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_autoscale(bb3_scpi_req_t *req) {
    autoscale_start();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_autoscaleQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_bool(req, autoscale_is_running());
}

////////////////////////////////////////////////////////////////////////////////
// MEASure

bb3_scpi_result_t scpi_cmd_measureItemQ(bb3_scpi_req_t *req, int32_t item, const int32_t *source) {
    int32_t channel = source ? *source : 0;
    if (channel >= NUM_CHANNELS) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    // the members of MeasureItem are in the order of measure_item_t
    float value;
    if (!module_fields.ch[channel].enabled || !measure_get((uint8_t)channel, (measure_item_t)item, &value)) {
        return bb3_scpi_result_number(req, MEASURE_INVALID);
    }
    return bb3_scpi_result_number(req, value);
}

////////////////////////////////////////////////////////////////////////////////
// WAVeform: the points of the screen (NORMal) or the samples of the record of
// a stopped scope (RAW), from :WAVeform:STARt to :WAVeform:STOP

static struct {
    uint8_t source;
    int32_t mode;
    int32_t format;
    int32_t start;
    int32_t stop;
} waveform = { 0, SCPI_WAVEFORM_MODE_NORMAL, SCPI_WAVEFORM_FORMAT_WORD, 1, TRACE_POINTS };

bb3_scpi_result_t scpi_cmd_waveformSource(bb3_scpi_req_t *req, int32_t source) {
    if (source >= NUM_CHANNELS) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    waveform.source = (uint8_t)source;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_waveformSourceQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_choice(req, waveform.source);
}

bb3_scpi_result_t scpi_cmd_waveformMode(bb3_scpi_req_t *req, int32_t mode) {
    waveform.mode = mode;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_waveformModeQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_choice(req, waveform.mode);
}

bb3_scpi_result_t scpi_cmd_waveformFormat(bb3_scpi_req_t *req, int32_t format) {
    waveform.format = format;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_waveformFormatQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_choice(req, waveform.format);
}

bb3_scpi_result_t scpi_cmd_waveformStart(bb3_scpi_req_t *req, int32_t start) {
    if (start < 1) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
    }
    waveform.start = start;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_waveformStartQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req, waveform.start);
}

bb3_scpi_result_t scpi_cmd_waveformStop(bb3_scpi_req_t *req, int32_t stop) {
    if (stop < 1) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
    }
    waveform.stop = stop;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_waveformStopQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req, waveform.stop);
}

// What :WAVeform:DATA? returns now: the points first .. first + count - 1
// (from 0), each one or two numbers; false with the error pushed
typedef struct {
    bool raw;
    uint32_t total;
    uint32_t first;
    uint32_t count;
    // a point is the min and the max (RAW of a peak detect record)
    bool pairs;
    double x_increment;
    double x_origin;
    double y_increment;
    double y_origin;
} waveform_data_t;

static bool get_waveform_data(bb3_scpi_req_t *req, waveform_data_t *data) {
    memset(data, 0, sizeof(*data));
    uint8_t channel = waveform.source;
    float scale = module_fields.ch[channel].scale;
    float offset = module_fields.ch[channel].offset;

    if (waveform.mode == SCPI_WAVEFORM_MODE_RAW) {
        // the samples of the record, while the scope is stopped
        const scope_record_t *record = scope_get_record();
        if (module_fields.run_state != MODULE_ENUM_RUN_STATE_STOP || !record->valid || !(record->channels & (1 << channel))) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_SETTINGS_CONFLICT);
            return false;
        }
        data->raw = true;
        data->pairs = record->peak;
        data->total = record->length;
        data->x_increment = 1.0 / record->sample_rate;
        data->x_origin = record->time_origin;
        // volts = (sample - y_origin) * y_increment
        float sign = module_fields.ch[channel].invert ? -1.0f : 1.0f;
        data->y_increment = sign * record->volts_per_unit[channel];
        data->y_origin = record->offset[channel] / record->volts_per_unit[channel];
    } else {
        // the points of the trace: 1/1000 of a division from the middle
        data->total = TRACE_POINTS;
        data->x_increment = HORIZONTAL_DIVISIONS * module_fields.timebase_scale / (TRACE_POINTS - 1);
        data->x_origin = module_fields.timebase_position - HORIZONTAL_DIVISIONS / 2 * module_fields.timebase_scale;
        data->y_increment = scale / BB3_TRACE_UNITS_PER_DIVISION;
        data->y_origin = offset * BB3_TRACE_UNITS_PER_DIVISION / scale;
    }

    uint32_t first = (uint32_t)waveform.start - 1;
    uint32_t last = (uint32_t)waveform.stop - 1;
    if (last >= data->total) {
        last = data->total - 1;
    }
    data->first = first;
    data->count = first <= last ? last - first + 1 : 0;
    data->x_origin += first * data->x_increment;

    uint32_t max = waveform.format == SCPI_WAVEFORM_FORMAT_WORD ? WAVEFORM_WORD_MAX : WAVEFORM_ASCII_MAX;
    if (data->pairs) {
        max /= 2;
    }
    if (data->count > max) {
        data->count = max;
    }
    return true;
}

// format, type, points, count, x increment, x origin, x reference, y
// increment, y origin, y reference, as most scopes have them: the time of a
// point is x origin + (i - x reference) * x increment, its volts
// (value - y origin - y reference) * y increment
bb3_scpi_result_t scpi_cmd_waveformPreambleQ(bb3_scpi_req_t *req) {
    waveform_data_t data;
    if (!get_waveform_data(req, &data)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    bb3_scpi_result_int32(req, waveform.format == SCPI_WAVEFORM_FORMAT_WORD ? 1 : 2);
    bb3_scpi_result_int32(req, data.raw ? 2 : 0);
    bb3_scpi_result_int32(req, (int32_t)data.count);
    bb3_scpi_result_int32(req, module_fields.acquire_mode == MODULE_ENUM_ACQUIRE_MODE_AVERAGE ? module_fields.average_count : 1);
    bb3_scpi_result_number(req, data.x_increment);
    bb3_scpi_result_number(req, data.x_origin);
    bb3_scpi_result_int32(req, 0);
    bb3_scpi_result_number(req, data.y_increment);
    bb3_scpi_result_number(req, data.y_origin);
    return bb3_scpi_result_int32(req, 0);
}

bb3_scpi_result_t scpi_cmd_waveformDataQ(bb3_scpi_req_t *req) {
    static int16_t values[WAVEFORM_WORD_MAX];
    waveform_data_t data;
    if (!get_waveform_data(req, &data)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    uint32_t numbers = data.pairs ? 2 * data.count : data.count;
    uint8_t channel = waveform.source;

    if (data.raw) {
        if (data.count > 0) {
            scope_read_record(channel, data.first, data.count, values);
        }
    } else {
        const float *min;
        const float *max;
        bool has_points = scope_get_screen_points(channel, &min, &max) && module_fields.ch[channel].enabled;
        float scale = module_fields.ch[channel].scale;
        float offset = module_fields.ch[channel].offset;
        for (uint32_t i = 0; i < data.count; i++) {
            uint32_t j = data.first + i;
            if (!has_points || isnan(min[j])) {
                values[i] = INT16_MIN;
                continue;
            }
            float units = ((min[j] + max[j]) / 2 + offset) / scale * BB3_TRACE_UNITS_PER_DIVISION;
            values[i] = (int16_t)(units > 32000.0f ? 32000.0f : units < -32000.0f ? -32000.0f : lroundf(units));
        }
    }

    if (waveform.format == SCPI_WAVEFORM_FORMAT_WORD) {
        // little endian 16-bit numbers
        return bb3_scpi_result_block(req, values, numbers * sizeof(int16_t));
    }

    // the volts, a point without a sample is 9.91E37 (not a number)
    if (numbers == 0) {
        return bb3_scpi_result_raw(req, "", 0);
    }
    bb3_scpi_result_t result = BB3_SCPI_RESULT_OK;
    for (uint32_t i = 0; i < numbers && result == BB3_SCPI_RESULT_OK; i++) {
        double volts = values[i] == INT16_MIN && !data.raw ? 9.91e37 : (values[i] - data.y_origin) * data.y_increment;
        result = bb3_scpi_result_number(req, volts);
    }
    return result;
}
