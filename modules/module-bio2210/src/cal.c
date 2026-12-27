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
// Calibration of the analog inputs and outputs, two points each, done and stored
// on the module.
//
// CALibration ON starts a calibration of the whole module. It takes any number of
// channels, one after the other:
//   CALibration:VALue 0 on a channel starts with this channel, the previous one
//   is restored;
//   for both points CALibration:POINt:LEVel <point>,<level>, then
//     AOUT: the output is set to the level (not calibrated), the measured output
//           is entered with CALibration:POINt:DATA <value>
//     AIN: the level is the value applied to the input, CALibration:POINt:DATA
//          reads the input (not calibrated).
// CALibration:REMark and CALibration:SAVE save all the channels with new points,
// CALibration OFF ends the calibration.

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

void cal_ain_linear(uint8_t ain, float *scale, float *offset) {
    get_channel_linear(ain, scale, offset);
}

void cal_aout_linear(uint8_t aout, float *scale, float *offset) {
    get_channel_linear(NUM_AIN + aout, scale, offset);
}

////////////////////////////////////////////////////////////////////////////////
// Channels: AIN1 .. AIN8, AOUT1 and AOUT2 have one calibrated value each

static bool is_ain(uint8_t channel) {
    return channel >= CHANNEL_AIN1 && channel < CHANNEL_AIN1 + NUM_AIN;
}

static bool is_aout(uint8_t channel) {
    return channel >= CHANNEL_AOUT1 && channel < CHANNEL_AOUT1 + NUM_AOUT;
}

// of a channel with a calibration
static uint8_t get_conf_index(uint8_t channel) {
    return is_ain(channel) ? channel - CHANNEL_AIN1 : NUM_AIN + channel - CHANNEL_AOUT1;
}

uint8_t cal_get_num_values(uint8_t channel) {
    return is_ain(channel) || is_aout(channel) ? 1 : 0;
}

uint8_t cal_get_current_value(uint8_t channel) {
    (void)channel;
    return 0;
}

// The input or the output works with the changed calibration.
static void update_channel(uint8_t channel) {
    if (is_ain(channel)) {
        ain_update(channel - CHANNEL_AIN1);
    } else {
        aout_update(channel - CHANNEL_AOUT1);
    }
}

static float get_max_level(uint8_t channel) {
    return is_ain(channel) ? ain_get_full_scale(channel - CHANNEL_AIN1) : AOUT_MAX;
}

static bool is_100v(uint8_t channel) {
    return is_ain(channel) && channel - CHANNEL_AIN1 < AIN_NUM_100V;
}

void cal_get_value_name(uint8_t channel, uint8_t value, char *name, size_t size) {
    (void)value;
    snprintf(name, size, "Voltage 0 - %d V", is_100v(channel) ? 100 : 10);
}

// of the levels and values
#define RESOLUTION 1E-4f

void cal_get_value_info(uint8_t channel, uint8_t value, cal_value_info_t *info) {
    (void)value;
    info->unit = "V";
    info->min = 0;
    info->max = get_max_level(channel);
    info->resolution = RESOLUTION;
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

    // CALibration:VALue, NO_CHANNEL if none
    uint8_t channel;
    // the point of the last CALibration:POINt:LEVel, -1 if none
    int8_t point;
    float level;

    bool remark_set;
    char remark[CAL_REMARK_MAX_LENGTH + 1];

    // settings of the selected analog input, restored after it
    float ain_nplc;
    bool is_ain_enabled;
    uint8_t fast_ain;
    ain_fast_t fast;
} editor = { .channel = NO_CHANNEL };

static bool is_calibrating(uint8_t conf_index) {
    return editor.channel != NO_CHANNEL && get_conf_index(editor.channel) == conf_index;
}

static bool is_complete(const draft_t *draft) {
    return draft->edited && !isnan(draft->points[0].value) && !isnan(draft->points[1].value);
}

static const float aout_default_levels[2] = { 0.1f, 9.9f };
static const float ain_10v_default_levels[2] = { 1, 9 };
// up to 50 V, a safe voltage
static const float ain_100v_default_levels[2] = { 5, 50 };

// The levels before the user sets them.
static void get_default_levels(uint8_t channel, float levels[2]) {
    const float *defaults =
        is_aout(channel) ? aout_default_levels :
        is_100v(channel) ? ain_100v_default_levels :
        ain_10v_default_levels;
    levels[0] = defaults[0];
    levels[1] = defaults[1];
}

// The new points, else the saved ones, else (while calibrating) the default levels.
// Returns the number of points.
int cal_get_points(uint8_t channel, uint8_t value, float levels[2], float values[2]) {
    (void)value;
    uint8_t conf_index = get_conf_index(channel);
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
    get_default_levels(channel, levels);
    values[0] = values[1] = NAN;
    return 2;
}

// AOUT: sets the output, not calibrated. AIN: the level is applied to the input.
static void set_level(float level) {
    if (is_aout(editor.channel)) {
        aout_set_voltage(editor.channel - CHANNEL_AOUT1, level);
    }
    editor.level = level;
}

