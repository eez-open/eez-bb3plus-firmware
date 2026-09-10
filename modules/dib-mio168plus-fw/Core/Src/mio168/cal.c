#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mio168.h"

////////////////////////////////////////////////////////////////////////////////
// Calibration, as in BB3 MIO168 (dib-mio168.cpp and psu/calibration.cpp in
// modular-psu-firmware), but done and stored on the module.
//
// Calibrations (two points each):
//   AIN1 .. AIN4: one per range
//   AOUT1, AOUT2: one per voltage range (4) and per current range (3)
//   AOUT3, AOUT4: one
//
// Procedure (SCPI, on the selected channel): CALibration ON, then for both
// points CALibration:VOLTage|CURRent:LEVel <point>,<value> and
//   AOUT: the output is set to the value (not calibrated), the measured
//         output is entered with CALibration:VOLTage|CURRent[:DATA]
//   AIN: the value is applied to the input, CALibration:VOLTage|CURRent:
//        MEASure? reads it (not calibrated)
// then CALibration:REMark and CALibration:SAVE.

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
    datetime_received_tick = HAL_GetTick();
}

uint32_t datetime_now(void) {
    if (datetime_received == 0) {
        return 0;
    }
    return datetime_received + (HAL_GetTick() - datetime_received_tick) / 1000U;
}

////////////////////////////////////////////////////////////////////////////////
// Calibrations and their EEPROM records

#define NUM_AIN_CONFS 10
#define NUM_DAC7760_CONFS (AOUT_NUM_VOLTAGE_RANGES + AOUT_NUM_CURRENT_RANGES)
#define NUM_CONFS (NUM_AIN_CONFS + AOUT_NUM_DAC7760_CHANNELS * NUM_DAC7760_CONFS + (AOUT_NUM_CHANNELS - AOUT_NUM_DAC7760_CHANNELS))

// first calibration of each AIN channel, the ranges follow (AFE3+ ranges
// 2, 2, 3, 3)
static const uint8_t ain_conf_base[AIN_NUM_CHANNELS] = { 0, 2, 4, 7 };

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

typedef char cal_record_size_check[sizeof(cal_record_t) == CAL_RECORD_SIZE ? 1 : -1];
typedef char cal_eeprom_size_check[CAL_EEPROM_ADDRESS + NUM_CONFS * CAL_RECORD_SIZE <= EEPROM_SIZE ? 1 : -1];

