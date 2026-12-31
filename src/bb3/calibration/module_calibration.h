/*
 * EEZ BB3+ Application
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

#pragma once

#include <math.h>
#include <stdint.h>

#include <string>
#include <vector>

#include <eez/core/unit.h>

#include <bb3/module/module.h>

// The calibration of a module over its CALibration commands (see "Calibration" in
// docs/module_protocol.md). The module does all of it: the points, the outputs, the
// measurements, the checks and the storage.
//
// A module has calibrated channels and every one of them has one or more calibrated
// values, e.g. the voltage and the current ranges of an output. A value is calibrated
// with two points. While the module is calibrated (setMode) the new points of any
// number of values wait in the module, save stores all of them with one remark.
//
// The functions that return an int return 0 or the SCPI error.

namespace eez {
namespace calibration {

static const int NUM_POINTS = 2;
// CALibration:VALue with it: no value is selected
static const int NO_VALUE = -1;
static const int REMARK_MAX_LENGTH = 32;

// CALibration:VALue:STATe?
enum ValueState {
    VALUE_STATE_NOT_CALIBRATED,
    VALUE_STATE_CALIBRATED,
    VALUE_STATE_NOT_USED, // calibrated, but turned off (CALibration:STATe)
    VALUE_STATE_NEW_POINTS // not saved yet
};

struct CalibratedValue {
    ChannelAddress channelAddress;
    int index; // of the value in the channel
    std::string name; // "Current 0 - 50 mA"
    ValueState state;
};

// The regulation mode in which a value of a power output is calibrated.
enum OutputMode {
    OUTPUT_MODE_ANY,
    OUTPUT_MODE_CV,
    OUTPUT_MODE_CC
};

struct ValueInfo {
    Unit unit = UNIT_VOLT;
    // of the levels
    float min = 0;
    float max = 1;
    float resolution = 1E-4f;
    // An input: the user applies the level and the module measures it. Otherwise the
    // module sets the level and the user enters what a meter shows.
    bool isInput = false;
    OutputMode outputMode = OUTPUT_MODE_ANY;
};

/// "0.3 V", "+0.05 A" with the sign: in V or A, only the digits that are needed.
std::string formatShort(float number, const ValueInfo &info, bool withSign = false);

struct Point {
    float level = NAN; // the value set, or applied to an input
    float value = NAN; // the value measured, NAN: not yet
};

/// All the calibrated values of the module. SCPI_ERROR_HARDWARE_MISSING: the module has
/// no calibration.
int readValues(int slotIndex, std::vector<CalibratedValue> &values);
int readInfo(const CalibratedValue &value, ValueInfo &info);
/// The new points, else the saved ones, else while the module is calibrated the levels
/// to start with. No points otherwise.
int readPoints(const CalibratedValue &value, std::vector<Point> &points);

/// Of the saved calibration.
struct SavedInfo {
    uint32_t date = 0; // seconds since 1970, 0: not known
    std::string remark;
    bool isUsed = false; // for all the values of the channel
};
int readSavedInfo(const CalibratedValue &value, SavedInfo &info);
int setUsed(ChannelAddress channelAddress, bool isUsed);

/// Starts and ends the calibration of the module, given by any of its calibrated
/// channels. The new points not saved are lost at the end.
int setMode(ChannelAddress channelAddress, bool enable);
int readMode(ChannelAddress channelAddress, bool &isCalibrating);
/// The new points of all the values of the module, with one remark.
int save(ChannelAddress channelAddress, const std::string &remark);

/// The value is calibrated now: a module sets its output, and its range.
int select(const CalibratedValue &value);
/// Its output is safe again.
int deselect(const CalibratedValue &value);
int readIsSelected(const CalibratedValue &value, bool &isSelected);
/// The value of the channel that is calibrated now, whoever selected it (the calibration
/// pages, SCPI): its index in the channel, NO_VALUE if none is.
int readSelectedIndex(ChannelAddress channelAddress, int &index);

/// The point (0, 1) of the selected value: the level is set, or it is the one applied.
int setLevel(const CalibratedValue &value, int point, float level);
/// The measured value of the last point given to setLevel: entered by the user, or
/// measured by the module now.
int setMeasuredValue(const CalibratedValue &value, float measuredValue);
int measure(const CalibratedValue &value);
/// The new points of the value are dropped, it keeps its saved calibration.
int dropPoints(const CalibratedValue &value);

/// What an input measures now, NAN if nothing.
float readMeasuredValue(const CalibratedValue &value);
/// OUTPUT_MODE_ANY: the output is not in regulation, or not known
OutputMode readOutputMode(const CalibratedValue &value);

} // namespace calibration
} // namespace eez
