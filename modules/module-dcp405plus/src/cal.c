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

#include "channel.h"
#include "hw.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Calibration of the voltage and of both current ranges, two points each, done and
// stored on the module (EEPROM).
//
// CALibration ON starts the calibration, the output is off. It takes any number of the
// values, one after the other:
//   CALibration:VALue <value> starts with the value, the output is on;
//   for both points CALibration:POINt:LEVel <point>,<level> sets the output (not
//   calibrated) and CALibration:POINt:DATA <value> takes the measured value and the
//   value the module measures.
// CALibration:REMark and CALibration:SAVE save all the values with new points,
// CALibration OFF ends the calibration.

////////////////////////////////////////////////////////////////////////////////
// Remapping (BB3 calibration::remapValue and remapAdcValue): the line through
// the first and the last point. The field sample streams convert the readings
// with one line (channel_get_mon_transform), so a saved calibration with more
// points (CH_CAL_EDIT_MAX_POINTS) gives the same values everywhere.

float cal_remap_value(float value, const channel_cal_value_t *cal) {
    const channel_cal_point_t *p1 = &cal->points[0];
    const channel_cal_point_t *p2 = &cal->points[cal->num_points - 1];
    if (p1->value == p2->value) {
        return value;
    }
    return channel_remap(value, p1->value, p1->dac, p2->value, p2->dac);
}

float cal_remap_adc(float value, const channel_cal_value_t *cal) {
    const channel_cal_point_t *p1 = &cal->points[0];
    const channel_cal_point_t *p2 = &cal->points[cal->num_points - 1];
    if (p1->adc == p2->adc) {
        return value;
    }
    return channel_remap(value, p1->adc, p1->value, p2->adc, p2->value);
}

////////////////////////////////////////////////////////////////////////////////
// EEPROM record: header, channel_state.cal_conf, CRC

// The EEPROM area from 0 to CAL_EEPROM_ADDRESS is left free (e.g. for module
// identification read by BB3+ over SMBus).
#define CAL_EEPROM_ADDRESS 0x0400
#define CAL_RECORD_MAGIC 0xCA11
#define CAL_RECORD_VERSION 1

#define CAL_REMARK_INIT "Not calibrated"

typedef struct {
    uint16_t magic;
    uint8_t version;
    uint8_t flags; // bit 0: calibration enabled
} cal_record_header_t;

#define CAL_CONF_ADDRESS (CAL_EEPROM_ADDRESS + sizeof(cal_record_header_t))
#define CAL_CRC_ADDRESS (CAL_CONF_ADDRESS + sizeof(channel_cal_conf_t))

_Static_assert(CAL_CRC_ADDRESS + sizeof(uint16_t) <= HW_EEPROM_TEST_PAGE, "calibration record doesn't fit in the EEPROM");

static void clear_conf(void) {
    memset(&channel_state.cal_conf, 0, sizeof(channel_state.cal_conf));
    strcpy(channel_state.cal_conf.remark, CAL_REMARK_INIT);
}

// Returns the calibration enabled flag, false if there is no record.
static bool load_conf(void) {
    cal_record_header_t header;
    uint16_t crc;
    if (
        hw_eeprom_read(CAL_EEPROM_ADDRESS, &header, sizeof(header)) &&
        header.magic == CAL_RECORD_MAGIC && header.version == CAL_RECORD_VERSION &&
        hw_eeprom_read(CAL_CONF_ADDRESS, &channel_state.cal_conf, sizeof(channel_state.cal_conf)) &&
        hw_eeprom_read(CAL_CRC_ADDRESS, &crc, sizeof(crc)) &&
        crc == bb3_crc16(bb3_crc16(BB3_CRC16_INIT, &header, sizeof(header)), &channel_state.cal_conf, sizeof(channel_state.cal_conf))
    ) {
        channel_state.cal_conf.remark[CH_CALIBRATION_REMARK_MAX_LENGTH] = 0;
        for (int i = 0; i < CH_NUM_CAL_VALUES; i++) {
            if (channel_state.cal_conf.values[i].num_points > CH_MAX_CALIBRATION_POINTS) {
                channel_state.cal_conf.values[i].num_points = 0;
            }
        }
        return (header.flags & 1) != 0;
    }

    clear_conf();
    return false;
}

