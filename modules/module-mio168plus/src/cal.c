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
// Calibration, as in BB3 MIO168 (dib-mio168.cpp and psu/calibration.cpp in
// modular-psu-firmware), but done and stored on the module.
//
// Calibrations (two points each):
//   AIN1 .. AIN4: one per range
//   AOUT1, AOUT2: one per voltage range (4) and per current range (3)
//   AOUT3, AOUT4: one
//
// Procedure, on the selected channel: CALibration ON, the points, then
// CALibration:REMark and CALibration:SAVE. The points are set in one of two
// ways (see "Calibration procedure" below):
// - by the level, as the BB3+ calibration pages do: CALibration:VALue and
//   CALibration:POINt commands;
// - by the point number, as the BB3 SCPI commands: for both points
//   CALibration:VOLTage|CURRent:LEVel <point>,<value> and
//     AOUT: the output is set to the value (not calibrated), the measured
//           output is entered with CALibration:VOLTage|CURRent[:DATA]
//     AIN: the value is applied to the input, CALibration:VOLTage|CURRent:
//          MEASure? reads it (not calibrated).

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

static uint8_t get_aout_conf_index(uint8_t aout, uint8_t mode, uint8_t range) {
    if (!aout_is_dac7760(aout)) {
        return NUM_AIN_CONFS + AOUT_NUM_DAC7760_CHANNELS * NUM_DAC7760_CONFS + (aout - AOUT_NUM_DAC7760_CHANNELS);
    }
    return NUM_AIN_CONFS + aout * NUM_DAC7760_CONFS + (mode == AOUT_MODE_VOLTAGE ? range : AOUT_NUM_VOLTAGE_RANGES + range);
}

// the calibration of the AIN channel (0 .. 3) range
static const cal_conf_t *get_ain_conf(uint8_t ain, uint8_t range) {
    return &confs[get_ain_conf_index(ain, range)];
}