static uint16_t crc16(const uint8_t *data, uint32_t size) {
    uint16_t crc = 0xFFFF;
    for (uint32_t i = 0; i < size; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int bit = 0; bit < 8; bit++) {
            crc = crc & 0x8000 ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static bool load_conf(uint8_t index) {
    cal_record_t record;
    if (!eeprom_read(CAL_EEPROM_ADDRESS + index * CAL_RECORD_SIZE, &record, sizeof(record))) {
        return false;
    }
    if (record.magic != CAL_RECORD_MAGIC || record.version != CAL_RECORD_VERSION ||
        record.crc != crc16((const uint8_t *)&record, offsetof(cal_record_t, crc))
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
    record.crc = crc16((const uint8_t *)&record, offsetof(cal_record_t, crc));

    return eeprom_write(CAL_EEPROM_ADDRESS + index * CAL_RECORD_SIZE, &record, sizeof(record));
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

const cal_conf_t *cal_get_ain_conf(uint8_t ain, uint8_t range) {
    return &confs[get_ain_conf_index(ain, range)];
}

const cal_conf_t *cal_get_aout_conf(uint8_t aout, uint8_t mode, uint8_t range) {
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
    get_linear(cal_get_ain_conf(ain, range), &scale, &offset);
    return value * scale + offset;
}

void cal_aout_linear(uint8_t aout, uint8_t mode, uint8_t range, float *scale, float *offset) {
    if (cal_is_calibrating(false, aout)) {
        *scale = 1.0f;
        *offset = 0;
        return;
    }
    get_linear(cal_get_aout_conf(aout, mode, range), scale, offset);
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

// AIN1, AIN3 measure voltage, AIN2, AIN4 current
static bool is_ain_voltage(uint8_t ain) {
    return ain == 0 || ain == 2;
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
        info->is_voltage = is_ain_voltage(ain);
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

// nominal ranges of the analog inputs, for the value names (the full scale
// of the range, ain_get_full_scale, is the level limit)
static const float ain_nominal_ranges[AIN_NUM_CHANNELS][3] = {
    { 50.0f, 450.0f, 0 },
    { 1.0f, 5.0f, 0 },
    { 2.4f, 48.0f, 240.0f },
    { 0.024f, 1.0f, 5.0f },
};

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

// Writes the number with up to 2 decimals (trailing zeros dropped), without
// the printf float support.
static void format_number(char *buffer, size_t size, float value) {
    bool negative = value < 0;
    uint32_t n = (uint32_t)((negative ? -value : value) * 100.0f + 0.5f);
    uint32_t whole = n / 100;
    uint32_t frac = n % 100;
    const char *sign = negative ? "-" : "";
    if (frac == 0) {
        snprintf(buffer, size, "%s%lu", sign, (unsigned long)whole);
    } else if (frac % 10 == 0) {
        snprintf(buffer, size, "%s%lu.%lu", sign, (unsigned long)whole, (unsigned long)(frac / 10));
    } else {
        snprintf(buffer, size, "%s%lu.%02lu", sign, (unsigned long)whole, (unsigned long)frac);
    }
}

// "Voltage [<range>]" or "Current [<range>]", the range as in the module
// pages ("\xbd" is the +- sign in the BB3+ fonts)
bool cal_get_value_name(uint8_t channel, char *name, size_t size) {
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return false;
    }

    const char *kind = info.is_voltage ? "Voltage" : "Current";
    char a[16], b[16];
    if (info.is_ain) {
        float nominal = ain_nominal_ranges[info.index][ain_get_range(info.index)];
        if (nominal < 1) {
            format_number(a, sizeof(a), nominal * 1000);
            snprintf(name, size, "%s [\xbd%s m%s]", kind, a, info.is_voltage ? "V" : "A");
        } else {
            format_number(a, sizeof(a), nominal);
            snprintf(name, size, "%s [\xbd%s %s]", kind, a, info.is_voltage ? "V" : "A");
        }
        return true;
    }

    float min, max;
    get_level_limits(&info, &min, &max);
    if (info.is_voltage) {
        format_number(b, sizeof(b), max);
        if (min == -max) {
            snprintf(name, size, "%s [\xbd%s V]", kind, b);
        } else {
            format_number(a, sizeof(a), min);
            snprintf(name, size, "%s [%s - %s V]", kind, a, b);
        }
    } else {
        format_number(a, sizeof(a), min * 1000);
        format_number(b, sizeof(b), max * 1000);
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
static int set_level_output(float level) {
    const channel_info_t *info = &editor.info;
    float min, max;
    get_level_limits(info, &min, &max);
    if (level < min - 1E-6f || level > max + 1E-6f) {
        return -222; // data out of range
    }
    if (!info->is_ain) {
        bool ok = info->is_voltage ? aout_set_voltage(info->index, level) : aout_set_current(info->index, level);
        if (!ok) {
            return -240; // hardware error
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

int cal_start(uint8_t channel) {
    if (funcgen_get_trigger_state() != BB3_TRIGGER_STATE_IDLE) {
        return FUNCGEN_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }

    if (editor.active) {
        return CAL_ERROR_BAD_SEQUENCE;
    }

    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return -241; // hardware missing
    }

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

    return 0;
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
static int check_editor(bool voltage) {
    if (!editor.active) {
        return CAL_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (editor.info.is_voltage != voltage) {
        return CAL_ERROR_BAD_SEQUENCE;
    }
    return 0;
}

int cal_set_level(bool voltage, int32_t point, double level) {
    int err = check_editor(voltage);
    if (err) {
        return err;
    }

    if (point < 1 || point > 2) {
        return -224; // illegal parameter value
    }

    err = set_level_output((float)level);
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
    p->level = (float)level;
    p->value_set = false;
    editor.current_point = point - 1;
    return 0;
}

int cal_set_data(bool voltage, double value) {
    int err = check_editor(voltage);
    if (err) {
        return err;
    }
    // analog inputs measure the value themselves (MEASure?)
    if (editor.current_point == -1 || editor.info.is_ain) {
        return CAL_ERROR_BAD_SEQUENCE;
    }
    point_t *p = &editor.points[editor.current_point];
    p->value = (float)value;
    p->value_set = true;
    editor.changed = true;
    return 0;
}

int cal_measure(bool voltage, bool *measured) {
    int err = check_editor(voltage);
    if (err) {
        return err;
    }
    if (editor.current_point == -1 || !editor.info.is_ain) {
        return CAL_ERROR_BAD_SEQUENCE;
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
int cal_select_value(int32_t value) {
    if (!editor.active) {
        return CAL_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (value != 0) {
        return -224; // illegal parameter value
    }
    float min, max;
    get_level_limits(&editor.info, &min, &max);
    return set_level_output(editor.num_points > 0 ? editor.points[0].level : editor.info.is_ain ? 0 : min);
}

int cal_set_point_level(double level) {
    if (!editor.active) {
        return CAL_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    return set_level_output((float)level);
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

int cal_set_point_data(bool has_value, double value) {
    if (!editor.active) {
        return CAL_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    float measured;
    if (editor.info.is_ain) {
        // the module measures the value, not calibrated while calibrating
        if (has_value) {
            return -108; // parameter not allowed
        }
        measured = ain_get_value(editor.info.index);
        if (isnan(measured)) {
            return -230; // data corrupt or stale
        }
    } else {
        if (!has_value) {
            return -109; // missing parameter
        }
        measured = (float)value;
    }

    int i = find_point(editor.level);
    if (i == -1) {
        if (editor.num_points == 2) {
            return -223; // too much data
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

int cal_delete_point(void) {
    if (!editor.active) {
        return CAL_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    int i = find_point(editor.level);
    if (i == -1) {
        return CAL_ERROR_BAD_SEQUENCE;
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

float cal_measure_value(uint8_t channel) {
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

int cal_set_remark(const char *remark, uint16_t length) {
    if (!editor.active) {
        return CAL_ERROR_CALIBRATION_STATE_IS_OFF;
    }
    if (length > CAL_REMARK_MAX_LENGTH) {
        return -223; // too much data
    }
    memset(editor.remark, 0, sizeof(editor.remark));
    memcpy(editor.remark, remark, length);
    editor.remark_set = true;
    return 0;
}

int cal_save(void) {
    if (!editor.active) {
        return CAL_ERROR_CALIBRATION_STATE_IS_OFF;
    }

    // both points changed and the remark, as in BB3
    if (!editor.changed || editor.num_points != 2 || !editor.points[0].value_set || !editor.points[1].value_set) {
        return CAL_ERROR_BAD_SEQUENCE;
    }
    if (!editor.remark_set) {
        return CAL_ERROR_BAD_SEQUENCE;
    }
    if (editor.points[0].value == editor.points[1].value || editor.points[0].level == editor.points[1].level) {
        return CAL_ERROR_INVALID_CAL_DATA;
    }

    cal_conf_t *conf = &confs[editor.info.conf_index];
    for (int i = 0; i < 2; i++) {
        // AOUT: uncal is the value set, cal the measured output; AIN: uncal
        // is the applied input, cal the measured value
        conf->points[i].uncal = editor.points[i].level;
        conf->points[i].cal = editor.points[i].value;
    }
    conf->date = datetime_now();
    memcpy(conf->remark, editor.remark, sizeof(conf->remark));
    conf->valid = true;
    conf->enabled = true;

    return save_conf(editor.info.conf_index) ? 0 : -200; // execution error
}

const char *cal_get_editor_remark(void) {
    return editor.active && editor.remark_set ? editor.remark : NULL;
}

bool cal_get_editor_point(uint8_t point, float *level, float *value) {
    if (!editor.active || point >= editor.num_points || !editor.points[point].value_set) {
        return false;
    }
    *level = editor.points[point].level;
    *value = editor.points[point].value;
    return true;
}

bool cal_is_editor_voltage(void) {
    return editor.info.is_voltage;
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

int cal_set_channel_enabled(uint8_t channel, bool enabled) {
    if (editor.active) {
        return CAL_ERROR_BAD_SEQUENCE;
    }
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return -241; // hardware missing
    }
    cal_conf_t *conf = &confs[info.conf_index];
    if (!conf->valid) {
        return CAL_ERROR_CAL_PARAMS_MISSING;
    }
    if (conf->enabled == enabled) {
        return CAL_ERROR_BAD_SEQUENCE;
    }
    conf->enabled = enabled;
    refresh_aout(&info);
    return save_conf(info.conf_index) ? 0 : -200;
}

int cal_clear_channel(uint8_t channel) {
    if (editor.active) {
        return CAL_ERROR_BAD_SEQUENCE;
    }
    channel_info_t info;
    if (!get_channel_info(channel, &info)) {
        return -241; // hardware missing
    }
    memset(&confs[info.conf_index], 0, sizeof(cal_conf_t));
    refresh_aout(&info);
    return save_conf(info.conf_index) ? 0 : -200;
}