// enabled: the CAL:STATe saved with the calibration
static bool save_conf(bool enabled) {
    cal_record_header_t header = { CAL_RECORD_MAGIC, CAL_RECORD_VERSION, enabled ? 1 : 0 };
    uint16_t crc = bb3_crc16(bb3_crc16(BB3_CRC16_INIT, &header, sizeof(header)), &channel_state.cal_conf, sizeof(channel_state.cal_conf));
    return hw_eeprom_write(CAL_EEPROM_ADDRESS, &header, sizeof(header)) &&
        hw_eeprom_write(CAL_CONF_ADDRESS, &channel_state.cal_conf, sizeof(channel_state.cal_conf)) &&
        hw_eeprom_write(CAL_CRC_ADDRESS, &crc, sizeof(crc));
}

////////////////////////////////////////////////////////////////////////////////
// Calibrated values

static void value_get_range(uint8_t value, float *min, float *max) {
    if (value == CH_CAL_VALUE_U) {
        *min = channel_params.U_MIN;
        *max = channel_params.U_MAX;
    } else if (value == CH_CAL_VALUE_I_HIGH) {
        *min = channel_params.I_MIN;
        *max = channel_params.I_MAX;
    } else {
        *min = channel_params.I_MIN;
        *max = channel_params.I_LOW_RANGE_MAX;
    }
}

const char *cal_get_value_name(uint8_t value) {
    static const char *const names[CH_NUM_CAL_VALUES] = {
        [CH_CAL_VALUE_U] = "Voltage",
        [CH_CAL_VALUE_I_HIGH] = "Current 0 - 5 A",
        [CH_CAL_VALUE_I_LOW] = "Current 0 - 50 mA",
    };
    return names[value];
}

void cal_get_value_info(uint8_t value, cal_value_info_t *info) {
    bool voltage = value == CH_CAL_VALUE_U;
    info->unit = voltage ? "V" : "A";
    value_get_range(value, &info->min, &info->max);
    info->resolution =
        voltage ? channel_params.U_RESOLUTION_DURING_CALIBRATION :
        value == CH_CAL_VALUE_I_HIGH ? channel_params.I_RESOLUTION_DURING_CALIBRATION :
        channel_params.I_LOW_RESOLUTION_DURING_CALIBRATION;
    // the measured value is entered, the voltage in the CV mode and the
    // current in the CC mode
    info->source = CAL_SOURCE_USER;
    info->mode = voltage ? CAL_MODE_CV : CAL_MODE_CC;
}

////////////////////////////////////////////////////////////////////////////////
// Calibration in progress

// The new points of a value, used once they are saved. The value of a point is NAN
// until it is set.
typedef struct {
    bool edited; // there are new points
    channel_cal_point_t points[2];
} draft_t;

static struct {
    bool active;
    draft_t drafts[CH_NUM_CAL_VALUES];

    int8_t value; // CALibration:VALue, CH_CAL_VALUE_...
    // the point of the last CALibration:POINt:LEVel, -1 if none
    int8_t point;
    float level;

    bool remark_set;
    char remark[CH_CALIBRATION_REMARK_MAX_LENGTH + 1];

    // the channel settings changed by the calibration, restored when it stops
    bool cal_enabled;
    float u_set;
    float i_set;
    float u_limit;
    float i_limit_user;
    bool ovp_state;
    bool ocp_state;
    bool opp_state;
    uint8_t current_range_selection_mode;
} editor;

static void reset_editor(void) {
    memset(&editor, 0, sizeof(editor));
    editor.value = CAL_VALUE_NONE;
}

bool cal_is_active(void) {
    return editor.active;
}

static bool is_complete(const draft_t *draft) {
    return draft->edited && !isnan(draft->points[0].value) && !isnan(draft->points[1].value);
}