// the calibration of the AOUT channel (0 .. 3) source mode (AOUT_MODE_...) and
// range (AOUT3, AOUT4: mode and range are ignored)
static const cal_conf_t *get_aout_conf(uint8_t aout, uint8_t mode, uint8_t range) {
    return &confs[get_aout_conf_index(aout, mode, range)];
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

float cal_ain_value(uint8_t ain, uint8_t range, float value) {
    if (cal_is_calibrating(true, ain)) {
        return value;
    }
    float scale, offset;
    get_linear(get_ain_conf(ain, range), &scale, &offset);
    return value * scale + offset;
}

void cal_aout_linear(uint8_t aout, uint8_t mode, uint8_t range, float *scale, float *offset) {
    if (cal_is_calibrating(false, aout)) {
        *scale = 1.0f;
        *offset = 0;
        return;
    }
    get_linear(get_aout_conf(aout, mode, range), scale, offset);
}

float cal_aout_value(uint8_t aout, uint8_t mode, uint8_t range, float value) {
    float scale, offset;
    cal_aout_linear(aout, mode, range, &scale, &offset);
    return value * scale + offset;
}

////////////////////////////////////////////////////////////////////////////////
// Channels

typedef struct {
    bool is_ain;
    uint8_t index; // AIN or AOUT channel index
    bool is_voltage;
    uint8_t conf_index;
} channel_info_t;

bool cal_is_analog_channel(uint8_t channel) {
    return (channel >= CHANNEL_AIN1 && channel < CHANNEL_AIN1 + AIN_NUM_CHANNELS) ||
        (channel >= CHANNEL_AOUT1 && channel < CHANNEL_AOUT1 + AOUT_NUM_CHANNELS);
}

// Analog input or output channel with its calibration of the current mode
// and range, false if not.
static bool get_channel_info(uint8_t channel, channel_info_t *info) {
    if (channel >= CHANNEL_AIN1 && channel < CHANNEL_AIN1 + AIN_NUM_CHANNELS) {
        uint8_t ain = channel - CHANNEL_AIN1;
        uint8_t range = ain_get_range(ain);
        if (!ain_is_afe_present() || range == AIN_RANGE_NOT_SET) {
            return false;
        }
        info->is_ain = true;
        info->index = ain;
        info->is_voltage = !ain_is_current(ain);
        info->conf_index = get_ain_conf_index(ain, range);
        return true;
    }

    if (channel >= CHANNEL_AOUT1 && channel < CHANNEL_AOUT1 + AOUT_NUM_CHANNELS) {
        uint8_t aout = channel - CHANNEL_AOUT1;
        uint8_t mode = aout_get_mode(aout);
        uint8_t range = mode == AOUT_MODE_VOLTAGE ? aout_get_voltage_range(aout) : aout_get_current_range(aout);
        info->is_ain = false;
        info->index = aout;
        info->is_voltage = mode == AOUT_MODE_VOLTAGE;
        info->conf_index = get_aout_conf_index(aout, mode, range);
        return true;
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////
// Calibration procedure (BB3 CalibrationEditor and ChSettingsCalibrationEditPage
// for a module channel, two points)
//
// The points start from the saved calibration of the channel's mode and
// range, or from the default points (AOUT, as in BB3) if there is none. They
// are edited in two ways:
// - by the point number (BB3 SCPI): CALibration:VOLTage|CURRent:LEVel
//   <point>,<level>, then CALibration:VOLTage|CURRent[:DATA] <measured> (AOUT)
//   or CALibration:VOLTage|CURRent:MEASure? (AIN). The first of these commands
//   starts from no points, as in BB3.
// - by the level (the BB3+ calibration pages): CALibration:POINt:LEVel sets
//   the level (the output for AOUT, the input value applied for AIN),
//   CALibration:POINt:DATA adds the point at the level or replaces it (AOUT:
//   with the measured value, AIN: the module measures it),
//   CALibration:POINt:DELete deletes it. The points are kept sorted by the
//   level.

typedef struct {
    float level;
    float value;
    bool value_set;
} point_t;

static struct {
    bool active;
    uint8_t channel;
    channel_info_t info;

    point_t points[2];
    uint8_t num_points;
    // the point of the last CALibration:VOLTage|CURRent:LEVel, -1 if none
    int current_point;
    // the points were changed (CALibration:SAVE needs it)
    bool changed;
    // CALibration:POINt:LEVel
    float level;

    bool remark_set;
    char remark[CAL_REMARK_MAX_LENGTH + 1];

    // restored when stopped
    bool ain_auto_range;
    float ain_nplc;
} editor;

// default points of the analog outputs, as in BB3 (dib-mio168.cpp
// getDefaultCalibrationPoints): DAC7760 by the voltage range, then by the
// current range; DAC7563
static const float aout_dac7760_default_points[AOUT_NUM_VOLTAGE_RANGES + AOUT_NUM_CURRENT_RANGES][2] = {
    { 0.1f, 4.9f },
    { 0.1f, 9.9f },
    { -4.9f, 4.9f },
    { -9.9f, 9.9f },
    { 5E-3f, 19E-3f },
    { 1E-3f, 19E-3f },
    { 1E-3f, 23E-3f },
};
static const float aout_dac7563_default_points[2] = { -9.9f, 9.9f };

// level limits of the channel
static void get_level_limits(const channel_info_t *info, float *min, float *max) {
    if (info->is_ain) {
        *max = ain_get_full_scale(info->index, ain_get_range(info->index));
        *min = -*max;
    } else if (info->is_voltage) {
        aout_get_voltage_limits(info->index, min, max);
    } else {
        aout_get_current_limits(info->index, min, max);
    }
}

// U+00B1 in UTF-8
#define PLUS_MINUS "\xc2\xb1"

// "Voltage [<range>]" or "Current [<range>]", the range as in the module
// pages, the numbers as "%g" (bb3_format_g)
bool cal_get_value_name(uint8_t channel, char *name, size_t size) {
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return false;
    }

    const char *kind = info.is_voltage ? "Voltage" : "Current";
    char a[16], b[16];
    if (info.is_ain) {
        // the full scale of the range (ain_get_full_scale) is the level limit
        float nominal = ain_get_nominal_range(info.index, ain_get_range(info.index));
        if (nominal < 1) {
            bb3_format_g(a, sizeof(a), nominal * 1000);
            snprintf(name, size, "%s [" PLUS_MINUS "%s m%s]", kind, a, info.is_voltage ? "V" : "A");
        } else {
            bb3_format_g(a, sizeof(a), nominal);
            snprintf(name, size, "%s [" PLUS_MINUS "%s %s]", kind, a, info.is_voltage ? "V" : "A");
        }
        return true;
    }

    float min, max;
    get_level_limits(&info, &min, &max);
    if (info.is_voltage) {
        bb3_format_g(b, sizeof(b), max);
        if (min == -max) {
            snprintf(name, size, "%s [" PLUS_MINUS "%s V]", kind, b);
        } else {
            bb3_format_g(a, sizeof(a), min);
            snprintf(name, size, "%s [%s - %s V]", kind, a, b);
        }
    } else {
        bb3_format_g(a, sizeof(a), min * 1000);
        bb3_format_g(b, sizeof(b), max * 1000);
        snprintf(name, size, "%s [%s - %s mA]", kind, a, b);
    }
    return true;
}

// resolution of the levels and values: a decade below a millionth of the
// range
static float get_resolution(const channel_info_t *info, float min, float max) {
    float resolution = (max - min) * 1E-6f;
    float decade = info->is_voltage ? 1E-5f : 1E-7f;
    while (decade * 10 <= resolution) {
        decade *= 10;
    }
    return decade;
}

bool cal_get_value_info(uint8_t channel, cal_value_info_t *info) {
    channel_info_t ch;
    if (!get_channel_info(channel, &ch)) {
        return false;
    }
    info->unit = ch.is_voltage ? "V" : "A";
    get_level_limits(&ch, &info->min, &info->max);
    info->resolution = get_resolution(&ch, info->min, info->max);
    info->max_points = 2;
    // the analog inputs measure the value themselves
    info->source = ch.is_ain ? CAL_SOURCE_MODULE : CAL_SOURCE_USER;
    info->mode = CAL_MODE_ANY;
    return true;
}

// Sets the output of the channel being calibrated to the level, not
// calibrated (nothing for an analog input: the level is applied to the
// input).
static bb3_scpi_error_t set_level_output(float level) {
    const channel_info_t *info = &editor.info;
    float min, max;
    get_level_limits(info, &min, &max);
    if (level < min - 1E-6f || level > max + 1E-6f) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    if (!info->is_ain) {
        bool ok = info->is_voltage ? aout_set_voltage(info->index, level) : aout_set_current(info->index, level);
        if (!ok) {
            return BB3_SCPI_ERROR_HARDWARE_ERROR;
        }
    }
    editor.level = level;
    return 0;
}

// the saved calibration, or the default points
static void init_points(void) {
    editor.num_points = 0;
    editor.current_point = -1;
    editor.changed = false;

    const cal_conf_t *conf = &confs[editor.info.conf_index];
    if (conf->valid) {
        for (int i = 0; i < 2; i++) {
            editor.points[i].level = conf->points[i].uncal;
            editor.points[i].value = conf->points[i].cal;
            editor.points[i].value_set = true;
        }
        editor.num_points = 2;
        return;
    }

    if (!editor.info.is_ain) {
        const float *defaults;
        if (aout_is_dac7760(editor.info.index)) {
            uint8_t range = editor.info.is_voltage ?
                aout_get_voltage_range(editor.info.index) :
                AOUT_NUM_VOLTAGE_RANGES + aout_get_current_range(editor.info.index);
            defaults = aout_dac7760_default_points[range];
        } else {
            defaults = aout_dac7563_default_points;
        }
        for (int i = 0; i < 2; i++) {
            editor.points[i].level = defaults[i];
            editor.points[i].value = defaults[i];
            editor.points[i].value_set = true;
        }
        editor.num_points = 2;
    }
}

static void editor_start(uint8_t channel, channel_info_t info) {
    memset(&editor, 0, sizeof(editor));
    editor.channel = channel;
    editor.info = info;
    editor.active = true;

    if (info.is_ain) {
        // the range in use is calibrated, auto range is off meanwhile; the
        // longest averaging, as in BB3
        editor.ain_auto_range = ain_is_auto_range(info.index);
        editor.ain_nplc = ain_get_nplc(info.index);
        ain_set_range(info.index, ain_get_range(info.index));
        ain_set_nplc(info.index, AIN_NPLC_MAX);
    } else if (aout_is_dac7760(info.index)) {
        aout_set_output_enabled(info.index, true);
    }

    init_points();

    // the level of the first point, else 0 (AIN) or the range minimum (the
    // output on at the range minimum, as in BB3)
    float min, max;
    get_level_limits(&info, &min, &max);
    float level = editor.num_points > 0 ? editor.points[0].level : info.is_ain ? 0 : min;
    set_level_output(level);
}

void cal_stop(void) {
    if (!editor.active) {
        return;
    }
    editor.active = false;

    const channel_info_t *info = &editor.info;
    if (info->is_ain) {
        if (editor.ain_auto_range) {
            ain_set_range(info->index, AIN_RANGE_AUTO);
        }
        ain_set_nplc(info->index, editor.ain_nplc);
    } else {
        // output off at the range minimum, as in BB3 (the calibration, if
        // any, is applied again)
        float min, max;
        get_level_limits(info, &min, &max);
        if (info->is_voltage) {
            aout_set_voltage(info->index, min);
        } else {
            aout_set_current(info->index, min);
        }
        if (aout_is_dac7760(info->index)) {
            aout_set_output_enabled(info->index, false);
        }
    }
}

bb3_scpi_error_t cal_set_mode(uint8_t channel, bool enable) {
    bb3_scpi_error_t err = bb3_trigger_check_calibration_mode();
    if (err) {
        return err;
    }

    if (enable == editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    if (!enable) {
        cal_stop();
        return 0;
    }

    if (!cal_is_analog_channel(channel)) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return BB3_SCPI_ERROR_HARDWARE_MISSING;
    }

    editor_start(channel, info);
    return 0;
}

bool cal_is_active(void) {
    return editor.active;
}

uint8_t cal_get_channel(void) {
    return editor.channel;
}

bool cal_is_calibrating(bool is_ain, uint8_t index) {
    return editor.active && editor.info.is_ain == is_ain && editor.info.index == index;
}

// CALibration:VOLTage|CURRent commands must match the calibrated value type
static bb3_scpi_error_t check_editor(bool voltage) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (editor.info.is_voltage != voltage) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    return 0;
}

bb3_scpi_error_t cal_set_level(bool voltage, int32_t point, float level) {
    bb3_scpi_error_t err = check_editor(voltage);
    if (err) {
        return err;
    }

    if (point < 1 || point > 2) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    err = set_level_output(level);
    if (err) {
        return err;
    }

    // the BB3 procedure starts from no points
    if (!editor.changed) {
        editor.num_points = 0;
        editor.changed = true;
    }
    while (editor.num_points < point) {
        editor.points[editor.num_points].value_set = false;
        editor.num_points++;
    }

    point_t *p = &editor.points[point - 1];
    p->level = level;
    p->value_set = false;
    editor.current_point = point - 1;
    return 0;
}

bb3_scpi_error_t cal_set_data(bool voltage, float value) {
    bb3_scpi_error_t err = check_editor(voltage);
    if (err) {
        return err;
    }
    // analog inputs measure the value themselves (MEASure?)
    if (editor.current_point == -1 || editor.info.is_ain) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    point_t *p = &editor.points[editor.current_point];
    p->value = value;
    p->value_set = true;
    editor.changed = true;
    return 0;
}

bb3_scpi_error_t cal_measure_data(bool voltage, bool *measured) {
    bb3_scpi_error_t err = check_editor(voltage);
    if (err) {
        return err;
    }
    if (editor.current_point == -1 || !editor.info.is_ain) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    // not calibrated while calibrating
    float value = ain_get_value(editor.info.index);
    if (isnan(value)) {
        *measured = false;
        return 0;
    }

    point_t *p = &editor.points[editor.current_point];
    p->value = value;
    p->value_set = true;
    editor.changed = true;
    *measured = true;
    return 0;
}

// One calibrated value per channel (its mode and range), value 0.
bb3_scpi_error_t cal_select_value(int32_t value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (value != 0) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    float min, max;
    get_level_limits(&editor.info, &min, &max);
    return set_level_output(editor.num_points > 0 ? editor.points[0].level : editor.info.is_ain ? 0 : min);
}

bb3_scpi_error_t cal_set_point_level(float level) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    return set_level_output(level);
}

