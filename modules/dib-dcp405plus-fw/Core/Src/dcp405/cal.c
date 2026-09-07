#include "channel.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Calibration, as in BB3 (psu/calibration.cpp, CalibrationEditor) but done and
// stored on the module (EEPROM).
//
// Procedure (SCPI, on the selected channel): CALibration ON (the output must
// be enabled), then for the voltage and both current ranges
// (CALibration:CURRent:RANGe HIGH|LOW), for each point
// CALibration:VOLTage|CURRent:LEVel <point>,<value> (sets the output, not
// calibrated) and CALibration:VOLTage|CURRent[:DATA] <measured value>, then
// CALibration:REMark and CALibration:SAVE.

////////////////////////////////////////////////////////////////////////////////
// Date and time

// BB3+ sends SYSTem:DATE and SYSTem:TIME after connect and then every minute
static uint32_t datetime_received;
static uint32_t datetime_received_tick;
static uint32_t date_days;
static bool date_received;

// days since 1970-01-01 of the date (proleptic Gregorian calendar)
static uint32_t days_from_civil(int year, int month, int day) {
    year -= month <= 2;
    int era = (year >= 0 ? year : year - 399) / 400;
    int yoe = year - era * 400;
    int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (uint32_t)(era * 146097 + doe - 719468);
}

void datetime_set_date(int year, int month, int day) {
    date_days = days_from_civil(year, month, day);
    date_received = true;
}

void datetime_set_time(int hour, int minute, int second) {
    if (!date_received) {
        return;
    }
    datetime_received = date_days * 86400U + (uint32_t)(hour * 3600 + minute * 60 + second);
    datetime_received_tick = hw_tick_ms();
}

uint32_t datetime_now(void) {
    if (datetime_received == 0) {
        return 0;
    }
    return datetime_received + (hw_tick_ms() - datetime_received_tick) / 1000U;
}

////////////////////////////////////////////////////////////////////////////////
// Remapping (BB3 calibration::remapValue and remapAdcValue)

static float remap(float x, float x1, float y1, float x2, float y2) {
    return y1 + (x - x1) * (y2 - y1) / (x2 - x1);
}

float cal_remap_value(float value, const ch_cal_value_t *cal) {
    unsigned i, j;
    if (cal->num_points == 2) {
        i = 0;
        j = 1;
    } else {
        for (j = 1; j < (unsigned)cal->num_points - 1 && value > cal->points[j].value; j++) {
        }
        i = j - 1;
    }

    if (cal->points[i].value == cal->points[j].value) {
        return value;
    }

    return remap(value, cal->points[i].value, cal->points[i].dac, cal->points[j].value, cal->points[j].dac);
}

float cal_remap_adc(float value, const ch_cal_value_t *cal) {
    unsigned i, j;
    if (cal->num_points == 2) {
        i = 0;
        j = 1;
    } else {
        for (j = 1; j < (unsigned)cal->num_points - 1 && value > cal->points[j].adc; j++) {
        }
        i = j - 1;
    }

    if (cal->points[i].adc == cal->points[j].adc) {
        return value;
    }

    return remap(value, cal->points[i].adc, cal->points[i].value, cal->points[j].adc, cal->points[j].value);
}

////////////////////////////////////////////////////////////////////////////////
// EEPROM record: header, ch.cal_conf, CRC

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
#define CAL_CRC_ADDRESS (CAL_CONF_ADDRESS + sizeof(ch_cal_conf_t))

_Static_assert(CAL_CRC_ADDRESS + sizeof(uint16_t) <= HW_EEPROM_SIZE, "calibration record doesn't fit in the EEPROM");