int cal_get_points(uint8_t value, float levels[2], float values[2]) {
    const draft_t *draft = &editor.drafts[value];
    if (draft->edited) {
        for (int i = 0; i < 2; i++) {
            levels[i] = draft->points[i].dac;
            values[i] = draft->points[i].value;
        }
        return 2;
    }

    const channel_cal_value_t *saved = &channel_state.cal_conf.values[value];
    if (saved->num_points > 1) {
        // the points of the line, see Remapping
        for (int i = 0; i < 2; i++) {
            const channel_cal_point_t *point = &saved->points[i == 0 ? 0 : saved->num_points - 1];
            levels[i] = point->dac;
            values[i] = point->value;
        }
        return 2;
    }

    if (!editor.active) {
        return 0;
    }
    const float *defaults =
        value == CH_CAL_VALUE_U ? channel_params.U_CAL_POINTS :
        value == CH_CAL_VALUE_I_HIGH ? channel_params.I_CAL_POINTS :
        channel_params.I_LOW_RANGE_CAL_POINTS;
    for (int i = 0; i < 2; i++) {
        levels[i] = defaults[i];
        values[i] = NAN;
    }
    return 2;
}

// The output for the level of the value (not calibrated).
static void set_level(uint8_t value, float level) {
    if (value == CH_CAL_VALUE_U) {
        channel_set_voltage(level);
        channel_set_current(channel_params.U_CAL_I_SET);
    } else if (value == CH_CAL_VALUE_I_HIGH) {
        channel_set_current(level);
        channel_set_voltage(channel_params.I_CAL_U_SET);
    } else {
        // prevent false power fault detection (BB3 #275)
        channel_set_current(0.015f);
        channel_set_voltage(channel_params.I_LOW_RANGE_CAL_U_SET);
        channel_set_current(level);
    }
    editor.level = level;
}

void cal_on_output_disabled(void) {
    if (editor.value == CAL_VALUE_NONE) {
        return;
    }
    editor.value = CAL_VALUE_NONE;
    editor.point = -1;
    channel_set_voltage(channel_params.U_MIN);
    channel_set_current(channel_params.I_MIN);
}

// The output is on only while a value is selected.
static void deselect(void) {
    if (editor.value != CAL_VALUE_NONE) {
        channel_output_enable(false);
        // the inhibited output is off already
        cal_on_output_disabled();
    }
}

static void start(void) {
    channel_output_enable(false);

    editor.cal_enabled = channel_state.cal_enabled;
    editor.u_set = channel_state.u_set;
    editor.i_set = channel_state.i_set;
    editor.u_limit = channel_state.u_limit;
    editor.i_limit_user = channel_state.i_limit_user;
    editor.ovp_state = channel_state.ovp.state;
    editor.ocp_state = channel_state.ocp.state;
    editor.opp_state = channel_state.opp.state;
    editor.current_range_selection_mode = channel_state.current_range_selection_mode;
    editor.active = true;

    channel_set_voltage(channel_params.U_MIN);
    channel_set_current(channel_params.I_MIN);
    channel_set_ovp_state(false);
    channel_set_ocp_state(false);
    channel_set_opp_state(false);
    channel_set_calibration_enabled(false);
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CALI, true);
}

void cal_stop(void) {
    if (!editor.active) {
        return;
    }
    deselect();
    editor.active = false;

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CALI, false);
    channel_set_calibration_enabled(editor.cal_enabled);

    // the range selection first (ALWAYS_LOW limits the current)
    channel_set_current_range_selection_mode(editor.current_range_selection_mode);
    channel_set_voltage_limit(editor.u_limit);
    channel_set_current_limit(editor.i_limit_user);
    channel_set_voltage(editor.u_set);
    channel_set_current(editor.i_set);
    channel_set_ovp_state(editor.ovp_state);
    channel_set_ocp_state(editor.ocp_state);
    channel_set_opp_state(editor.opp_state);

    reset_editor();
}

////////////////////////////////////////////////////////////////////////////////
// SCPI commands, return 0 or the SCPI error

bb3_scpi_error_t cal_set_mode(bool enable) {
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
    // the programmed value would come from the input, not from the
    // calibration levels
    if (channel_state.rprog != CH_RPROG_OFF) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }
    start();
    return 0;
}