float cal_get_point_level(void) {
    return editor.level;
}

// index of the point at the level, -1 if there is none
static int find_point(float level) {
    float min, max;
    get_level_limits(&editor.info, &min, &max);
    float tolerance = (max - min) * 1E-6f;
    for (int i = 0; i < editor.num_points; i++) {
        if (fabsf(editor.points[i].level - level) <= tolerance) {
            return i;
        }
    }
    return -1;
}

bb3_scpi_error_t cal_set_point_data(bool has_value, float value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    float measured;
    if (editor.info.is_ain) {
        // the module measures the value, not calibrated while calibrating
        if (has_value) {
            return BB3_SCPI_ERROR_PARAMETER_NOT_ALLOWED;
        }
        measured = ain_get_value(editor.info.index);
        if (isnan(measured)) {
            return BB3_SCPI_ERROR_DATA_CORRUPT;
        }
    } else {
        if (!has_value) {
            return BB3_SCPI_ERROR_MISSING_PARAMETER;
        }
        measured = value;
    }

    int i = find_point(editor.level);
    if (i == -1) {
        if (editor.num_points == 2) {
            return BB3_SCPI_ERROR_TOO_MUCH_DATA;
        }
        // sorted by the level
        i = editor.num_points;
        if (i > 0 && editor.points[0].level > editor.level) {
            editor.points[1] = editor.points[0];
            i = 0;
        }
        editor.num_points++;
        editor.points[i].level = editor.level;
    }

    editor.points[i].value = measured;
    editor.points[i].value_set = true;
    editor.current_point = -1;
    editor.changed = true;
    return 0;
}

