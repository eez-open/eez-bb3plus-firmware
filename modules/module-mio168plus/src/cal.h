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

#define CAL_REMARK_MAX_LENGTH 28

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

// Calibrated value. Not calibrated while the channel is being calibrated or
// if the calibration is not valid or not enabled.
float cal_ain_value(uint8_t ain, uint8_t range, float value);
float cal_aout_value(uint8_t aout, uint8_t mode, uint8_t range, float value);
// The same for the function generator interrupt: value * scale + offset.
void cal_aout_linear(uint8_t aout, uint8_t mode, uint8_t range, float *scale, float *offset);

// Calibration procedure (one channel of the module at a time), SCPI
// CALibration commands, see scpi.c. Return 0 or the SCPI error. channel is
// the module channel index (SCPI). The levels and the values are float, as
// the points are stored (scpi.c converts the SCPI numbers).

// AIN1 .. AIN4 or AOUT1 .. AOUT4, the channels with a calibration
bool cal_is_analog_channel(uint8_t channel);

bb3_scpi_error_t cal_set_mode(uint8_t channel, bool enable);
// Stops the calibration procedure, nothing if none is in progress
// (CALibration OFF, *RST).
void cal_stop(void);
bool cal_is_active(void);
// module channel index of the channel being calibrated
uint8_t cal_get_channel(void);
// true if the AIN (is_ain) or AOUT channel is being calibrated
bool cal_is_calibrating(bool is_ain, uint8_t index);

bb3_scpi_error_t cal_set_level(bool voltage, int32_t point, float level);
bb3_scpi_error_t cal_set_data(bool voltage, float value);
// AIN: measures the current input value, measured is false if not valid
bb3_scpi_error_t cal_measure_data(bool voltage, bool *measured);
bb3_scpi_error_t cal_set_remark(const char *remark, uint16_t length);
// remark of the calibration in progress ("" if not set yet) for the channel
// being calibrated, else the saved one of the channel, NULL if the channel is
// not an analog input or output
const char *cal_get_remark(uint8_t channel);
bb3_scpi_error_t cal_save(void);

// Calibrated value of the channel (its mode and range in use) and its points
// by the level (the BB3+ calibration pages): CALibration:VALue and
// CALibration:POINt commands. The channel functions return false / -1 if the
// channel is not an analog input or output.

// "Voltage [<range>]" or "Current [<range>]"
bool cal_get_value_name(uint8_t channel, char *name, size_t size);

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
    uint8_t max_points;
    uint8_t source; // CAL_SOURCE_...
    uint8_t mode; // CAL_MODE_...
} cal_value_info_t;

bool cal_get_value_info(uint8_t channel, cal_value_info_t *info);

// while calibrating, return 0 or the SCPI error
bb3_scpi_error_t cal_select_value(int32_t value);
bb3_scpi_error_t cal_set_point_level(float level);
float cal_get_point_level(void);
// the point at the level is added or replaced: AOUT with the value, AIN with
// the measured input (no value)
bb3_scpi_error_t cal_set_point_data(bool has_value, float value);
bb3_scpi_error_t cal_delete_point(void);

// points of the channel: the edited ones while it is calibrated (the value
// NAN if not set yet), else the saved ones (none if not calibrated); returns
// the number of points
int cal_get_points(uint8_t channel, float levels[2], float values[2]);
// the value measured by the module (not calibrated while calibrating), NAN
// for an analog output
float cal_get_measured_value(uint8_t channel);
// of the saved calibration, seconds since 1970 (0 if none or unknown)
uint32_t cal_get_date(uint8_t channel);

// Calibration of the channel's current mode and range (CALibration:STATe?,
// the calibration fields). NULL if the channel is not an analog input or
// output.
const cal_conf_t *cal_get_channel_conf(uint8_t channel, bool *is_voltage);
bb3_scpi_error_t cal_set_state(uint8_t channel, bool enable);
bb3_scpi_error_t cal_clear(uint8_t channel);

// DIAGnostic:CALibration? lines of the channel, false if the channel is not
// an analog input or output
typedef void (*cal_line_t)(void *ctx, const char *text);
bool cal_diag_lines(uint8_t channel, cal_line_t line, void *ctx);

#endif // CAL_H
