/*
 * EEZ DIB MIO168+ firmware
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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "module.h"
#include "hw.h"
#include "afe3/ain.h"
#include "aout.h"
#include "cal.h"

////////////////////////////////////////////////////////////////////////////////
// Calibration of the analog inputs and outputs, done and stored on the module.
//
// Calibrated values of the channels (two points each):
//   AIN1 .. AIN4: one per range
//   AOUT1, AOUT2: one per voltage range (4), then one per current range (3)
//   AOUT3, AOUT4: one
//
// CALibration ON starts a calibration of the whole module. It takes any number of
// values, one after the other:
//   CALibration:VALue <value> on a channel starts with this value, whatever the
//   mode and the range of the channel are, the previous channel is restored;
//   for both points CALibration:POINt:LEVel <point>,<level>, then
//     AOUT: the output is set to the level (not calibrated), the measured output
//           is entered with CALibration:POINt:DATA <value>
//     AIN: the level is the value applied to the input, CALibration:POINt:DATA
//          reads the input (not calibrated).
// CALibration:REMark and CALibration:SAVE save all the values with new points,
// CALibration OFF ends the calibration.

////////////////////////////////////////////////////////////////////////////////
// Calibrations and their EEPROM records

#define NUM_AIN_CONFS AIN_NUM_RANGES_TOTAL
#define NUM_DAC7760_CONFS (AOUT_NUM_VOLTAGE_RANGES + AOUT_NUM_CURRENT_RANGES)
#define NUM_CONFS (NUM_AIN_CONFS + AOUT_NUM_DAC7760_CHANNELS * NUM_DAC7760_CONFS + (AOUT_NUM_CHANNELS - AOUT_NUM_DAC7760_CHANNELS))

// the records of the calibrations are at the index (CAL_RECORD_SIZE each),
// another number of AIN ranges moves the records after them
_Static_assert(NUM_AIN_CONFS == 10, "the EEPROM layout of the calibrations changes");

// first calibration of each AIN channel, the ranges follow
static const uint8_t ain_conf_base[AIN_NUM_CHANNELS] = {
    0,
    AIN1_NUM_RANGES,
    AIN1_NUM_RANGES + AIN2_NUM_RANGES,
    AIN1_NUM_RANGES + AIN2_NUM_RANGES + AIN3_NUM_RANGES,
};

static cal_conf_t confs[NUM_CONFS];

// The EEPROM area from 0 to CAL_EEPROM_ADDRESS is left free (e.g. for module
// identification read by BB3+ over SMBus). Each calibration is one record of
// CAL_RECORD_SIZE bytes.
#define CAL_EEPROM_ADDRESS 0x0400
#define CAL_RECORD_SIZE 64
#define CAL_RECORD_MAGIC 0xCA11
#define CAL_RECORD_VERSION 1

typedef struct {
    uint16_t magic;
    uint8_t version;
    uint8_t flags; // bit 0: valid, bit 1: enabled
    float points[2][2]; // uncal, cal
    uint32_t date;
    char remark[CAL_REMARK_MAX_LENGTH + 1];
    uint8_t reserved[CAL_RECORD_SIZE - 2 - 1 - 1 - 16 - 4 - (CAL_REMARK_MAX_LENGTH + 1) - 2];
    uint16_t crc; // CRC-16/CCITT-FALSE of the bytes before
} cal_record_t;

_Static_assert(sizeof(cal_record_t) == CAL_RECORD_SIZE, "calibration record is not CAL_RECORD_SIZE bytes");
_Static_assert(CAL_EEPROM_ADDRESS + NUM_CONFS * CAL_RECORD_SIZE <= HW_EEPROM_TEST_PAGE, "calibration records don't fit in the EEPROM");

static bool load_conf(uint8_t index) {
    cal_record_t record;
    if (!hw_eeprom_read(CAL_EEPROM_ADDRESS + index * CAL_RECORD_SIZE, &record, sizeof(record))) {
        return false;
    }
    if (record.magic != CAL_RECORD_MAGIC || record.version != CAL_RECORD_VERSION ||
        record.crc != bb3_crc16(BB3_CRC16_INIT, &record, offsetof(cal_record_t, crc))
    ) {
        return false;
    }

    cal_conf_t *conf = &confs[index];
    for (int i = 0; i < 2; i++) {
        conf->points[i].uncal = record.points[i][0];
        conf->points[i].cal = record.points[i][1];
    }
    conf->date = record.date;
    conf->valid = (record.flags & 1) != 0;
    conf->enabled = (record.flags & 2) != 0;
    memcpy(conf->remark, record.remark, sizeof(conf->remark));
    conf->remark[CAL_REMARK_MAX_LENGTH] = 0;
    return true;
}

static bool save_conf(uint8_t index) {
    const cal_conf_t *conf = &confs[index];

    cal_record_t record;
    memset(&record, 0, sizeof(record));
    record.magic = CAL_RECORD_MAGIC;
    record.version = CAL_RECORD_VERSION;
    record.flags = (conf->valid ? 1 : 0) | (conf->enabled ? 2 : 0);
    for (int i = 0; i < 2; i++) {
        record.points[i][0] = conf->points[i].uncal;
        record.points[i][1] = conf->points[i].cal;
    }
    record.date = conf->date;
    memcpy(record.remark, conf->remark, sizeof(record.remark));
    record.crc = bb3_crc16(BB3_CRC16_INIT, &record, offsetof(cal_record_t, crc));

    return hw_eeprom_write(CAL_EEPROM_ADDRESS + index * CAL_RECORD_SIZE, &record, sizeof(record));
}

void cal_init(void) {
    for (uint8_t i = 0; i < NUM_CONFS; i++) {
        if (!load_conf(i)) {
            memset(&confs[i], 0, sizeof(cal_conf_t));
        }
    }
}

static uint8_t get_ain_conf_index(uint8_t ain, uint8_t range) {
    return ain_conf_base[ain] + range;
}

// AOUT3, AOUT4: the mode and the range are ignored
static uint8_t get_aout_conf_index(uint8_t aout, uint8_t mode, uint8_t range) {
    if (!aout_is_dac7760(aout)) {
        return NUM_AIN_CONFS + AOUT_NUM_DAC7760_CHANNELS * NUM_DAC7760_CONFS + (aout - AOUT_NUM_DAC7760_CHANNELS);
    }
    return NUM_AIN_CONFS + aout * NUM_DAC7760_CONFS + (mode == AOUT_MODE_VOLTAGE ? range : AOUT_NUM_VOLTAGE_RANGES + range);
}

// line through the two points, from cal to uncal (BB3 CalConf::offsetAndScale)
static void get_linear(const cal_conf_t *conf, float *scale, float *offset) {
    float dx = conf->points[1].cal - conf->points[0].cal;
    if (!conf->valid || !conf->enabled || dx == 0) {
        *scale = 1.0f;
        *offset = 0;
        return;
    }
    *scale = (conf->points[1].uncal - conf->points[0].uncal) / dx;
    *offset = conf->points[0].uncal - conf->points[0].cal * *scale;
}

// the selected value (CALibration:VALue), not calibrated meanwhile
static bool is_calibrating(uint8_t conf_index);

static void get_channel_linear(uint8_t conf_index, float *scale, float *offset) {
    if (is_calibrating(conf_index)) {
        *scale = 1.0f;
        *offset = 0;
        return;
    }
    get_linear(&confs[conf_index], scale, offset);
}

float cal_ain_value(uint8_t ain, uint8_t range, float value) {
    float scale, offset;
    get_channel_linear(get_ain_conf_index(ain, range), &scale, &offset);
    return value * scale + offset;
}

void cal_aout_linear(uint8_t aout, uint8_t mode, uint8_t range, float *scale, float *offset) {
    get_channel_linear(get_aout_conf_index(aout, mode, range), scale, offset);
}

float cal_aout_value(uint8_t aout, uint8_t mode, uint8_t range, float value) {
    float scale, offset;
    cal_aout_linear(aout, mode, range, &scale, &offset);
    return value * scale + offset;
}

////////////////////////////////////////////////////////////////////////////////
// Channels and their calibrated values

static bool is_ain(uint8_t channel) {
    return channel >= CHANNEL_AIN1 && channel < CHANNEL_AIN1 + AIN_NUM_CHANNELS;
}

static bool is_aout(uint8_t channel) {
    return channel >= CHANNEL_AOUT1 && channel < CHANNEL_AOUT1 + AOUT_NUM_CHANNELS;
}

static bool is_dac7760(uint8_t channel) {
    return is_aout(channel) && aout_is_dac7760(channel - CHANNEL_AOUT1);
}

uint8_t cal_get_num_values(uint8_t channel) {
    if (is_ain(channel)) {
        return ain_is_afe_present() ? ain_get_num_ranges(channel - CHANNEL_AIN1) : 0;
    }
    return is_dac7760(channel) ? NUM_DAC7760_CONFS : is_aout(channel) ? 1 : 0;
}

uint8_t cal_get_current_value(uint8_t channel) {
    if (is_ain(channel)) {
        uint8_t range = ain_get_range(channel - CHANNEL_AIN1);
        return range == AIN_RANGE_NOT_SET ? 0 : range;
    }
    if (!is_dac7760(channel)) {
        return 0;
    }
    uint8_t aout = channel - CHANNEL_AOUT1;
    return aout_get_mode(aout) == AOUT_MODE_VOLTAGE ? aout_get_voltage_range(aout) : AOUT_NUM_VOLTAGE_RANGES + aout_get_current_range(aout);
}

// The value of AOUT1 and AOUT2: the source mode and its range.
static bool is_current_mode(uint8_t value) {
    return value >= AOUT_NUM_VOLTAGE_RANGES;
}

static uint8_t get_mode_range(uint8_t value) {
    return is_current_mode(value) ? value - AOUT_NUM_VOLTAGE_RANGES : value;
}

static bool is_voltage(uint8_t channel, uint8_t value) {
    return is_ain(channel) ? !ain_is_current(channel - CHANNEL_AIN1) : !is_dac7760(channel) || !is_current_mode(value);
}

// of a channel with a calibration
static uint8_t get_conf_index(uint8_t channel, uint8_t value) {
    if (is_ain(channel)) {
        return get_ain_conf_index(channel - CHANNEL_AIN1, value);
    }
    return get_aout_conf_index(channel - CHANNEL_AOUT1, is_voltage(channel, value) ? AOUT_MODE_VOLTAGE : AOUT_MODE_CURRENT, get_mode_range(value));
}

// The output is written again with the changed calibration.
static void update_channel(uint8_t channel) {
    if (is_ain(channel)) {
        // each reading is converted with the calibration
        return;
    }
    uint8_t aout = channel - CHANNEL_AOUT1;
    if (aout_get_mode(aout) == AOUT_MODE_VOLTAGE) {
        aout_set_voltage(aout, aout_get_voltage(aout));
    } else {
        aout_set_current(aout, aout_get_current(aout));
    }
}

static void get_level_limits(uint8_t channel, uint8_t value, float *min, float *max) {
    if (is_ain(channel)) {
        *max = ain_get_full_scale(channel - CHANNEL_AIN1, value);
        *min = -*max;
    } else if (!is_dac7760(channel)) {
        *min = AOUT_DAC7563_MIN;
        *max = AOUT_DAC7563_MAX;
    } else if (is_current_mode(value)) {
        aout_get_current_range_limits(get_mode_range(value), min, max);
    } else {
        aout_get_voltage_range_limits(get_mode_range(value), min, max);
    }
}

// U+00B1 in UTF-8
#define PLUS_MINUS "\xc2\xb1"

// "Voltage <range>" or "Current <range>", the range as in the module pages, the
// numbers as "%g" (bb3_format_g)
void cal_get_value_name(uint8_t channel, uint8_t value, char *name, size_t size) {
    float min, max;
    if (is_ain(channel)) {
        // the full scale of the range (ain_get_full_scale) is the level limit
        max = ain_get_nominal_range(channel - CHANNEL_AIN1, value);
        min = -max;
    } else {
        get_level_limits(channel, value, &min, &max);
    }

    bool voltage = is_voltage(channel, value);
    const char *kind = voltage ? "Voltage" : "Current";
    const char *unit = voltage ? "V" : "A";
    if (max < 1) {
        min *= 1000;
        max *= 1000;
        unit = voltage ? "mV" : "mA";
    }

    char b[16];
    bb3_format_g(b, sizeof(b), max);
    if (min == -max) {
        snprintf(name, size, "%s " PLUS_MINUS "%s %s", kind, b, unit);
    } else {
        char a[16];
        bb3_format_g(a, sizeof(a), min);
        snprintf(name, size, "%s %s - %s %s", kind, a, b, unit);
    }
}

// resolution of the levels and values: a decade below a millionth of the
// range
static float get_resolution(bool voltage, float min, float max) {
    float resolution = (max - min) * 1E-6f;
    float decade = voltage ? 1E-5f : 1E-7f;
    while (decade * 10 <= resolution) {
        decade *= 10;
    }
    return decade;
}

void cal_get_value_info(uint8_t channel, uint8_t value, cal_value_info_t *info) {
    bool voltage = is_voltage(channel, value);
    info->unit = voltage ? "V" : "A";
    get_level_limits(channel, value, &info->min, &info->max);
    info->resolution = get_resolution(voltage, info->min, info->max);
    // the analog inputs measure the value themselves
    info->source = is_ain(channel) ? CAL_SOURCE_MODULE : CAL_SOURCE_USER;
    info->mode = CAL_MODE_ANY;
}

////////////////////////////////////////////////////////////////////////////////
// Calibration in progress

typedef struct {
    float level;
    float value; // NAN: not set yet
} point_t;

// The new points of a value, used once they are saved.
typedef struct {
    bool edited; // there are new points
    point_t points[2];
} draft_t;

#define NO_CHANNEL 0xFF

static struct {
    bool active;
    draft_t drafts[NUM_CONFS];

    // CALibration:VALue, the channel is NO_CHANNEL if none
    uint8_t channel;
    uint8_t value;
    // the point of the last CALibration:POINt:LEVel, -1 if none
    int8_t point;
    float level;

    bool remark_set;
    char remark[CAL_REMARK_MAX_LENGTH + 1];

    // settings of the selected channel, restored after it
    uint8_t ain_range; // or AIN_RANGE_AUTO
    float ain_nplc;
    uint8_t aout_mode;
    uint8_t aout_voltage_range;
    uint8_t aout_current_range;
} editor = { .channel = NO_CHANNEL };

static bool is_calibrating(uint8_t conf_index) {
    return editor.channel != NO_CHANNEL && get_conf_index(editor.channel, editor.value) == conf_index;
}

static bool is_complete(const draft_t *draft) {
    return draft->edited && !isnan(draft->points[0].value) && !isnan(draft->points[1].value);
}

// default levels of the analog outputs, as in BB3 (dib-mio168.cpp
// getDefaultCalibrationPoints): DAC7760 by the voltage range, then by the
// current range; DAC7563
static const float aout_dac7760_default_levels[NUM_DAC7760_CONFS][2] = {
    { 0.1f, 4.9f },
    { 0.1f, 9.9f },
    { -4.9f, 4.9f },
    { -9.9f, 9.9f },
    { 5E-3f, 19E-3f },
    { 1E-3f, 19E-3f },
    { 1E-3f, 23E-3f },
};
static const float aout_dac7563_default_levels[2] = { -9.9f, 9.9f };

// The levels before the user sets them. The analog inputs: 0 and 90 % of the range, up
// to 50 V, a safe voltage.
static void get_default_levels(uint8_t channel, uint8_t value, float levels[2]) {
    if (is_ain(channel)) {
        float level = 0.9f * ain_get_nominal_range(channel - CHANNEL_AIN1, value);
        levels[0] = 0;
        levels[1] = level > 50 ? 50 : level;
        return;
    }
    const float *defaults = is_dac7760(channel) ? aout_dac7760_default_levels[value] : aout_dac7563_default_levels;
    levels[0] = defaults[0];
    levels[1] = defaults[1];
}

// The new points, else the saved ones, else (while calibrating) the default levels.
// Returns the number of points.
int cal_get_points(uint8_t channel, uint8_t value, float levels[2], float values[2]) {
    uint8_t conf_index = get_conf_index(channel, value);
    const draft_t *draft = &editor.drafts[conf_index];
    if (draft->edited) {
        for (int i = 0; i < 2; i++) {
            levels[i] = draft->points[i].level;
            values[i] = draft->points[i].value;
        }
        return 2;
    }

    const cal_conf_t *conf = &confs[conf_index];
    if (conf->valid) {
        for (int i = 0; i < 2; i++) {
            levels[i] = conf->points[i].uncal;
            values[i] = conf->points[i].cal;
        }
        return 2;
    }

    if (!editor.active) {
        return 0;
    }
    get_default_levels(channel, value, levels);
    values[0] = values[1] = NAN;
    return 2;
}

// AOUT: sets the output, not calibrated. AIN: the level is applied to the input.
// Returns false if the output is not set.
static bool set_level(float level) {
    editor.level = level;
    if (is_ain(editor.channel)) {
        return true;
    }
    uint8_t aout = editor.channel - CHANNEL_AOUT1;
    return is_voltage(editor.channel, editor.value) ? aout_set_voltage(aout, level) : aout_set_current(aout, level);
}

// The selected channel is calibrated again and has its settings. An output is off
// (AOUT1, AOUT2), 0 V and the lowest current of the range.
static void deselect(void) {
    uint8_t channel = editor.channel;
    if (channel == NO_CHANNEL) {
        return;
    }
    editor.channel = NO_CHANNEL;
    editor.point = -1;

    if (is_ain(channel)) {
        uint8_t ain = channel - CHANNEL_AIN1;
        ain_set_range(ain, editor.ain_range);
        ain_set_nplc(ain, editor.ain_nplc);
        return;
    }

    uint8_t aout = channel - CHANNEL_AOUT1;
    if (aout_is_dac7760(aout)) {
        aout_set_output_enabled(aout, false);
        aout_set_mode(aout, editor.aout_mode);
        aout_set_voltage_range(aout, editor.aout_voltage_range);
        aout_set_current_range(aout, editor.aout_current_range);
        float min, max;
        aout_get_current_limits(aout, &min, &max);
        aout_set_current(aout, min);
    }
    aout_set_voltage(aout, 0);
}

static bool select_value(uint8_t channel, uint8_t value) {
    editor.channel = channel;
    editor.value = value;
    editor.point = -1;

    float levels[2], values[2];
    cal_get_points(channel, value, levels, values);

    if (is_ain(channel)) {
        uint8_t ain = channel - CHANNEL_AIN1;
        editor.ain_range = ain_is_auto_range(ain) || ain_get_range(ain) == AIN_RANGE_NOT_SET ? AIN_RANGE_AUTO : ain_get_range(ain);
        editor.ain_nplc = ain_get_nplc(ain);
        // the longest average
        ain_set_nplc(ain, AIN_NPLC_MAX);
        return ain_set_range(ain, value) && set_level(levels[0]);
    }

    uint8_t aout = channel - CHANNEL_AOUT1;
    if (!aout_is_dac7760(aout)) {
        return set_level(levels[0]);
    }
    editor.aout_mode = aout_get_mode(aout);
    editor.aout_voltage_range = aout_get_voltage_range(aout);
    editor.aout_current_range = aout_get_current_range(aout);
    // the output is on once it has the range and the level
    bool ok = aout_set_output_enabled(aout, false);
    if (is_current_mode(value)) {
        ok &= aout_set_mode(aout, AOUT_MODE_CURRENT);
        ok &= aout_set_current_range(aout, get_mode_range(value));
    } else {
        ok &= aout_set_mode(aout, AOUT_MODE_VOLTAGE);
        ok &= aout_set_voltage_range(aout, get_mode_range(value));
    }
    return ok && set_level(levels[0]) && aout_set_output_enabled(aout, true);
}

bool cal_is_active(void) {
    return editor.active;
}

void cal_stop(void) {
    deselect();
    memset(&editor, 0, sizeof(editor));
    editor.channel = NO_CHANNEL;
}

bb3_scpi_error_t cal_set_mode(bool enable) {
    bb3_scpi_error_t err = bb3_trigger_check_calibration_mode();
    if (err) {
        return err;
    }
    if (enable == editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    if (enable) {
        editor.active = true;
    } else {
        cal_stop();
    }
    return 0;
}

bb3_scpi_error_t cal_select_value(uint8_t channel, int32_t value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (value == CAL_VALUE_NONE) {
        deselect();
        return 0;
    }
    if (value < 0 || value >= cal_get_num_values(channel)) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    // the levels are not set while the function generator drives the outputs
    bb3_scpi_error_t err = bb3_trigger_check_calibration_mode();
    if (err) {
        return err;
    }
    deselect();
    if (!select_value(channel, (uint8_t)value)) {
        deselect();
        return BB3_SCPI_ERROR_HARDWARE_ERROR;
    }
    return 0;
}

int32_t cal_get_selected_value(uint8_t channel) {
    return editor.channel == channel ? editor.value : CAL_VALUE_NONE;
}

// A command for the points of the selected value.
static bb3_scpi_error_t check_selected(uint8_t channel) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    return editor.channel == channel ? 0 : BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
}

bb3_scpi_error_t cal_set_point_level(uint8_t channel, int32_t point, float level) {
    bb3_scpi_error_t err = check_selected(channel);
    if (err) {
        return err;
    }
    if (point < 1 || point > 2) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    float min, max;
    get_level_limits(channel, editor.value, &min, &max);
    // the limits as numbers of a SCPI command, e.g. 0.024
    if (!(level >= min - 1E-6f && level <= max + 1E-6f)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    draft_t *draft = &editor.drafts[get_conf_index(channel, editor.value)];
    if (!draft->edited) {
        // both points are set again
        float levels[2], values[2];
        cal_get_points(channel, editor.value, levels, values);
        for (int i = 0; i < 2; i++) {
            draft->points[i].level = levels[i];
            draft->points[i].value = NAN;
        }
        draft->edited = true;
    }
    editor.point = (int8_t)(point - 1);
    draft->points[editor.point].level = level;
    draft->points[editor.point].value = NAN;
    return set_level(level) ? 0 : BB3_SCPI_ERROR_HARDWARE_ERROR;
}

float cal_get_point_level(uint8_t channel) {
    return editor.channel == channel ? editor.level : NAN;
}

bb3_scpi_error_t cal_set_point_data(uint8_t channel, bool has_value, float value) {
    bb3_scpi_error_t err = check_selected(channel);
    if (err) {
        return err;
    }
    if (editor.point == -1) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    if (is_ain(channel)) {
        // the module measures the value, not calibrated while calibrating
        if (has_value) {
            return BB3_SCPI_ERROR_PARAMETER_NOT_ALLOWED;
        }
        value = cal_get_measured_value(channel);
        if (isnan(value)) {
            return BB3_SCPI_ERROR_DATA_CORRUPT;
        }
    } else if (!has_value) {
        return BB3_SCPI_ERROR_MISSING_PARAMETER;
    }
    editor.drafts[get_conf_index(channel, editor.value)].points[editor.point].value = value;
    return 0;
}

bb3_scpi_error_t cal_delete_points(uint8_t channel, uint8_t value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    editor.drafts[get_conf_index(channel, value)].edited = false;
    if (cal_get_selected_value(channel) == value) {
        editor.point = -1;
    }
    return 0;
}

float cal_get_measured_value(uint8_t channel) {
    return is_ain(channel) ? ain_get_value(channel - CHANNEL_AIN1) : NAN;
}

bb3_scpi_error_t cal_set_remark(const char *remark, uint16_t length) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (length > CAL_REMARK_MAX_LENGTH) {
        return BB3_SCPI_ERROR_TOO_MUCH_DATA;
    }
    memset(editor.remark, 0, sizeof(editor.remark));
    memcpy(editor.remark, remark, length);
    editor.remark_set = true;
    return 0;
}

const char *cal_get_new_remark(void) {
    return editor.remark;
}

bb3_scpi_error_t cal_save(void) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    // all the new points are checked before any of them is saved
    bool any = false;
    for (uint8_t i = 0; i < NUM_CONFS; i++) {
        const draft_t *draft = &editor.drafts[i];
        if (!draft->edited) {
            continue;
        }
        if (!is_complete(draft)) {
            return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
        }
        if (draft->points[0].level == draft->points[1].level || draft->points[0].value == draft->points[1].value) {
            return BB3_SCPI_ERROR_INVALID_CAL_DATA;
        }
        any = true;
    }
    if (!any || !editor.remark_set) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    bool ok = true;
    uint32_t date = bb3_datetime_now();
    for (uint8_t i = 0; i < NUM_CONFS; i++) {
        draft_t *draft = &editor.drafts[i];
        if (!draft->edited) {
            continue;
        }
        cal_conf_t *conf = &confs[i];
        for (int j = 0; j < 2; j++) {
            // AOUT: uncal is the value set, cal the measured output; AIN: uncal
            // is the applied input, cal the measured value
            conf->points[j].uncal = draft->points[j].level;
            conf->points[j].cal = draft->points[j].value;
        }
        conf->date = date;
        memcpy(conf->remark, editor.remark, sizeof(conf->remark));
        conf->valid = true;
        conf->enabled = true;
        ok &= save_conf(i);
        draft->edited = false;
    }
    for (uint8_t aout = 0; aout < AOUT_NUM_CHANNELS; aout++) {
        update_channel(CHANNEL_AOUT1 + aout);
    }
    editor.point = -1;
    return ok ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// Saved calibration

cal_value_state_t cal_get_value_state(uint8_t channel, uint8_t value) {
    uint8_t conf_index = get_conf_index(channel, value);
    if (is_complete(&editor.drafts[conf_index])) {
        return CAL_VALUE_STATE_NEW;
    }
    const cal_conf_t *conf = &confs[conf_index];
    return !conf->valid ? CAL_VALUE_STATE_NOT_CALIBRATED : conf->enabled ? CAL_VALUE_STATE_CALIBRATED : CAL_VALUE_STATE_NOT_USED;
}

const char *cal_get_remark(uint8_t channel, uint8_t value) {
    return confs[get_conf_index(channel, value)].remark;
}

uint32_t cal_get_date(uint8_t channel, uint8_t value) {
    return confs[get_conf_index(channel, value)].date;
}

// Any of the values is used.
bool cal_get_state(uint8_t channel) {
    for (uint8_t value = 0; value < cal_get_num_values(channel); value++) {
        const cal_conf_t *conf = &confs[get_conf_index(channel, value)];
        if (conf->valid && conf->enabled) {
            return true;
        }
    }
    return false;
}

bb3_scpi_error_t cal_set_state(uint8_t channel, bool enable) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    bool valid = false;
    bool changed = false;
    bool ok = true;
    for (uint8_t value = 0; value < cal_get_num_values(channel); value++) {
        uint8_t conf_index = get_conf_index(channel, value);
        cal_conf_t *conf = &confs[conf_index];
        if (!conf->valid) {
            continue;
        }
        valid = true;
        if (conf->enabled != enable) {
            conf->enabled = enable;
            ok &= save_conf(conf_index);
            changed = true;
        }
    }
    if (!valid) {
        return BB3_SCPI_ERROR_CAL_PARAMS_MISSING;
    }
    if (!changed) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    update_channel(channel);
    return ok ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

bb3_scpi_error_t cal_clear(uint8_t channel) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    bool ok = true;
    for (uint8_t value = 0; value < cal_get_num_values(channel); value++) {
        uint8_t conf_index = get_conf_index(channel, value);
        memset(&confs[conf_index], 0, sizeof(cal_conf_t));
        ok &= save_conf(conf_index);
    }
    update_channel(channel);
    return ok ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// DIAGnostic:CALibration? lines, as in BB3: the calibration of the mode and the
// range the channel works with

static void point_line(cal_line_t line, void *ctx, const char *prefix, int point, const char *name, float value) {
    char number[24];
    bb3_format_f(number, sizeof(number), value);
    char text[64];
    snprintf(text, sizeof(text), "%s_point%d_%s=%s", prefix, point, name, number);
    line(ctx, text);
}

// seconds since 1970 to the date
static void break_date(uint32_t time, int *year, int *month, int *day) {
    // days to civil date (Howard Hinnant)
    int32_t z = (int32_t)(time / 86400U) + 719468;
    int32_t era = z / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int32_t y = (int32_t)yoe + era * 400;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153;
    *day = (int)(doy - (153 * mp + 2) / 5 + 1);
    *month = (int)(mp < 10 ? mp + 3 : mp - 9);
    *year = (int)(y + (*month <= 2));
}

void cal_diag_lines(uint8_t channel, cal_line_t line, void *ctx) {
    uint8_t value = cal_get_current_value(channel);
    const cal_conf_t *conf = &confs[get_conf_index(channel, value)];

    char text[64];
    int year = 0, month = 0, day = 0;
    if (conf->date) {
        break_date(conf->date, &year, &month, &day);
    }
    snprintf(text, sizeof(text), "remark=%04d-%02d-%02d %s", year, month, day, conf->remark);
    line(ctx, text);

    for (int i = 0; i < 2; i++) {
        bool voltage = i == 0;
        const char *prefix = voltage ? "u" : "i";
        bool exists = conf->valid && voltage == is_voltage(channel, value);
        snprintf(text, sizeof(text), "%s_cal_params_exists=%d", prefix, exists ? 1 : 0);
        line(ctx, text);
        if (exists) {
            for (int point = 0; point < 2; point++) {
                point_line(line, ctx, prefix, point + 1, "dac", conf->points[point].uncal);
                point_line(line, ctx, prefix, point + 1, "data", conf->points[point].cal);
            }
        }
    }
}
