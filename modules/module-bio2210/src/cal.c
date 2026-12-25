/*
 * EEZ DIB BIO2210 firmware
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
#include "ain.h"
#include "aout.h"
#include "cal.h"
#include "eeprom.h"

////////////////////////////////////////////////////////////////////////////////
// Calibration of the analog inputs and outputs, two points each. It follows the
// procedure of the BB3 MIO168 (dib-mio168.cpp and psu/calibration.cpp in
// modular-psu-firmware), but it is done and stored on the module.
//
// Procedure, on the selected channel: CALibration ON, the points, then
// CALibration:REMark and CALibration:SAVE. The points are set in one of two
// ways (see "Calibration procedure" below):
// - by the level, as the BB3+ calibration pages do: CALibration:VALue and
//   CALibration:POINt commands;
// - by the point number, as the BB3 SCPI commands: for both points
//   CALibration:VOLTage:LEVel <point>,<value> and
//     AOUT: the output is set to the value (not calibrated), the measured
//           output is entered with CALibration:VOLTage[:DATA]
//     AIN: the value is applied to the input, CALibration:VOLTage:MEASure?
//          reads it (not calibrated).

////////////////////////////////////////////////////////////////////////////////
// Calibrations and their EEPROM records

#define NUM_CONFS (NUM_AIN + NUM_AOUT)

// AIN1 .. AIN8, AOUT1, AOUT2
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
_Static_assert(CAL_EEPROM_ADDRESS + NUM_CONFS * CAL_RECORD_SIZE <= EEPROM_TEST_PAGE, "calibration records don't fit in the EEPROM");

static bool load_conf(uint8_t index) {
    cal_record_t record;
    if (!eeprom_read(CAL_EEPROM_ADDRESS + index * CAL_RECORD_SIZE, &record, sizeof(record))) {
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

    return eeprom_write(CAL_EEPROM_ADDRESS + index * CAL_RECORD_SIZE, &record, sizeof(record));
}

void cal_init(void) {
    for (uint8_t i = 0; i < NUM_CONFS; i++) {
        if (!load_conf(i)) {
            memset(&confs[i], 0, sizeof(cal_conf_t));
        }
    }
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

static bool is_calibrating(uint8_t conf_index);

static void get_channel_linear(uint8_t conf_index, float *scale, float *offset) {
    if (is_calibrating(conf_index)) {
        *scale = 1.0f;
        *offset = 0;
        return;
    }
    get_linear(&confs[conf_index], scale, offset);
}

void cal_ain_linear(uint8_t ain, float *scale, float *offset) {
    get_channel_linear(ain, scale, offset);
}

void cal_aout_linear(uint8_t aout, float *scale, float *offset) {
    get_channel_linear(NUM_AIN + aout, scale, offset);
}

////////////////////////////////////////////////////////////////////////////////
// Channels

typedef struct {
    bool is_ain;
    uint8_t index; // AIN or AOUT channel index
    uint8_t conf_index;
} channel_info_t;

// Analog input or output channel, false if not.
static bool get_channel_info(uint8_t channel, channel_info_t *info) {
    if (channel >= CHANNEL_AIN1 && channel < CHANNEL_AIN1 + NUM_AIN) {
        info->is_ain = true;
        info->index = channel - CHANNEL_AIN1;
        info->conf_index = info->index;
        return true;
    }

    if (channel >= CHANNEL_AOUT1 && channel < CHANNEL_AOUT1 + NUM_AOUT) {
        info->is_ain = false;
        info->index = channel - CHANNEL_AOUT1;
        info->conf_index = NUM_AIN + info->index;
        return true;
    }

    return false;
}

bool cal_is_analog_channel(uint8_t channel) {
    channel_info_t info;
    return get_channel_info(channel, &info);
}

// The input or the output works with the changed calibration.
static void update_channel(const channel_info_t *info) {
    if (info->is_ain) {
        ain_update(info->index);
    } else {
        aout_update(info->index);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Calibration procedure (BB3 CalibrationEditor and ChSettingsCalibrationEditPage
// for a module channel, two points)
//
// The points start from the saved calibration of the channel, or from the
// default points (AOUT, as in BB3) if there is none. They are edited in two
// ways:
// - by the point number (BB3 SCPI): CALibration:VOLTage:LEVel <point>,<level>,
//   then CALibration:VOLTage[:DATA] <measured> (AOUT) or
//   CALibration:VOLTage:MEASure? (AIN). The first of these commands starts from
//   no points, as in BB3.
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
    // the point of the last CALibration:VOLTage:LEVel, -1 if none
    int current_point;
    // the points were changed (CALibration:SAVE needs it)
    bool changed;
    // CALibration:POINt:LEVel
    float level;

    bool remark_set;
    char remark[CAL_REMARK_MAX_LENGTH + 1];

    // restored when stopped
    float ain_nplc;
    bool is_ain_enabled;
    uint8_t fast_ain;
    ain_fast_t fast;
} editor;

static bool is_calibrating(uint8_t conf_index) {
    return editor.active && editor.info.conf_index == conf_index;
}

// default points of the analog outputs
static const float aout_default_points[2] = { 0.1f, 9.9f };

// level limits of the channel
static void get_level_limits(const channel_info_t *info, float *min, float *max) {
    *min = 0;
    *max = info->is_ain ? ain_get_full_scale(info->index) : AOUT_MAX;
}

bool cal_get_value_name(uint8_t channel, char *name, size_t size) {
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return false;
    }
    snprintf(name, size, "Voltage [0 - %d V]", info.is_ain && info.index < AIN_NUM_100V ? 100 : 10);
    return true;
}

// of the levels and values
#define RESOLUTION 1E-4f

bool cal_get_value_info(uint8_t channel, cal_value_info_t *info) {
    channel_info_t ch;
    if (!get_channel_info(channel, &ch)) {
        return false;
    }
    info->unit = "V";
    get_level_limits(&ch, &info->min, &info->max);
    info->resolution = RESOLUTION;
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
        aout_set_voltage(info->index, level);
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
        for (int i = 0; i < 2; i++) {
            editor.points[i].level = aout_default_points[i];
            editor.points[i].value = aout_default_points[i];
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
        // the longest average, as in BB3
        editor.ain_nplc = ain_get_nplc(info.index);
        ain_set_nplc(info.index, AIN_NPLC_MAX);
        // measured as without the Fast ADC, of this input or of another one
        for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
            if (ain_get_fast(ain) != AIN_FAST_OFF) {
                editor.fast_ain = ain;
                editor.fast = ain_get_fast(ain);
                ain_set_fast(ain, AIN_FAST_OFF);
            }
        }
        editor.is_ain_enabled = (ain_get_enabled() >> info.index) & 1;
        ain_set_enabled(ain_get_enabled() | 1 << info.index);
    }
    // not calibrated from now on
    update_channel(&info);

    init_points();

    set_level_output(editor.num_points > 0 ? editor.points[0].level : 0);
}

void cal_stop(void) {
    if (!editor.active) {
        return;
    }
    editor.active = false;

    const channel_info_t *info = &editor.info;
    if (info->is_ain) {
        ain_set_nplc(info->index, editor.ain_nplc);
        if (!editor.is_ain_enabled) {
            ain_set_enabled(ain_get_enabled() & ~(1 << info->index));
        }
        if (editor.fast != AIN_FAST_OFF && ((ain_get_enabled() >> editor.fast_ain) & 1)) {
            ain_set_fast(editor.fast_ain, editor.fast);
        }
    } else {
        // as in BB3
        aout_set_voltage(info->index, 0);
    }
    // the calibration, if any, is applied again
    update_channel(info);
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

    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    editor_start(channel, info);
    return 0;
}

bool cal_is_active(void) {
    return editor.active;
}

void cal_reload(void) {
    if (editor.active) {
        return;
    }
    cal_init();
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        ain_update(ain);
    }
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        aout_update(aout);
    }
}

uint8_t cal_get_channel(void) {
    return editor.channel;
}

bb3_scpi_error_t cal_set_level(int32_t point, float level) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    if (point < 1 || point > 2) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    bb3_scpi_error_t err = set_level_output(level);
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

bb3_scpi_error_t cal_set_data(float value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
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

bb3_scpi_error_t cal_measure_data(bool *measured) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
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

// One calibrated value per channel, value 0.
bb3_scpi_error_t cal_select_value(int32_t value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (value != 0) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    return set_level_output(editor.num_points > 0 ? editor.points[0].level : 0);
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

    const cal_conf_t *conf = cal_get_channel_conf(channel);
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
    const cal_conf_t *conf = cal_get_channel_conf(channel);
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
    const cal_conf_t *conf = cal_get_channel_conf(channel);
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

const cal_conf_t *cal_get_channel_conf(uint8_t channel) {
    channel_info_t info;
    return get_channel_info(channel, &info) ? &confs[info.conf_index] : NULL;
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
    update_channel(&info);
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
    update_channel(&info);
    return save_conf(info.conf_index) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// DIAGnostic:CALibration? lines, as in BB3

static void point_line(cal_line_t line, void *ctx, int point, const char *name, float value) {
    char number[24];
    bb3_format_f(number, sizeof(number), value);
    char text[64];
    snprintf(text, sizeof(text), "u_point%d_%s=%s", point, name, number);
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
        for (uint8_t i = 0; i < editor.num_points; i++) {
            if (editor.points[i].value_set) {
                point_line(line, ctx, i + 1, "dac", editor.points[i].level);
                point_line(line, ctx, i + 1, "data", editor.points[i].value);
            }
        }
        return true;
    }

    const cal_conf_t *conf = cal_get_channel_conf(channel);
    if (!conf) {
        return false;
    }

    int year = 0, month = 0, day = 0;
    if (conf->date) {
        break_date(conf->date, &year, &month, &day);
    }
    snprintf(text, sizeof(text), "remark=%04d-%02d-%02d %s", year, month, day, conf->remark);
    line(ctx, text);

    snprintf(text, sizeof(text), "u_cal_params_exists=%d", conf->valid ? 1 : 0);
    line(ctx, text);
    if (conf->valid) {
        for (int point = 0; point < 2; point++) {
            point_line(line, ctx, point + 1, "dac", conf->points[point].uncal);
            point_line(line, ctx, point + 1, "data", conf->points[point].cal);
        }
    }

    return true;
}
