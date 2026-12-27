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
// Calibration, as in BB3 (psu/calibration.cpp in modular-psu-firmware,
// CalibrationEditor) but done and stored on the module (EEPROM).
//
// Procedure (SCPI, on the selected channel): CALibration ON (the output must
// be enabled), then for the voltage and both current ranges the points (see
// "Calibration editor" below), then CALibration:REMark and CALibration:SAVE.
// BB3 procedure: CALibration:CURRent:RANGe HIGH|LOW selects the current range,
// for each point CALibration:VOLTage|CURRent:LEVel <point>,<value> sets the
// output (not calibrated) and CALibration:VOLTage|CURRent[:DATA] <measured
// value> sets the point.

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
// Calibration editor (BB3 CalibrationEditor, calibration::Value and
// ChSettingsCalibrationEditPage)
//
// The points of each value (voltage, current high and low range) start from
// the saved calibration, or from the default points if there is none. Only
// the values changed while calibrating are saved, the others keep their saved
// calibration.
//
// The points are edited in two ways:
// - by the point number (BB3 SCPI): CALibration:VOLTage|CURRent:LEVel
//   <point>,<level> and CALibration:VOLTage|CURRent[:DATA] <measured>. The
//   first of these commands on a value starts it from the default points, as
//   in BB3.
// - by the level (the BB3+ calibration pages): CALibration:VALue selects the
//   value, CALibration:POINt:LEVel sets the output, CALibration:POINt:DATA adds
//   the point at the level or replaces it, CALibration:POINt:DELete deletes it.
//   The points are kept sorted by the level.

typedef struct {
    uint8_t type; // CH_CAL_VALUE_...
    int8_t current_point_index; // -1 if no point is selected
    // the points were changed, CALibration:SAVE saves the value
    bool changed;
    bool is_point_set[CH_MAX_CALIBRATION_POINTS];
    channel_cal_value_t conf;
} cal_value_t;

static struct {
    bool active;
    cal_value_t values[CH_NUM_CAL_VALUES];
    uint8_t current_range_selected; // of the CALibration:CURRent commands
    uint8_t selected_value; // CH_CAL_VALUE_..., of the CALibration:POINt commands
    float level; // CALibration:POINt:LEVel
    bool remark_set;
    char remark[CH_CALIBRATION_REMARK_MAX_LENGTH + 1];

    // channel settings changed by the calibration, restored when it stops
    float u_set;
    float i_set;
    float u_limit;
    float i_limit_user;
    bool ovp_state;
    bool ocp_state;
    bool opp_state;
    uint8_t current_range_selection_mode;
} editor;

bool cal_is_active(void) {
    return editor.active;
}

static void value_get_range(uint8_t type, float *min, float *max) {
    if (type == CH_CAL_VALUE_U) {
        *min = channel_params.U_MIN;
        *max = channel_params.U_MAX;
    } else if (type == CH_CAL_VALUE_I_HIGH) {
        *min = channel_params.I_MIN;
        *max = channel_params.I_MAX;
    } else {
        *min = channel_params.I_MIN;
        *max = channel_params.I_LOW_RANGE_MAX;
    }
}

// resolution of the levels and the measured values while calibrating
static float value_get_resolution(uint8_t type) {
    if (type == CH_CAL_VALUE_U) {
        return channel_params.U_RESOLUTION_DURING_CALIBRATION;
    }
    if (type == CH_CAL_VALUE_I_HIGH) {
        return channel_params.I_RESOLUTION_DURING_CALIBRATION;
    }
    return channel_params.I_LOW_RESOLUTION_DURING_CALIBRATION;
}

// the default points
static void value_reset(cal_value_t *value) {
    value->current_point_index = -1;

    uint8_t num_points;
    const float *points;
    if (value->type == CH_CAL_VALUE_U) {
        num_points = channel_params.U_CAL_NUM_POINTS;
        points = channel_params.U_CAL_POINTS;
    } else if (value->type == CH_CAL_VALUE_I_HIGH) {
        num_points = channel_params.I_CAL_NUM_POINTS;
        points = channel_params.I_CAL_POINTS;
    } else {
        num_points = channel_params.I_LOW_RANGE_CAL_NUM_POINTS;
        points = channel_params.I_LOW_RANGE_CAL_POINTS;
    }

    value->conf.num_points = num_points;
    for (uint8_t i = 0; i < num_points; i++) {
        value->is_point_set[i] = true;
        value->conf.points[i].dac = points[i];
        value->conf.points[i].value = points[i];
        value->conf.points[i].adc = points[i];
    }
}