bb3_scpi_error_t cal_select_value(int32_t value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (value == CAL_VALUE_NONE) {
        deselect();
        return 0;
    }
    if (value < 0 || value >= CH_NUM_CAL_VALUES) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    // the trigger controls the output
    bb3_scpi_error_t err = bb3_trigger_check_calibration_mode();
    if (err) {
        return err;
    }

    deselect();

    bool low_range = value == CH_CAL_VALUE_I_LOW;
    channel_set_current_range(low_range ? CH_CURRENT_RANGE_LOW : CH_CURRENT_RANGE_HIGH);
    channel_set_current_range_selection_mode(low_range ? CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW : CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH);

    float levels[2], values[2];
    cal_get_points((uint8_t)value, levels, values);
    set_level((uint8_t)value, levels[0]);

    editor.value = (int8_t)value;
    editor.point = -1;
    err = channel_output_enable(true);
    if (err) {
        cal_on_output_disabled();
    }
    return err;
}

int32_t cal_get_selected_value(void) {
    return editor.value;
}

// A command for the points of the selected value.
static bb3_scpi_error_t check_selected(void) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    return editor.value == CAL_VALUE_NONE ? BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS : 0;
}

bb3_scpi_error_t cal_set_point_level(int32_t point, float level) {
    bb3_scpi_error_t err = check_selected();
    if (err) {
        return err;
    }
    if (point < 1 || point > 2) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    uint8_t value = (uint8_t)editor.value;
    float min, max;
    value_get_range(value, &min, &max);
    if (!(level >= min && level <= max)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    draft_t *draft = &editor.drafts[value];
    if (!draft->edited) {
        // both points are set again
        float levels[2], values[2];
        cal_get_points(value, levels, values);
        for (int i = 0; i < 2; i++) {
            draft->points[i].dac = levels[i];
            draft->points[i].value = NAN;
        }
        draft->edited = true;
    }
    editor.point = (int8_t)(point - 1);
    draft->points[editor.point].dac = level;
    draft->points[editor.point].value = NAN;
    set_level(value, level);
    return 0;
}

float cal_get_point_level(void) {
    return editor.value == CAL_VALUE_NONE ? NAN : editor.level;
}

// The measured value and the ADC value of the module are within the tolerance
// of the level (BB3 calibration::Value::checkValueAndAdc, of the value range).
static bool check_value_and_adc(uint8_t value, float level, float data, float adc) {
    float min, max;
    value_get_range(value, &min, &max);
    float allowed_diff = (max - min) * channel_params.CALIBRATION_DATA_TOLERANCE_PERCENT / 100.0f;
    return fabsf(level - data) <= allowed_diff && fabsf(level - adc) <= allowed_diff;
}

bb3_scpi_error_t cal_set_point_data(float data) {
    bb3_scpi_error_t err = check_selected();
    if (err) {
        return err;
    }
    if (editor.point == -1) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    // the voltage is calibrated in the CV mode, the current in the CC mode
    uint8_t value = (uint8_t)editor.value;
    if (value == CH_CAL_VALUE_U ? !channel_state.cv_mode : !channel_state.cc_mode) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }

    channel_cal_point_t *point = &editor.drafts[value].points[editor.point];
    float adc = cal_get_measured_value();
    if (!check_value_and_adc(value, point->dac, data, adc)) {
        return CH_ERROR_CAL_VALUE_OUT_OF_RANGE;
    }
    point->value = data;
    point->adc = adc;
    return 0;
}

bb3_scpi_error_t cal_delete_points(uint8_t value) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    editor.drafts[value].edited = false;
    if (editor.value == value) {
        editor.point = -1;
    }
    return 0;
}

float cal_get_measured_value(void) {
    return
        editor.value == CAL_VALUE_NONE ? NAN :
        editor.value == CH_CAL_VALUE_U ? channel_state.u_mon.last :
        channel_state.i_mon.last;
}

bb3_scpi_error_t cal_set_remark(const char *remark, uint16_t length) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (length > CH_CALIBRATION_REMARK_MAX_LENGTH) {
        return BB3_SCPI_ERROR_TOO_MUCH_DATA;
    }
    memset(editor.remark, 0, sizeof(editor.remark));
    memcpy(editor.remark, remark, length);
    editor.remark_set = true;
    return 0;
}

