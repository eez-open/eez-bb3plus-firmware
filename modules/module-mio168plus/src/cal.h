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

#ifndef CAL_H
#define CAL_H

////////////////////////////////////////////////////////////////////////////////
// cal.c - calibration of the analog inputs and outputs, as in BB3 MIO168:
// two points per range, stored in the EEPROM. The calibration date is
// bb3_datetime_now() at CALibration:SAVE.
//
// Each calibration maps the value with a line through the two points: for an
// analog output, from the wanted output value to the value written to the
// DAC; for an analog input, from the measured value to the input value.

#include "module.h"

#define CAL_REMARK_MAX_LENGTH 32

typedef struct {
    struct {
        // AOUT: value set (DAC), AIN: input value (applied)
        float uncal;
        // AOUT: output value (measured), AIN: measured value
        float cal;
    } points[2];
    uint32_t date; // seconds since 1970, BB3+ local time
    bool valid;    // calibrated
    bool enabled;
    char remark[CAL_REMARK_MAX_LENGTH + 1];
} cal_conf_t;

// Reads the calibration from the EEPROM (invalid or missing records are
// cleared).
void cal_init(void);

// Calibrated value. Not calibrated while this value of the channel is being
// calibrated or if the calibration is not valid or not enabled.
float cal_ain_value(uint8_t ain, uint8_t range, float value);
float cal_aout_value(uint8_t aout, uint8_t mode, uint8_t range, float value);
// The same for the function generator interrupt: value * scale + offset.
void cal_aout_linear(uint8_t aout, uint8_t mode, uint8_t range, float *scale, float *offset);

////////////////////////////////////////////////////////////////////////////////
// SCPI CALibration commands, see scpi.c. channel is the module channel index
// (SCPI). The functions that return bb3_scpi_error_t return 0 or the SCPI error. The
// levels and the values are float, as the points are stored (scpi.c converts the
// SCPI numbers).

// The calibrated values of the channel (CALibration:VALue:CATalog?): the ranges of AIN1
// .. AIN4, the voltage ranges and then the current ranges of AOUT1 and AOUT2, one for
// AOUT3 and AOUT4. 0 if the channel has no calibration, or the AFE of the analog inputs
// is missing. The functions with a channel and a value need one that exists.
uint8_t cal_get_num_values(uint8_t channel);
// the value the channel works with now: its mode and range
uint8_t cal_get_current_value(uint8_t channel);

// "Voltage 0 - 10 V", "Current ±1 A"
void cal_get_value_name(uint8_t channel, uint8_t value, char *name, size_t size);

// who measures the value: the user enters it, or the module measures it
#define CAL_SOURCE_USER 0
#define CAL_SOURCE_MODULE 1
// the channel mode needed to calibrate the value
#define CAL_MODE_ANY 0

typedef struct {
    const char *unit; // "V" or "A"
    float min; // of the level
    float max;
    float resolution;
    uint8_t source; // CAL_SOURCE_...
    uint8_t mode; // CAL_MODE_...
} cal_value_info_t;

void cal_get_value_info(uint8_t channel, uint8_t value, cal_value_info_t *info);

typedef enum {
    CAL_VALUE_STATE_NOT_CALIBRATED,
    CAL_VALUE_STATE_CALIBRATED,
    // CALibration:STATe OFF
    CAL_VALUE_STATE_NOT_USED,
    // new points, not saved yet
    CAL_VALUE_STATE_NEW,
} cal_value_state_t;

cal_value_state_t cal_get_value_state(uint8_t channel, uint8_t value);

// Starts or stops the calibration of the module.
bb3_scpi_error_t cal_set_mode(bool enable);
// Stops the calibration, nothing if none is in progress (CALibration OFF, *RST).
// The points not saved are lost.
void cal_stop(void);
bool cal_is_active(void);

#define CAL_VALUE_NONE -1

// The value to calibrate, CAL_VALUE_NONE to end with the selected one.
bb3_scpi_error_t cal_select_value(uint8_t channel, int32_t value);
// CAL_VALUE_NONE if no value of the channel is selected
int32_t cal_get_selected_value(uint8_t channel);

// The points of the selected value: point 1 or 2.
bb3_scpi_error_t cal_set_point_level(uint8_t channel, int32_t point, float level);
// NAN if no value of the channel is selected
float cal_get_point_level(uint8_t channel);
// AOUT with the value, AIN with the measured input (no value)
bb3_scpi_error_t cal_set_point_data(uint8_t channel, bool has_value, float value);
// the new points of a value, also of one that is not selected
bb3_scpi_error_t cal_delete_points(uint8_t channel, uint8_t value);

// The points of the value, NAN for a value not set yet: the new ones, else the saved
// ones, else the default ones while calibrating. Returns the number of points (0 or
// 2).
int cal_get_points(uint8_t channel, uint8_t value, float levels[2], float values[2]);
// the value measured by the module (not calibrated while calibrating), NAN
// for an analog output
float cal_get_measured_value(uint8_t channel);

bb3_scpi_error_t cal_set_remark(const char *remark, uint16_t length);
// "" if not set
const char *cal_get_new_remark(void);
bb3_scpi_error_t cal_save(void);

// The saved calibration: the date in seconds since 1970 (0 if none or unknown), the
// calibration is used (CALibration:STATe?). The state is of all the values of the
// channel, cal_clear deletes all of them.
const char *cal_get_remark(uint8_t channel, uint8_t value);
uint32_t cal_get_date(uint8_t channel, uint8_t value);
bool cal_get_state(uint8_t channel);
bb3_scpi_error_t cal_set_state(uint8_t channel, bool enable);
bb3_scpi_error_t cal_clear(uint8_t channel);

// DIAGnostic:CALibration? lines of the channel
typedef void (*cal_line_t)(void *ctx, const char *text);
void cal_diag_lines(uint8_t channel, cal_line_t line, void *ctx);

#endif // CAL_H