// the saved calibration, the default points if there is none (BB3
// CalibrationEditor::copyValuesFromChannel)
static void value_init(cal_value_t *value, uint8_t type) {
    memset(value, 0, sizeof(*value));
    value->type = type;

    const channel_cal_value_t *saved = &channel_state.cal_conf.values[type];
    if (saved->num_points > 1) {
        value->current_point_index = -1;
        value->conf = *saved;
        for (uint8_t i = 0; i < saved->num_points; i++) {
            value->is_point_set[i] = true;
        }
    } else {
        value_reset(value);
    }
}

static void value_set_current_point_index(cal_value_t *value, int index) {
    if (index < CH_MAX_CALIBRATION_POINTS) {
        value->current_point_index = (int8_t)index;
        while (index >= value->conf.num_points) {
            uint8_t n = value->conf.num_points;
            value->is_point_set[n] = false;
            value->conf.points[n].dac = 0;
            value->conf.points[n].value = 0;
            value->conf.points[n].adc = 0;
            value->conf.num_points++;
        }
    }
}

// The output for the level of the value (not calibrated).
static void set_output(uint8_t type, float level) {
    if (type == CH_CAL_VALUE_U) {
        channel_set_voltage(level);
        channel_set_current(channel_params.U_CAL_I_SET);
    } else if (type == CH_CAL_VALUE_I_HIGH) {
        channel_set_current(level);
        channel_set_voltage(channel_params.I_CAL_U_SET);
    } else {
        // prevent false power fault detection (BB3 #275)
        channel_set_current(0.015f);
        channel_set_voltage(channel_params.I_LOW_RANGE_CAL_U_SET);
        channel_set_current(level);
    }
}

static void value_set_dac_value(cal_value_t *value, float dac) {
    if (value->current_point_index != -1) {
        value->conf.points[value->current_point_index].dac = dac;
    }
    set_output(value->type, dac);
}

// The measured value and the ADC value of the module are within the tolerance
// of the level (BB3 calibration::Value::checkValueAndAdc, of the value range).
static bool check_value_and_adc(uint8_t type, float level, float data, float adc) {
    float min, max;
    value_get_range(type, &min, &max);
    float allowed_diff = (max - min) * channel_params.CALIBRATION_DATA_TOLERANCE_PERCENT / 100.0f;
    return fabsf(level - data) <= allowed_diff && fabsf(level - adc) <= allowed_diff;
}

static bool value_is_calibrated(const cal_value_t *value) {
    for (uint8_t i = 0; i < value->conf.num_points; i++) {
        if (!value->is_point_set[i]) {
            return false;
        }
    }
    return true;
}

static cal_value_t *editor_current_value(void) {
    return &editor.values[editor.current_range_selected == CH_CURRENT_RANGE_LOW ? CH_CAL_VALUE_I_LOW : CH_CAL_VALUE_I_HIGH];
}

static void select_current_range(uint8_t range) {
    editor.current_range_selected = range;
    channel_set_current_range(range);
    channel_set_current_range_selection_mode(range == CH_CURRENT_RANGE_LOW ?
        CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW : CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH);
}

static void editor_start(void) {
    editor.u_set = channel_state.u_set;
    editor.i_set = channel_state.i_set;
    editor.u_limit = channel_state.u_limit;
    editor.i_limit_user = channel_state.i_limit_user;
    editor.ovp_state = channel_state.ovp.state;
    editor.ocp_state = channel_state.ocp.state;
    editor.opp_state = channel_state.opp.state;
    editor.current_range_selection_mode = channel_state.current_range_selection_mode;

    channel_output_enable(false);
    channel_set_voltage(channel_params.U_MIN);
    channel_set_current(channel_params.I_MIN);

    select_current_range(CH_CURRENT_RANGE_HIGH);

    editor.active = true;

    channel_set_ovp_state(false);
    channel_set_ocp_state(false);
    channel_set_opp_state(false);

    channel_set_calibration_enabled(false);
    channel_output_enable(true);
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CALI, true);

    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        value_init(&editor.values[i], i);
    }

    editor.selected_value = CH_CAL_VALUE_U;
    editor.level = editor.values[CH_CAL_VALUE_U].conf.points[0].dac;

    editor.remark_set = false;
    editor.remark[0] = 0;
}

void cal_stop(void) {
    if (!editor.active) {
        return;
    }

    editor.active = false;

    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CALI, false);

    if (channel_is_calibration_exists()) {
        channel_set_calibration_enabled(true);
    }

    channel_output_enable(false);

    // the channel settings from before the calibration, the range selection
    // first (ALWAYS_LOW limits the current)
    channel_set_current_range_selection_mode(editor.current_range_selection_mode);
    channel_set_voltage_limit(editor.u_limit);
    channel_set_current_limit(editor.i_limit_user);
    channel_set_voltage(editor.u_set);
    channel_set_current(editor.i_set);
    channel_set_ovp_state(editor.ovp_state);
    channel_set_ocp_state(editor.ocp_state);
    channel_set_opp_state(editor.opp_state);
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

    if (enable) {
        if (!channel_state.output_enabled) {
            return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
        }
        // the programmed value would come from the input, not from the
        // calibration levels
        if (channel_state.rprog != CH_RPROG_OFF) {
            return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
        }
        editor_start();
    } else {
        cal_stop();
    }

    return 0;
}