// CRC-16/CCITT-FALSE
static uint16_t crc16(uint16_t crc, const void *data, uint32_t size) {
    const uint8_t *p = (const uint8_t *)data;
    for (uint32_t i = 0; i < size; i++) {
        crc ^= (uint16_t)p[i] << 8;
        for (int bit = 0; bit < 8; bit++) {
            crc = crc & 0x8000 ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void clear_conf(void) {
    memset(&ch.cal_conf, 0, sizeof(ch.cal_conf));
    strcpy(ch.cal_conf.remark, CAL_REMARK_INIT);
}

// Returns the calibration enabled flag, false if there is no record.
static bool load_conf(void) {
    cal_record_header_t header;
    uint16_t crc;
    if (
        hw_eeprom_read(CAL_EEPROM_ADDRESS, &header, sizeof(header)) &&
        header.magic == CAL_RECORD_MAGIC && header.version == CAL_RECORD_VERSION &&
        hw_eeprom_read(CAL_CONF_ADDRESS, &ch.cal_conf, sizeof(ch.cal_conf)) &&
        hw_eeprom_read(CAL_CRC_ADDRESS, &crc, sizeof(crc)) &&
        crc == crc16(crc16(0xFFFF, &header, sizeof(header)), &ch.cal_conf, sizeof(ch.cal_conf))
    ) {
        ch.cal_conf.remark[CH_CALIBRATION_REMARK_MAX_LENGTH] = 0;
        for (int i = 0; i < CH_NUM_CAL_VALUES; i++) {
            if (ch.cal_conf.values[i].num_points > CH_MAX_CALIBRATION_POINTS) {
                ch.cal_conf.values[i].num_points = 0;
            }
        }
        return (header.flags & 1) != 0;
    }

    clear_conf();
    return false;
}

static bool save_conf(void) {
    cal_record_header_t header = { CAL_RECORD_MAGIC, CAL_RECORD_VERSION, ch.cal_enabled ? 1 : 0 };
    uint16_t crc = crc16(crc16(0xFFFF, &header, sizeof(header)), &ch.cal_conf, sizeof(ch.cal_conf));
    return hw_eeprom_write(CAL_EEPROM_ADDRESS, &header, sizeof(header)) &&
        hw_eeprom_write(CAL_CONF_ADDRESS, &ch.cal_conf, sizeof(ch.cal_conf)) &&
        hw_eeprom_write(CAL_CRC_ADDRESS, &crc, sizeof(crc));
}

////////////////////////////////////////////////////////////////////////////////
// Calibration editor (BB3 CalibrationEditor and calibration::Value)

typedef struct {
    uint8_t type; // CH_CAL_VALUE_...
    int8_t current_point_index; // -1 if no point is selected
    bool is_point_set[CH_MAX_CALIBRATION_POINTS];
    ch_cal_value_t conf;
} cal_value_t;

static struct {
    bool enabled;
    cal_value_t values[CH_NUM_CAL_VALUES];
    uint8_t current_range_selected;
    uint8_t saved_current_range_selection_mode;
    bool remark_set;
    char remark[CH_CALIBRATION_REMARK_MAX_LENGTH + 1];
} editor;

bool cal_is_calibrating(void) {
    return editor.enabled;
}

static void value_reset(cal_value_t *value) {
    value->current_point_index = -1;

    uint8_t num_points;
    const float *points;
    if (value->type == CH_CAL_VALUE_U) {
        num_points = ch_params.U_CAL_NUM_POINTS;
        points = ch_params.U_CAL_POINTS;
    } else if (value->type == CH_CAL_VALUE_I_HIGH) {
        num_points = ch_params.I_CAL_NUM_POINTS;
        points = ch_params.I_CAL_POINTS;
    } else {
        num_points = ch_params.I_LOW_RANGE_CAL_NUM_POINTS;
        points = ch_params.I_LOW_RANGE_CAL_POINTS;
    }

    value->conf.num_points = num_points;
    for (uint8_t i = 0; i < num_points; i++) {
        value->is_point_set[i] = true;
        value->conf.points[i].dac = points[i];
        value->conf.points[i].value = points[i];
        value->conf.points[i].adc = points[i];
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

static void value_set_dac_value(cal_value_t *value, float dac) {
    if (value->current_point_index != -1) {
        value->conf.points[value->current_point_index].dac = dac;
    }

    if (value->type == CH_CAL_VALUE_U) {
        ch_set_voltage(dac);
        ch_set_current(ch_params.U_CAL_I_SET);
    } else if (value->type == CH_CAL_VALUE_I_HIGH) {
        ch_set_current(dac);
        ch_set_voltage(ch_params.I_CAL_U_SET);
    } else {
        // prevent false power fault detection (BB3 #275)
        ch_set_current(0.015f);
        ch_set_voltage(ch_params.I_LOW_RANGE_CAL_U_SET);
        ch_set_current(dac);
    }
}

static bool value_check_value_and_adc(const cal_value_t *value, float data, float adc) {
    if (value->current_point_index == -1) {
        return false;
    }

    float range = value->conf.points[value->conf.num_points - 1].dac - value->conf.points[0].dac;
    float allowed_diff = range * ch_params.CALIBRATION_DATA_TOLERANCE_PERCENT / 100.0f;

    float dac = value->conf.points[value->current_point_index].dac;

    return fabsf(dac - data) <= allowed_diff && fabsf(dac - adc) <= allowed_diff;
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
    ch_set_current_range(range);
    ch_set_current_range_selection_mode(range == CH_CURRENT_RANGE_LOW ?
        CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW : CH_CURRENT_RANGE_SELECTION_ALWAYS_HIGH);
}

static void editor_start(void) {
    ch_output_enable(false);
    ch_set_voltage(ch_params.U_MIN);
    ch_set_current(ch_params.I_MIN);
    editor.saved_current_range_selection_mode = ch.current_range_selection_mode;

    select_current_range(CH_CURRENT_RANGE_HIGH);

    editor.enabled = true;

    ch_set_ovp_state(false);
    ch_set_ocp_state(false);
    ch_set_opp_state(false);

    ch_set_calibration_enabled(false);
    ch_output_enable(true);
    ch_set_oper_bits(BB3_OPER_CALI, true);

    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        editor.values[i].type = i;
        value_reset(&editor.values[i]);
    }

    editor.remark_set = false;
    editor.remark[0] = 0;
}

static void editor_stop(void) {
    if (!editor.enabled) {
        return;
    }

    editor.enabled = false;

    ch_set_oper_bits(BB3_OPER_CALI, false);

    if (ch_is_calibration_exists()) {
        ch_set_calibration_enabled(true);
    }

    ch_output_enable(false);
    ch_set_voltage(ch_params.U_MIN);
    ch_set_current(ch_params.I_MIN);
    ch_set_current_range_selection_mode(editor.saved_current_range_selection_mode);
}

void cal_on_output_disabled(void) {
    editor_stop();
}

////////////////////////////////////////////////////////////////////////////////
// SCPI commands, return 0 or the SCPI error

int cal_mode(bool enable) {
    if (!tr_is_idle()) {
        return CH_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }

    if (enable == editor.enabled) {
        return CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    if (enable) {
        if (!ch.output_enabled) {
            return CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
        }
        editor_start();
    } else {
        editor_stop();
    }

    return 0;
}

int cal_level(bool voltage, int32_t point, float level) {
    if (!editor.enabled) {
        return CH_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    if (point < 1 || point > CH_MAX_CALIBRATION_POINTS) {
        return -224; // SCPI_ERROR_ILLEGAL_PARAMETER_VALUE
    }

    cal_value_t *value = voltage ? &editor.values[CH_CAL_VALUE_U] : editor_current_value();
    value_set_current_point_index(value, point - 1);
    value_set_dac_value(value, level);

    return 0;
}

int cal_data(bool voltage, float data) {
    if (!editor.enabled) {
        return CH_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    cal_value_t *value = voltage ? &editor.values[CH_CAL_VALUE_U] : editor_current_value();
    if (value->current_point_index == -1) {
        return CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    float adc = voltage ? ch.u_mon.last : ch.i_mon.last;

    if (!value_check_value_and_adc(value, data, adc)) {
        return CH_ERROR_CAL_VALUE_OUT_OF_RANGE;
    }

    value->is_point_set[value->current_point_index] = true;
    value->conf.points[value->current_point_index].value = data;
    value->conf.points[value->current_point_index].adc = adc;

    return 0;
}

int cal_current_range(uint8_t range) {
    if (!editor.enabled) {
        return CH_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    select_current_range(range);
    return 0;
}

int cal_set_remark(const char *remark, uint16_t length) {
    if (!editor.enabled) {
        return CH_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (length > CH_CALIBRATION_REMARK_MAX_LENGTH) {
        return -223; // SCPI_ERROR_TOO_MUCH_DATA
    }
    editor.remark_set = true;
    memset(editor.remark, 0, sizeof(editor.remark));
    memcpy(editor.remark, remark, length);
    return 0;
}

const char *cal_get_remark(void) {
    return editor.enabled ? editor.remark : ch.cal_conf.remark;
}

static int check_value(const cal_value_t *value) {
    if (value->conf.num_points < 2) {
        return CH_ERROR_TOO_FEW_CAL_POINTS;
    }
    return 0;
}

int cal_save(void) {
    if (!editor.enabled) {
        return CH_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    // at least one value should be calibrated
    bool value_calibrated = false;
    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        if (value_is_calibrated(&editor.values[i])) {
            int err = check_value(&editor.values[i]);
            if (err) {
                return err;
            }
            value_calibrated = true;
        }
    }

    if (!value_calibrated || !editor.remark_set) {
        return CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    ch.cal_conf.date = datetime_now();
    memset(ch.cal_conf.remark, 0, sizeof(ch.cal_conf.remark));
    strcpy(ch.cal_conf.remark, editor.remark);

    for (uint8_t i = 0; i < CH_NUM_CAL_VALUES; i++) {
        if (value_is_calibrated(&editor.values[i])) {
            ch.cal_conf.values[i] = editor.values[i].conf;
        }
    }

    if (!save_conf()) {
        return -200; // SCPI_ERROR_EXECUTION_ERROR
    }

    return 0;
}

int cal_set_state(bool enable) {
    if (editor.enabled) {
        return CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    if (!ch_is_calibration_exists()) {
        return CH_ERROR_CAL_PARAMS_MISSING;
    }

    if (enable == ch.cal_enabled) {
        return CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    ch_set_calibration_enabled(enable);
    save_conf();

    return 0;
}

int cal_clear(void) {
    if (editor.enabled) {
        return CH_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }

    ch_set_calibration_enabled(false);
    clear_conf();

    if (!save_conf()) {
        return -200; // SCPI_ERROR_EXECUTION_ERROR
    }

    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// DIAGnostic:CALibration? lines, as in BB3

// "%f" (6 decimals) without the printf float support
static void format_float(char *buffer, size_t size, float value) {
    // float arithmetic, the value is a float (the double arithmetic doesn't
    // fit in the flash)
    float v = value;
    bool negative = v < 0;
    if (negative) {
        v = -v;
    }
    uint32_t integer = (uint32_t)v;
    uint32_t fraction = (uint32_t)((v - (float)integer) * 1000000.0f + 0.5f);
    if (fraction >= 1000000) {
        integer++;
        fraction -= 1000000;
    }
    snprintf(buffer, size, "%s%lu.%06lu", negative ? "-" : "", (unsigned long)integer, (unsigned long)fraction);
}

static void point_lines(cal_line_t line, void *ctx, const char *prefix, int point, const ch_cal_point_t *p, bool adc) {
    char number[24];
    char text[64];

    format_float(number, sizeof(number), p->dac);
    snprintf(text, sizeof(text), "%s_point%d_dac=%s", prefix, point, number);
    line(ctx, text);

    format_float(number, sizeof(number), p->value);
    snprintf(text, sizeof(text), "%s_point%d_data=%s", prefix, point, number);
    line(ctx, text);

    if (adc) {
        format_float(number, sizeof(number), p->adc);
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

void cal_diag_lines(cal_line_t line, void *ctx) {
    char text[64];

    if (editor.enabled) {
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
    break_date(ch.cal_conf.date, &year, &month, &day);
    snprintf(text, sizeof(text), "remark=%04d-%02d-%02d %s", year, month, day, ch.cal_conf.remark);
    line(ctx, text);

    for (uint8_t type = 0; type < CH_NUM_CAL_VALUES; type++) {
        const ch_cal_value_t *value = &ch.cal_conf.values[type];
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
