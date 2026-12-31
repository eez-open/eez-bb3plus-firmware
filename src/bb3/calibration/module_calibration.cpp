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

#include <eez/conf-internal.h>

#include <stdio.h>

#include <bb3/firmware.h>

#include <bb3/calibration/module_calibration.h>
#include <bb3/module/module-scpi-client.h>

namespace eez {
namespace calibration {

using modules::ScpiClient;
using modules::ScpiResult;

// CALibration:VALue:INFO?: unit, min, max, resolution, source, mode
static const size_t NUM_INFO_ITEMS = 6;
static const int SOURCE_MODULE = 1;

static ScpiClient getClient(const CalibratedValue &value) {
    return ScpiClient(value.channelAddress);
}

std::string formatShort(float number, const ValueInfo &info, bool withSign) {
    char text[32];
    snprintf(text, sizeof(text), withSign ? "%+g %s" : "%g %s", number, getUnitName(info.unit));
    return text;
}

int readValues(int slotIndex, std::vector<CalibratedValue> &values) {
    values.clear();

    ScpiClient client(slotIndex);
    if (!client.has("CAL:CAT?")) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    ScpiResult channels;
    int err = client.query("CAL:CAT?", channels);

    std::vector<CalibratedValue> newValues;
    for (size_t i = 0; !err && i < channels.count(); i++) {
        // the numbers of the channels start with 1
        int channel = 1;
        channels.getInt(i, channel);

        CalibratedValue value;
        value.channelAddress = ChannelAddress(slotIndex, channel - 1);

        ScpiResult names;
        ScpiResult states;
        err = getClient(value).query("CAL:VAL:CAT?", names);
        if (!err) {
            err = getClient(value).query("CAL:VAL:STAT?", states);
        }
        for (size_t j = 0; !err && j < names.count(); j++) {
            value.index = (int)j;
            names.getText(j, value.name);
            int state = VALUE_STATE_NOT_CALIBRATED;
            states.getInt(j, state);
            value.state = (ValueState)state;
            newValues.push_back(value);
        }
    }

    if (!err) {
        values = newValues;
    }
    return err;
}

int readInfo(const CalibratedValue &value, ValueInfo &info) {
    info = ValueInfo();
    ScpiResult result;
    int err = getClient(value).query("CAL:VAL:INFO?", { value.index }, result);
    if (err) {
        return err;
    }
    if (result.count() < NUM_INFO_ITEMS) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }

    std::string unit;
    result.getText(0, unit);
    info.unit = unit == "A" ? UNIT_AMPER : UNIT_VOLT;
    result.getNumber(1, info.min);
    result.getNumber(2, info.max);
    result.getNumber(3, info.resolution);
    int source = 0;
    result.getInt(4, source);
    info.isInput = source == SOURCE_MODULE;
    int mode = OUTPUT_MODE_ANY;
    result.getInt(5, mode);
    info.outputMode = (OutputMode)mode;
    return 0;
}

int readPoints(const CalibratedValue &value, std::vector<Point> &points) {
    points.clear();
    ScpiResult result;
    int err = getClient(value).query("CAL:POIN:CAT?", { value.index }, result);
    for (size_t i = 0; !err && i + 1 < result.count(); i += 2) {
        Point point;
        result.getNumber(i, point.level);
        result.getNumber(i + 1, point.value);
        points.push_back(point);
    }
    return err;
}

int readSavedInfo(const CalibratedValue &value, SavedInfo &info) {
    info = SavedInfo();
    ScpiClient client = getClient(value);

    ScpiResult result;
    int err = client.query("CAL:STAT?", result);
    if (!err) {
        result.getBool(0, info.isUsed);
        // in an integer: a float doesn't have enough digits for a date
        int date = 0;
        err = client.queryInt("CAL:DATE?", { value.index }, date);
        info.date = (uint32_t)date;
    }
    if (!err) {
        err = client.query("CAL:REM?", { value.index }, result);
        result.getText(0, info.remark);
    }
    return err;
}

int setUsed(ChannelAddress channelAddress, bool isUsed) {
    return ScpiClient(channelAddress).command("CAL:STAT", { isUsed });
}

////////////////////////////////////////////////////////////////////////////////

int setMode(ChannelAddress channelAddress, bool enable) {
    return ScpiClient(channelAddress).command("CAL", { enable });
}

int readMode(ChannelAddress channelAddress, bool &isCalibrating) {
    isCalibrating = false;
    ScpiResult result;
    int err = ScpiClient(channelAddress).query("CAL?", result);
    if (!err) {
        result.getBool(0, isCalibrating);
    }
    return err;
}

int save(ChannelAddress channelAddress, const std::string &remark) {
    ScpiClient client(channelAddress);
    int err = client.command("CAL:REM", { remark.c_str() });
    return err ? err : client.command("CAL:SAVE");
}

////////////////////////////////////////////////////////////////////////////////

int select(const CalibratedValue &value) {
    return getClient(value).command("CAL:VAL", { value.index });
}

int deselect(const CalibratedValue &value) {
    return getClient(value).command("CAL:VAL", { NO_VALUE });
}

int readIsSelected(const CalibratedValue &value, bool &isSelected) {
    int index;
    int err = readSelectedIndex(value.channelAddress, index);
    isSelected = !err && index == value.index;
    return err;
}

int readSelectedIndex(ChannelAddress channelAddress, int &index) {
    index = NO_VALUE;
    return ScpiClient(channelAddress).queryInt("CAL:VAL?", index);
}

int setLevel(const CalibratedValue &value, int point, float level) {
    return getClient(value).command("CAL:POIN:LEV", { point + 1, level });
}

int setMeasuredValue(const CalibratedValue &value, float measuredValue) {
    return getClient(value).command("CAL:POIN:DATA", { measuredValue });
}

int measure(const CalibratedValue &value) {
    return getClient(value).command("CAL:POIN:DATA");
}

int dropPoints(const CalibratedValue &value) {
    return getClient(value).command("CAL:POIN:DEL", { value.index });
}

float readMeasuredValue(const CalibratedValue &value) {
    float measuredValue;
    return getClient(value).queryNumber("CAL:POIN:MEAS?", measuredValue) == 0 ? measuredValue : NAN;
}

OutputMode readOutputMode(const CalibratedValue &value) {
    ScpiResult result;
    std::string mode;
    if (getClient(value).query("OUTP:MODE?", result) == 0) {
        result.getText(0, mode);
    }
    return mode == "CV" ? OUTPUT_MODE_CV : mode == "CC" ? OUTPUT_MODE_CC : OUTPUT_MODE_ANY;
}

} // namespace calibration
} // namespace eez