bb3_scpi_error_t cal_set_level(bool voltage, int32_t point, float level) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    if (point < 1 || point > CH_CAL_EDIT_MAX_POINTS) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    float min = voltage ? channel_params.U_MIN : channel_params.I_MIN;
    float max = voltage ? channel_params.U_MAX : channel_params.I_MAX;
    if (!(level >= min && level <= max)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    cal_value_t *value = voltage ? &editor.values[CH_CAL_VALUE_U] : editor_current_value();
    if (!value->changed) {
        value_reset(value);
        value->changed = true;
    }
    value_set_current_point_index(value, point - 1);
    value_set_dac_value(value, level);

    return 0;
}

bb3_scpi_error_t cal_set_data(bool voltage, float data) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    cal_value_t *value = voltage ? &editor.values[CH_CAL_VALUE_U] : editor_current_value();
    if (value->current_point_index == -1) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    float adc = voltage ? channel_state.u_mon.last : channel_state.i_mon.last;

    channel_cal_point_t *point = &value->conf.points[value->current_point_index];
    if (!check_value_and_adc(value->type, point->dac, data, adc)) {
        return CH_ERROR_CAL_VALUE_OUT_OF_RANGE;
    }

    value->is_point_set[value->current_point_index] = true;
    point->value = data;
    point->adc = adc;
    value->changed = true;

    return 0;
}

bb3_scpi_error_t cal_set_current_range(uint8_t range) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    select_current_range(range);
    return 0;
}

// The calibrated value: the current range for the current, the output for its
// first point.
bb3_scpi_error_t cal_select_value(int32_t type) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (type < 0 || type >= CH_NUM_CAL_VALUES) {
        return BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    editor.selected_value = (uint8_t)type;
    select_current_range(type == CH_CAL_VALUE_I_LOW ? CH_CURRENT_RANGE_LOW : CH_CURRENT_RANGE_HIGH);

    const cal_value_t *value = &editor.values[type];
    float min, max;
    value_get_range(value->type, &min, &max);
    editor.level = value->conf.num_points > 0 ? value->conf.points[0].dac : min;
    set_output(value->type, editor.level);

    return 0;
}

int cal_get_selected_value(void) {
    return editor.selected_value;
}

static const char *const value_names[CH_NUM_CAL_VALUES] = {
    "Voltage",
    "Current [0 - 5 A]",
    "Current [0 - 50 mA]"
};

const char *cal_get_value_name(int type) {
    return type >= 0 && type < CH_NUM_CAL_VALUES ? value_names[type] : NULL;
}

bool cal_get_value_info(int type, cal_value_info_t *info) {
    if (type < 0 || type >= CH_NUM_CAL_VALUES) {
        return false;
    }
    info->unit = type == CH_CAL_VALUE_U ? "V" : "A";
    value_get_range((uint8_t)type, &info->min, &info->max);
    info->resolution = value_get_resolution((uint8_t)type);
    info->max_points = CH_CAL_EDIT_MAX_POINTS;
    // the measured value is entered, the voltage in the CV mode and the
    // current in the CC mode
    info->source = CAL_SOURCE_USER;
    info->mode = type == CH_CAL_VALUE_U ? CAL_MODE_CV : CAL_MODE_CC;
    return true;
}

bb3_scpi_error_t cal_set_point_level(float level) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    uint8_t type = editor.selected_value;
    float min, max;
    value_get_range(type, &min, &max);
    if (level < min || level > max) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    editor.level = level;
    set_output(type, level);

    return 0;
}

float cal_get_point_level(void) {
    return editor.level;
}

// index of the point at the level, -1 if there is none
static int find_point(const cal_value_t *value, float level) {
    float half_resolution = value_get_resolution(value->type) / 2;
    for (int i = 0; i < value->conf.num_points; i++) {
        if (fabsf(value->conf.points[i].dac - level) < half_resolution) {
            return i;
        }
    }
    return -1;
}