bb3_scpi_error_t cal_save(void) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    // all the new points are checked before any of them is saved
    bool any = false;
    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        const draft_t *draft = &editor.drafts[i];
        if (!draft->edited) {
            continue;
        }
        if (!is_complete(draft)) {
            return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
        }
        if (draft->points[0].dac == draft->points[1].dac || draft->points[0].value == draft->points[1].value) {
            return BB3_SCPI_ERROR_INVALID_CAL_DATA;
        }
        any = true;
    }
    if (!any || !editor.remark_set) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    channel_state.cal_conf.date = bb3_datetime_now();
    memcpy(channel_state.cal_conf.remark, editor.remark, sizeof(channel_state.cal_conf.remark));
    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        draft_t *draft = &editor.drafts[i];
        if (draft->edited) {
            channel_cal_value_t *saved = &channel_state.cal_conf.values[i];
            saved->num_points = 2;
            saved->points[0] = draft->points[0];
            saved->points[1] = draft->points[1];
            draft->edited = false;
        }
    }
    editor.point = -1;
    // used when the calibration stops
    editor.cal_enabled = true;
    return save_conf(true) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// Saved calibration

cal_value_state_t cal_get_value_state(uint8_t value) {
    if (is_complete(&editor.drafts[value])) {
        return CAL_VALUE_STATE_NEW;
    }
    if (channel_state.cal_conf.values[value].num_points < 2) {
        return CAL_VALUE_STATE_NOT_CALIBRATED;
    }
    return cal_get_state() ? CAL_VALUE_STATE_CALIBRATED : CAL_VALUE_STATE_NOT_USED;
}

const char *cal_get_remark(void) {
    return editor.active ? editor.remark : channel_state.cal_conf.remark;
}

uint32_t cal_get_date(void) {
    return channel_state.cal_conf.date;
}

bool cal_get_state(void) {
    return editor.active ? editor.cal_enabled : channel_state.cal_enabled;
}

bb3_scpi_error_t cal_set_state(bool enable) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    if (!channel_is_calibration_exists()) {
        return BB3_SCPI_ERROR_CAL_PARAMS_MISSING;
    }
    if (enable == channel_state.cal_enabled) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    channel_set_calibration_enabled(enable);
    return save_conf(enable) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

bb3_scpi_error_t cal_clear(void) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    channel_set_calibration_enabled(false);
    clear_conf();
    return save_conf(false) ? 0 : BB3_SCPI_ERROR_EXECUTION_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// DIAGnostic:CALibration? lines, as in BB3

static void point_lines(diag_line_t line, void *ctx, const char *prefix, int point, const channel_cal_point_t *p, bool adc) {
    char number[24];
    char text[64];

    bb3_format_f(number, sizeof(number), p->dac);
    snprintf(text, sizeof(text), "%s_point%d_dac=%s", prefix, point, number);
    line(ctx, text);

    bb3_format_f(number, sizeof(number), p->value);
    snprintf(text, sizeof(text), "%s_point%d_data=%s", prefix, point, number);
    line(ctx, text);

    if (adc) {
        bb3_format_f(number, sizeof(number), p->adc);
        snprintf(text, sizeof(text), "%s_point%d_adc=%s", prefix, point, number);
        line(ctx, text);
    }
}

static const char *value_prefix(uint8_t type) {
    return type == CH_CAL_VALUE_U ? "u" : type == CH_CAL_VALUE_I_HIGH ? "i_5A" : "i_50mA";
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

void cal_diag_lines(diag_line_t line, void *ctx) {
    char text[64];

    int year, month, day;
    break_date(channel_state.cal_conf.date, &year, &month, &day);
    snprintf(text, sizeof(text), "remark=%04d-%02d-%02d %s", year, month, day, channel_state.cal_conf.remark);
    line(ctx, text);

    for (uint8_t type = 0; type < CH_NUM_CAL_VALUES; type++) {
        const channel_cal_value_t *value = &channel_state.cal_conf.values[type];
        bool exists = value->num_points > 1;

        snprintf(text, sizeof(text), "%s_cal_params_exists=%d", value_prefix(type), exists ? 1 : 0);
        line(ctx, text);

        if (exists) {
            for (uint8_t i = 0; i < value->num_points; i++) {
                point_lines(line, ctx, value_prefix(type), i + 1, &value->points[i], !isnan(value->points[i].adc));
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

bool cal_init(void) {
    reset_editor();
    return load_conf();
}
