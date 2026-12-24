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

// The data logging commands: INITiate:DLOG, ABORt:DLOG and SENSe:DLOG. The
// parameters of the next recording (dlog_record::g_recordingParameters) can
// be changed only while no recording is initiated or running.

#include <eez/conf-internal.h>

#include <stdio.h>

#include <string>

#include <bb3/firmware.h>

#include <bb3/scpi/scpi.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/dlog/recording_file.h>

namespace eez {
namespace scpi {

using dlog_record::g_recordingParameters;

static const scpi_choice_def_t scaleChoice[] = {
    { "LINear", dlog_file::SCALE_LINEAR },
    { "LOGarithmic", dlog_file::SCALE_LOGARITHMIC },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

////////////////////////////////////////////////////////////////////////////////

// The parameters can be changed: no recording is initiated or running.
static bool checkIdle(scpi_t *context) {
    if (!dlog_record::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_DLOG_NOT_IDLE);
        return false;
    }
    return true;
}

// A string parameter of at most maxLength characters, copied to text.
static bool getTextParam(scpi_t *context, char *text, size_t maxLength, int16_t tooLongError) {
    const char *param;
    size_t len;
    if (!SCPI_ParamCharacters(context, &param, &len, true)) {
        return false;
    }

    if (len > maxLength) {
        SCPI_ErrorPush(context, tooLongError);
        return false;
    }

    memcpy(text, param, len);
    text[len] = 0;
    return true;
}

////////////////////////////////////////////////////////////////////////////////

static scpi_result_t resultOf(scpi_t *context, int err) {
    if (err != SCPI_ERROR_NO_ERROR) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_abortDlog(scpi_t *context) {
    return resultOf(context, dlog_record::abortAndWait());
}

static scpi_result_t initiate(scpi_t *context, bool trace) {
    char filePath[MAX_PATH_LENGTH + 1];
    bool hasFile = true;
    if (!getFilePath(context, filePath, trace, trace ? nullptr : &hasFile)) {
        return SCPI_RES_ERR;
    }
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    stringCopy(g_recordingParameters.filePath, sizeof(g_recordingParameters.filePath), hasFile ? filePath : "");

    return resultOf(context, trace ? dlog_record::initiateTrace() : dlog_record::initiate());
}

scpi_result_t scpi_cmd_initiateDlog(scpi_t *context) {
    return initiate(context, false);
}

scpi_result_t scpi_cmd_initiateDlogTrace(scpi_t *context) {
    return initiate(context, true);
}

////////////////////////////////////////////////////////////////////////////////
// What is logged: SENSe:DLOG:ITEM...
//
// An item is addressed by the label of the module and its channel, e.g.
// "U",(@101), "AIN1",(@303) or "DIN3",(@301). The fields of BB3+ itself (the
// push port slot 0) are on the channel (@0): "DIN1",(@0). The items are the
// columns of the recording, in their order.

using dlog_record::DlogItem;

static const ChannelAddress BB3_CHANNEL(DlogItem::SLOT_BB3, 0);

// The channels of an item or of the catalog: module channels (@scc[,...]),
// or (@0) alone, the channel of BB3+ itself.
static bool getItemChannelList(scpi_t *context, scpi_parameter_t &parameter, ChannelList &channelList) {
    if (parameter.type == SCPI_TOKEN_PROGRAM_EXPRESSION) {
        bool isRange;
        int32_t valueFrom;
        int32_t valueTo;
        scpi_expr_result_t result = SCPI_ExprNumericListEntryInt(context, &parameter, 0, &isRange, &valueFrom, &valueTo);
        if (result == SCPI_EXPR_ERROR) {
            // libscpi pushed the error
            return false;
        }
        if (result == SCPI_EXPR_OK && !isRange && valueFrom == 0) {
            result = SCPI_ExprNumericListEntryInt(context, &parameter, 1, &isRange, &valueFrom, &valueTo);
            if (result == SCPI_EXPR_OK) {
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            }
            if (result != SCPI_EXPR_NO_MORE) {
                return false;
            }
            channelList.numChannels = 1;
            channelList.channels[0] = BB3_CHANNEL;
            return true;
        }
    }
    return getChannelListFromParam(context, parameter, channelList, true);
}

// The item index (n - 1) of SENSe:DLOG:ITEM<n>, n from 1 to maxN.
static bool getItemIndex(scpi_t *context, int maxN, int &itemIndex) {
    int32_t n = 1;
    SCPI_CommandNumbers(context, &n, 1, 1);
    if (n < 1 || n > maxN) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return false;
    }
    itemIndex = n - 1;
    return true;
}

// (@scc) of the channel, (@0) of BB3+ itself
static void resultChannel(scpi_t *context, ChannelAddress channelAddress) {
    char text[20];
    if (channelAddress.slotIndex == DlogItem::SLOT_BB3) {
        stringCopy(text, sizeof(text), "(@0)");
    } else {
        snprintf(text, sizeof(text), "(@%d%02d)", channelAddress.slotIndex + 1, channelAddress.channelIndex + 1);
    }
    SCPI_ResultCharacters(context, text, strlen(text));
}

// "<label>",(@scc) of the item
static void resultItem(scpi_t *context, const dlog_record::DlogItem &item) {
    char label[dlog_record::ITEM_LABEL_SIZE];
    dlog_record::getItemLabel(item, label, sizeof(label));
    SCPI_ResultText(context, label);
    ChannelAddress channelAddress;
    if (dlog_record::getItemChannel(item, channelAddress)) {
        resultChannel(context, channelAddress);
    } else {
        // the module is gone
        SCPI_ResultText(context, "");
    }
}

// SENSe:DLOG:ITEM<n> "<label>",(@scc|@0): sets item n, n from 1 to the item
// count + 1 (replaces or appends)
scpi_result_t scpi_cmd_senseDlogItem(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int itemIndex;
    if (!getItemIndex(context, MIN(g_recordingParameters.numDlogItems + 1, MAX_NUM_OF_Y_AXES), itemIndex)) {
        return SCPI_RES_ERR;
    }

    // a longer label is not a label of any item
    char label[dlog_record::ITEM_LABEL_SIZE];
    if (!getTextParam(context, label, sizeof(label) - 1, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE)) {
        return SCPI_RES_ERR;
    }

    scpi_parameter_t parameter;
    if (!SCPI_Parameter(context, &parameter, TRUE)) {
        return SCPI_RES_ERR;
    }
    ChannelList channelList;
    if (!getItemChannelList(context, parameter, channelList)) {
        return SCPI_RES_ERR;
    }
    if (channelList.numChannels != 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    dlog_record::DlogItem item;
    if (!dlog_record::findLoggableItem(channelList.channels[0], label, item)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    int err = g_recordingParameters.setDlogItem(itemIndex, item);
    if (err != SCPI_ERROR_NO_ERROR) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// SENSe:DLOG:ITEM<n>?
scpi_result_t scpi_cmd_senseDlogItemQ(scpi_t *context) {
    int itemIndex;
    if (!getItemIndex(context, g_recordingParameters.numDlogItems, itemIndex)) {
        return SCPI_RES_ERR;
    }

    resultItem(context, g_recordingParameters.dlogItems[itemIndex]);

    return SCPI_RES_OK;
}

// SENSe:DLOG:ITEM<n>:DELete: the later items move up
scpi_result_t scpi_cmd_senseDlogItemDelete(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int itemIndex;
    if (!getItemIndex(context, g_recordingParameters.numDlogItems, itemIndex)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.deleteDlogItem(itemIndex);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogItemCountQ(scpi_t *context) {
    SCPI_ResultInt(context, g_recordingParameters.numDlogItems);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogItemClear(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.clearDlogItems();

    return SCPI_RES_OK;
}

// SENSe:DLOG:ITEM:CATalog? [(@scc[,...])|(@0)]: "<label>",(@scc) of each item
// that can be logged on the channels, without the parameter on all the
// channels (BB3+ itself first)
scpi_result_t scpi_cmd_senseDlogItemCatalogQ(scpi_t *context) {
    ChannelList channelList;
    scpi_parameter_t parameter;
    if (SCPI_Parameter(context, &parameter, FALSE)) {
        if (!getItemChannelList(context, parameter, channelList)) {
            return SCPI_RES_ERR;
        }
    } else if (SCPI_ParamErrorOccurred(context)) {
        return SCPI_RES_ERR;
    } else {
        channelList.numChannels = 0;
        channelList.channels[channelList.numChannels++] = BB3_CHANNEL;
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            int numChannels = (int)g_slots[slotIndex]->numChannels;
            for (int channelIndex = 0; channelIndex < numChannels && channelList.numChannels < MAX_NUM_CH_IN_CH_LIST; channelIndex++) {
                channelList.channels[channelList.numChannels++] = ChannelAddress(slotIndex, channelIndex);
            }
        }
    }

    bool empty = true;
    for (int i = 0; i < channelList.numChannels; i++) {
        int numItems = dlog_record::getNumLoggableItems(channelList.channels[i]);
        for (int itemIndex = 0; itemIndex < numItems; itemIndex++) {
            dlog_record::DlogItem item;
            if (dlog_record::getLoggableItem(channelList.channels[i], itemIndex, item)) {
                resultItem(context, item);
                empty = false;
            }
        }
    }

    if (empty) {
        SCPI_ResultText(context, "");
    }

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Period and duration

scpi_result_t scpi_cmd_senseDlogPeriod(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    float min = dlog_record::getMinPeriod();
    float max = MIN(g_recordingParameters.duration, dlog_record::PERIOD_MAX);
    float period;
    if (!getNumberParam(context, UNIT_SECOND, min, max, dlog_record::PERIOD_DEFAULT, period)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.period = period;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogPeriodQ(scpi_t *context) {
    resultNumber(context, g_recordingParameters.period);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTime(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    float min = MAX(dlog_record::DURATION_MIN, g_recordingParameters.period);
    float duration;
    if (!getNumberParam(context, UNIT_SECOND, min, dlog_record::DURATION_MAX, dlog_record::DURATION_DEFAULT, duration)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.duration = duration;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTimeQ(scpi_t *context) {
    resultNumber(context, g_recordingParameters.duration);
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Only of a recording of the field history

scpi_result_t scpi_cmd_senseDlogBefore(scpi_t *context) {
    float before;
    if (!checkIdle(context) ||
        !getNumberParam(context, UNIT_SECOND, dlog_record::BEFORE_MIN, dlog_record::BEFORE_MAX, dlog_record::BEFORE_DEFAULT, before)) {
        return SCPI_RES_ERR;
    }
    g_recordingParameters.before = before;
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogBeforeQ(scpi_t *context) {
    resultNumber(context, g_recordingParameters.before);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogName(scpi_t *context) {
    std::string name;
    if (!checkIdle(context) || !getStringParam(context, name, dlog_record::MAX_NAME_LENGTH)) {
        return SCPI_RES_ERR;
    }
    stringCopy(g_recordingParameters.name, sizeof(g_recordingParameters.name), name.c_str());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogNameQ(scpi_t *context) {
    SCPI_ResultText(context, g_recordingParameters.name);
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// A trace recording: SENSe:DLOG:TRACe:...

scpi_result_t scpi_cmd_senseDlogTraceRemark(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    if (!getTextParam(context, g_recordingParameters.comment, dlog_file::MAX_COMMENT_LENGTH, SCPI_ERROR_TOO_MUCH_DATA)) {
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceRemarkQ(scpi_t *context) {
    SCPI_ResultText(context, g_recordingParameters.comment);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXUnit(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int32_t unit;
    if (!SCPI_ParamChoice(context, unitChoice, &unit, true)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.xAxis.unit = (Unit)unit;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXUnitQ(scpi_t *context) {
    resultChoiceName(context, unitChoice, g_recordingParameters.xAxis.unit);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXStep(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    float step;
    if (!getNumberParam(context, g_recordingParameters.xAxis.unit, step)) {
        return SCPI_RES_ERR;
    }
    if (step <= 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    g_recordingParameters.xAxis.step = step;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXStepQ(scpi_t *context) {
    resultNumber(context, g_recordingParameters.xAxis.step);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXScale(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int32_t scaleType;
    if (!SCPI_ParamChoice(context, scaleChoice, &scaleType, true)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.xAxis.scaleType = (dlog_file::ScaleType)scaleType;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXScaleQ(scpi_t *context) {
    resultChoiceName(context, scaleChoice, g_recordingParameters.xAxis.scaleType);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXLabel(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    if (!getTextParam(context, g_recordingParameters.xAxis.label, dlog_file::MAX_LABEL_LENGTH, SCPI_ERROR_TOO_MUCH_DATA)) {
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXLabelQ(scpi_t *context) {
    SCPI_ResultText(context, g_recordingParameters.xAxis.label);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXRangeMin(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    float min;
    if (!getNumberParam(context, g_recordingParameters.xAxis.unit, min)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.xAxis.range.min = min;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXRangeMinQ(scpi_t *context) {
    resultNumber(context, g_recordingParameters.xAxis.range.min);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXRangeMax(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    float max;
    if (!getNumberParam(context, g_recordingParameters.xAxis.unit, max)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.xAxis.range.max = max;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceXRangeMaxQ(scpi_t *context) {
    resultNumber(context, g_recordingParameters.xAxis.range.max);
    return SCPI_RES_OK;
}

// The Y axis of the command: SENSe:DLOG:TRACe:Y<n>:... is the axis of column
// n, without the number the default Y axis (yAxisIndex -1). A set command can
// add columns, a query only reads the existing ones.
static bool getYAxisIndex(scpi_t *context, bool forSet, int &yAxisIndex) {
    int32_t n = 0;
    SCPI_CommandNumbers(context, &n, 1, 0);
    yAxisIndex = n - 1;

    int numYAxes = forSet ? MAX_NUM_OF_Y_AXES : g_recordingParameters.numYAxes;
    if (yAxisIndex < -1 || yAxisIndex >= numYAxes) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return false;
    }

    return true;
}

static dlog_file::YAxis &getYAxis(int yAxisIndex) {
    return yAxisIndex == -1 ? g_recordingParameters.yAxis : g_recordingParameters.yAxes[yAxisIndex];
}

// The unit of the Y axis, unknown for a column not added yet (initYAxis).
static Unit getYAxisUnit(int yAxisIndex) {
    return yAxisIndex < g_recordingParameters.numYAxes ? getYAxis(yAxisIndex).unit : UNIT_UNKNOWN;
}

// Adds the columns up to the Y axis, each a copy of the default Y axis.
static void addYAxes(int yAxisIndex) {
    while (g_recordingParameters.numYAxes <= yAxisIndex) {
        g_recordingParameters.initYAxis(g_recordingParameters.numYAxes);
        g_recordingParameters.numYAxes++;
    }
}

scpi_result_t scpi_cmd_senseDlogTraceYUnit(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int yAxisIndex;
    if (!getYAxisIndex(context, true, yAxisIndex)) {
        return SCPI_RES_ERR;
    }

    int32_t unit;
    if (!SCPI_ParamChoice(context, unitChoice, &unit, true)) {
        return SCPI_RES_ERR;
    }

    addYAxes(yAxisIndex);

    getYAxis(yAxisIndex).unit = (Unit)unit;
    if (yAxisIndex == -1) {
        // also the columns
        for (int i = 0; i < g_recordingParameters.numYAxes; i++) {
            g_recordingParameters.yAxes[i].unit = (Unit)unit;
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceYUnitQ(scpi_t *context) {
    int yAxisIndex;
    if (!getYAxisIndex(context, false, yAxisIndex)) {
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, unitChoice, getYAxis(yAxisIndex).unit);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceYLabel(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int yAxisIndex;
    if (!getYAxisIndex(context, true, yAxisIndex)) {
        return SCPI_RES_ERR;
    }

    char label[dlog_file::MAX_LABEL_LENGTH + 1];
    if (!getTextParam(context, label, dlog_file::MAX_LABEL_LENGTH, SCPI_ERROR_TOO_MUCH_DATA)) {
        return SCPI_RES_ERR;
    }

    addYAxes(yAxisIndex);

    stringCopy(getYAxis(yAxisIndex).label, sizeof(label), label);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceYLabelQ(scpi_t *context) {
    int yAxisIndex;
    if (!getYAxisIndex(context, false, yAxisIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultText(context, getYAxis(yAxisIndex).label);

    return SCPI_RES_OK;
}

static scpi_result_t setYRange(scpi_t *context, bool max) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int yAxisIndex;
    if (!getYAxisIndex(context, true, yAxisIndex)) {
        return SCPI_RES_ERR;
    }

    float value;
    if (!getNumberParam(context, getYAxisUnit(yAxisIndex), value)) {
        return SCPI_RES_ERR;
    }

    addYAxes(yAxisIndex);

    auto setRange = [max, value](dlog_file::YAxis &yAxis) {
        if (max) {
            yAxis.range.max = value;
        } else {
            yAxis.range.min = value;
        }
    };

    setRange(getYAxis(yAxisIndex));
    if (yAxisIndex == -1) {
        // also the columns
        for (int i = 0; i < g_recordingParameters.numYAxes; i++) {
            setRange(g_recordingParameters.yAxes[i]);
        }
    }

    return SCPI_RES_OK;
}

static scpi_result_t getYRange(scpi_t *context, bool max) {
    int yAxisIndex;
    if (!getYAxisIndex(context, false, yAxisIndex)) {
        return SCPI_RES_ERR;
    }

    auto &yAxis = getYAxis(yAxisIndex);
    resultNumber(context, max ? yAxis.range.max : yAxis.range.min);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceYRangeMin(scpi_t *context) {
    return setYRange(context, false);
}

scpi_result_t scpi_cmd_senseDlogTraceYRangeMinQ(scpi_t *context) {
    return getYRange(context, false);
}

scpi_result_t scpi_cmd_senseDlogTraceYRangeMax(scpi_t *context) {
    return setYRange(context, true);
}

scpi_result_t scpi_cmd_senseDlogTraceYRangeMaxQ(scpi_t *context) {
    return getYRange(context, true);
}

scpi_result_t scpi_cmd_senseDlogTraceYScale(scpi_t *context) {
    if (!checkIdle(context)) {
        return SCPI_RES_ERR;
    }

    int32_t scaleType;
    if (!SCPI_ParamChoice(context, scaleChoice, &scaleType, true)) {
        return SCPI_RES_ERR;
    }

    g_recordingParameters.yAxisScaleType = (dlog_file::ScaleType)scaleType;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceYScaleQ(scpi_t *context) {
    resultChoiceName(context, scaleChoice, g_recordingParameters.yAxisScaleType);
    return SCPI_RES_OK;
}

// A row: a value for each column, in the unit of its Y axis.
scpi_result_t scpi_cmd_senseDlogTraceData(scpi_t *context) {
    if (!dlog_record::isTraceExecuting()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    const auto &parameters = recording_file::getParameters();

    float values[MAX_NUM_OF_Y_AXES];
    for (int yAxisIndex = 0; yAxisIndex < parameters.numYAxes; yAxisIndex++) {
        if (!getNumberParam(context, parameters.yAxes[yAxisIndex].unit, values[yAxisIndex])) {
            return SCPI_RES_ERR;
        }
    }

    dlog_record::logTraceRow(values);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogClear(scpi_t *context) {
    dlog_record::abortAndWait();
    dlog_record::reset();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseDlogTraceBookmark(scpi_t *context) {
    if (!dlog_record::isExecuting()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    char text[dlog_file::MAX_BOOKMARK_TEXT_LEN + 1];
    if (!getTextParam(context, text, dlog_file::MAX_BOOKMARK_TEXT_LEN, SCPI_ERROR_CHARACTER_DATA_TOO_LONG)) {
        return SCPI_RES_ERR;
    }

    dlog_record::logBookmark(text, strlen(text));

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