// The selected channel is calibrated again and has its settings, an output is at 0 V.
static void deselect(void) {
    uint8_t channel = editor.channel;
    if (channel == NO_CHANNEL) {
        return;
    }
    editor.channel = NO_CHANNEL;
    editor.point = -1;

    if (is_ain(channel)) {
        uint8_t ain = channel - CHANNEL_AIN1;
        ain_set_nplc(ain, editor.ain_nplc);
        if (!editor.is_ain_enabled) {
            ain_set_enabled(ain_get_enabled() & ~(1 << ain));
        }
        if (editor.fast != AIN_FAST_OFF && ((ain_get_enabled() >> editor.fast_ain) & 1)) {
            ain_set_fast(editor.fast_ain, editor.fast);
        }
    } else {
        aout_set_voltage(channel - CHANNEL_AOUT1, 0);
    }
    update_channel(channel);
}

static void select_channel(uint8_t channel) {
    editor.channel = channel;
    editor.point = -1;

    if (is_ain(channel)) {
        uint8_t ain = channel - CHANNEL_AIN1;
        // the longest average
        editor.ain_nplc = ain_get_nplc(ain);
        ain_set_nplc(ain, AIN_NPLC_MAX);
        // measured as without the Fast ADC, of this input or of another one
        editor.fast = AIN_FAST_OFF;
        for (uint8_t i = 0; i < NUM_AIN; i++) {
            if (ain_get_fast(i) != AIN_FAST_OFF) {
                editor.fast_ain = i;
                editor.fast = ain_get_fast(i);
                ain_set_fast(i, AIN_FAST_OFF);
            }
        }
        editor.is_ain_enabled = (ain_get_enabled() >> ain) & 1;
        ain_set_enabled(ain_get_enabled() | 1 << ain);
    }
    // not calibrated from now on
    update_channel(channel);

    float levels[2], values[2];
    cal_get_points(channel, 0, levels, values);
    set_level(levels[0]);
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
    select_channel(channel);
    return 0;
}

int32_t cal_get_selected_value(uint8_t channel) {
    return editor.channel == channel ? 0 : CAL_VALUE_NONE;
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
    if (!(level >= 0 && level <= get_max_level(channel))) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    draft_t *draft = &editor.drafts[get_conf_index(channel)];
    if (!draft->edited) {
        // both points are set again
        float levels[2], values[2];
        cal_get_points(channel, 0, levels, values);
        for (int i = 0; i < 2; i++) {
            draft->points[i].level = levels[i];
            draft->points[i].value = NAN;
        }
        draft->edited = true;
    }
    editor.point = (int8_t)(point - 1);
    draft->points[editor.point].level = level;
    draft->points[editor.point].value = NAN;
    set_level(level);
    return 0;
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
    editor.drafts[get_conf_index(channel)].points[editor.point].value = value;
    return 0;
}

bb3_scpi_error_t cal_delete_points(uint8_t channel, uint8_t value) {
    (void)value;
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    editor.drafts[get_conf_index(channel)].edited = false;
    if (editor.channel == channel) {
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
    for (uint8_t channel = CHANNEL_AIN1; channel < CHANNEL_AOUT1 + NUM_AOUT; channel++) {
        uint8_t conf_index = get_conf_index(channel);
        draft_t *draft = &editor.drafts[conf_index];
        if (!draft->edited) {
            continue;
        }
        cal_conf_t *conf = &confs[conf_index];
        for (int i = 0; i < 2; i++) {
            // AOUT: uncal is the value set, cal the measured output; AIN: uncal
            // is the applied input, cal the measured value
            conf->points[i].uncal = draft->points[i].level;
            conf->points[i].cal = draft->points[i].value;
        }
        conf->date = date;
        memcpy(conf->remark, editor.remark, sizeof(conf->remark));
        conf->valid = true;
        conf->enabled = true;
        ok &= save_conf(conf_index);
        draft->edited = false;
        update_channel(channel);
    }
    editor.point = -1;
    return ok ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// Saved calibration

cal_value_state_t cal_get_value_state(uint8_t channel, uint8_t value) {
    (void)value;
    uint8_t conf_index = get_conf_index(channel);
    if (is_complete(&editor.drafts[conf_index])) {
        return CAL_VALUE_STATE_NEW;
    }
    const cal_conf_t *conf = &confs[conf_index];
    return !conf->valid ? CAL_VALUE_STATE_NOT_CALIBRATED : conf->enabled ? CAL_VALUE_STATE_CALIBRATED : CAL_VALUE_STATE_NOT_USED;
}

const char *cal_get_remark(uint8_t channel, uint8_t value) {
    (void)value;
    return confs[get_conf_index(channel)].remark;
}

uint32_t cal_get_date(uint8_t channel, uint8_t value) {
    (void)value;
    return confs[get_conf_index(channel)].date;
}

bool cal_get_state(uint8_t channel) {
    const cal_conf_t *conf = &confs[get_conf_index(channel)];
    return conf->valid && conf->enabled;
}

bb3_scpi_error_t cal_set_state(uint8_t channel, bool enable) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    uint8_t conf_index = get_conf_index(channel);
    cal_conf_t *conf = &confs[conf_index];
    if (!conf->valid) {
        return BB3_SCPI_ERROR_CAL_PARAMS_MISSING;
    }
    if (conf->enabled == enable) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    conf->enabled = enable;
    update_channel(channel);
    return save_conf(conf_index) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

bb3_scpi_error_t cal_clear(uint8_t channel) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    uint8_t conf_index = get_conf_index(channel);
    memset(&confs[conf_index], 0, sizeof(cal_conf_t));
    update_channel(channel);
    return save_conf(conf_index) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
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

void cal_diag_lines(uint8_t channel, cal_line_t line, void *ctx) {
    const cal_conf_t *conf = &confs[get_conf_index(channel)];

    char text[64];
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
}