bb3_scpi_error_t cal_delete_point(void) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    int i = find_point(editor.level);
    if (i == -1) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    if (i == 0 && editor.num_points == 2) {
        editor.points[0] = editor.points[1];
    }
    editor.num_points--;
    editor.current_point = -1;
    editor.changed = true;
    return 0;
}

int cal_get_points(uint8_t channel, float levels[2], float values[2]) {
    if (editor.active && editor.channel == channel) {
        for (int i = 0; i < editor.num_points; i++) {
            levels[i] = editor.points[i].level;
            values[i] = editor.points[i].value_set ? editor.points[i].value : NAN;
        }
        return editor.num_points;
    }

    const cal_conf_t *conf = cal_get_channel_conf(channel, NULL);
    if (!conf) {
        return -1;
    }
    if (!conf->valid) {
        return 0;
    }
    for (int i = 0; i < 2; i++) {
        levels[i] = conf->points[i].uncal;
        values[i] = conf->points[i].cal;
    }
    return 2;
}

float cal_get_measured_value(uint8_t channel) {
    channel_info_t info;
    if (!get_channel_info(channel, &info) || !info.is_ain) {
        return NAN;
    }
    return ain_get_value(info.index);
}

uint32_t cal_get_date(uint8_t channel) {
    const cal_conf_t *conf = cal_get_channel_conf(channel, NULL);
    return conf && conf->valid ? conf->date : 0;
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

const char *cal_get_remark(uint8_t channel) {
    // the remark being edited is of the channel in calibration
    if (editor.active && channel == editor.channel) {
        return editor.remark_set ? editor.remark : "";
    }
    const cal_conf_t *conf = cal_get_channel_conf(channel, NULL);
    return conf ? conf->remark : NULL;
}

bb3_scpi_error_t cal_save(void) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    // both points changed and the remark, as in BB3
    if (!editor.changed || editor.num_points != 2 || !editor.points[0].value_set || !editor.points[1].value_set) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    if (!editor.remark_set) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    if (editor.points[0].value == editor.points[1].value || editor.points[0].level == editor.points[1].level) {
        return BB3_SCPI_ERROR_INVALID_CAL_DATA;
    }

    cal_conf_t *conf = &confs[editor.info.conf_index];
    for (int i = 0; i < 2; i++) {
        // AOUT: uncal is the value set, cal the measured output; AIN: uncal
        // is the applied input, cal the measured value
        conf->points[i].uncal = editor.points[i].level;
        conf->points[i].cal = editor.points[i].value;
    }
    conf->date = bb3_datetime_now();
    memcpy(conf->remark, editor.remark, sizeof(conf->remark));
    conf->valid = true;
    conf->enabled = true;

    return save_conf(editor.info.conf_index) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

const cal_conf_t *cal_get_channel_conf(uint8_t channel, bool *is_voltage) {
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return NULL;
    }
    if (is_voltage) {
        *is_voltage = info.is_voltage;
    }
    return &confs[info.conf_index];
}