bb3_scpi_error_t cal_set_point_data(float data) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    cal_value_t *value = &editor.values[editor.selected_value];
    bool voltage = value->type == CH_CAL_VALUE_U;

    // the voltage is calibrated in the CV mode, the current in the CC mode
    if (voltage ? !channel_state.cv_mode : !channel_state.cc_mode) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }

    float level = editor.level;
    float adc = voltage ? channel_state.u_mon.last : channel_state.i_mon.last;
    if (!check_value_and_adc(value->type, level, data, adc)) {
        return CH_ERROR_CAL_VALUE_OUT_OF_RANGE;
    }

    int i = find_point(value, level);
    if (i == -1) {
        if (value->conf.num_points >= CH_CAL_EDIT_MAX_POINTS) {
            return BB3_SCPI_ERROR_TOO_MUCH_DATA;
        }

        // sorted by the level
        for (i = value->conf.num_points; i > 0 && value->conf.points[i - 1].dac > level; i--) {
            value->conf.points[i] = value->conf.points[i - 1];
            value->is_point_set[i] = value->is_point_set[i - 1];
        }
        value->conf.num_points++;
        value->conf.points[i].dac = level;
    }

    value->is_point_set[i] = true;
    value->conf.points[i].value = data;
    value->conf.points[i].adc = adc;
    value->current_point_index = (int8_t)i;
    value->changed = true;

    return 0;
}

bb3_scpi_error_t cal_delete_point(void) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    cal_value_t *value = &editor.values[editor.selected_value];
    int i = find_point(value, editor.level);
    if (i == -1) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    value->conf.num_points--;
    for (; i < value->conf.num_points; i++) {
        value->conf.points[i] = value->conf.points[i + 1];
        value->is_point_set[i] = value->is_point_set[i + 1];
    }
    value->current_point_index = -1;
    value->changed = true;

    return 0;
}

const channel_cal_value_t *cal_get_points(int type) {
    if (type < 0 || type >= CH_NUM_CAL_VALUES) {
        return NULL;
    }
    if (editor.active) {
        return &editor.values[type].conf;
    }
    // not calibrated: no points
    static const channel_cal_value_t no_points;
    const channel_cal_value_t *saved = &channel_state.cal_conf.values[type];
    return saved->num_points > 1 ? saved : &no_points;
}

float cal_get_measured_value(int type) {
    return type == CH_CAL_VALUE_U ? channel_state.u_mon.last : channel_state.i_mon.last;
}

uint32_t cal_get_date(void) {
    return channel_state.cal_conf.date;
}

bb3_scpi_error_t cal_set_remark(const char *remark, uint16_t length) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (length > CH_CALIBRATION_REMARK_MAX_LENGTH) {
        return BB3_SCPI_ERROR_TOO_MUCH_DATA;
    }
    editor.remark_set = true;
    memset(editor.remark, 0, sizeof(editor.remark));
    memcpy(editor.remark, remark, length);
    return 0;
}

const char *cal_get_remark(void) {
    return editor.active ? editor.remark : channel_state.cal_conf.remark;
}

bb3_scpi_error_t cal_save(void) {
    if (!editor.active) {
        return BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    // at least one value is changed, all its points are set
    bool value_changed = false;
    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        const cal_value_t *value = &editor.values[i];
        if (value->changed) {
            if (!value_is_calibrated(value)) {
                return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
            }
            if (value->conf.num_points < 2) {
                return CH_ERROR_TOO_FEW_CAL_POINTS;
            }
            value_changed = true;
        }
    }

    if (!value_changed || !editor.remark_set) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    channel_state.cal_conf.date = bb3_datetime_now();
    memset(channel_state.cal_conf.remark, 0, sizeof(channel_state.cal_conf.remark));
    strcpy(channel_state.cal_conf.remark, editor.remark);

    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        if (editor.values[i].changed) {
            channel_state.cal_conf.values[i] = editor.values[i].conf;
        }
    }

    // saved as enabled: the calibration is off only while calibrating, and
    // cal_stop enables it
    if (!save_conf(true)) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }

    return 0;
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
    if (!save_conf(enable)) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }

    return 0;
}

bb3_scpi_error_t cal_clear(void) {
    if (editor.active) {
        return BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    channel_set_calibration_enabled(false);
    clear_conf();

    if (!save_conf(false)) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }

    return 0;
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

    if (editor.active) {
        if (editor.remark_set) {
            snprintf(text, sizeof(text), "remark=%s", editor.remark);
            line(ctx, text);
        }

        const cal_value_t *values[2] = { &editor.values[CH_CAL_VALUE_U], editor_current_value() };
        for (int v = 0; v < 2; v++) {
            const cal_value_t *value = values[v];
            for (uint8_t i = 0; i < value->conf.num_points; i++) {
                if (value->is_point_set[i]) {
                    point_lines(line, ctx, value_prefix(value->type), i + 1, &value->conf.points[i], true);
                }
            }
        }
        return;
    }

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
    memset(&editor, 0, sizeof(editor));
    return load_conf();
}