// The output is written again with the changed calibration.
static void refresh_aout(const channel_info_t *info) {
    if (info->is_ain) {
        return;
    }
    if (info->is_voltage) {
        aout_set_voltage(info->index, aout_get_voltage(info->index));
    } else {
        aout_set_current(info->index, aout_get_current(info->index));
    }
}

bb3_scpi_error_t cal_set_state(uint8_t channel, bool enable) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return BB3_SCPI_ERROR_HARDWARE_MISSING;
    }
    cal_conf_t *conf = &confs[info.conf_index];
    if (!conf->valid) {
        return BB3_SCPI_ERROR_CAL_PARAMS_MISSING;
    }
    if (conf->enabled == enable) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    conf->enabled = enable;
    refresh_aout(&info);
    return save_conf(info.conf_index) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

bb3_scpi_error_t cal_clear(uint8_t channel) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return BB3_SCPI_ERROR_HARDWARE_MISSING;
    }
    memset(&confs[info.conf_index], 0, sizeof(cal_conf_t));
    refresh_aout(&info);
    return save_conf(info.conf_index) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// DIAGnostic:CALibration? lines, as in BB3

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

bool cal_diag_lines(uint8_t channel, cal_line_t line, void *ctx) {
    char text[64];

    if (editor.active && editor.channel == channel) {
        if (editor.remark_set) {
            snprintf(text, sizeof(text), "remark=%s", editor.remark);
            line(ctx, text);
        }
        const char *prefix = editor.info.is_voltage ? "u" : "i";
        for (uint8_t i = 0; i < editor.num_points; i++) {
            if (editor.points[i].value_set) {
                point_line(line, ctx, prefix, i + 1, "dac", editor.points[i].level);
                point_line(line, ctx, prefix, i + 1, "data", editor.points[i].value);
            }
        }
        return true;
    }

    bool is_voltage;
    const cal_conf_t *conf = cal_get_channel_conf(channel, &is_voltage);
    if (!conf) {
        return false;
    }

    int year = 0, month = 0, day = 0;
    if (conf->date) {
        break_date(conf->date, &year, &month, &day);
    }
    snprintf(text, sizeof(text), "remark=%04d-%02d-%02d %s", year, month, day, conf->remark);
    line(ctx, text);

    for (int i = 0; i < 2; i++) {
        bool voltage = i == 0;
        const char *prefix = voltage ? "u" : "i";
        bool exists = conf->valid && voltage == is_voltage;
        snprintf(text, sizeof(text), "%s_cal_params_exists=%d", prefix, exists ? 1 : 0);
        line(ctx, text);
        if (exists) {
            for (int point = 0; point < 2; point++) {
                point_line(line, ctx, prefix, point + 1, "dac", conf->points[point].uncal);
                point_line(line, ctx, prefix, point + 1, "data", conf->points[point].cal);
            }
        }
    }

    return true;
}
