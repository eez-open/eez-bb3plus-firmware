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

// The field history commands: SENSe:HISTory (bb3/history/history.h). The times
// are UTC, seconds since 1970.

#include <eez/conf-internal.h>

#include <math.h>

#include <string>
#include <utility>
#include <vector>

#include <eez/core/unit.h>

#include <bb3/dlog/dlog_parameters.h>
#include <bb3/firmware.h>
#include <bb3/history/history.h>
#include <bb3/history/range_measurement.h>
#include <bb3/persist_conf.h>
#include <bb3/push/push.h>
#include <bb3/scpi/params.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace scpi {

static const size_t MAX_BOOKMARK_LENGTH = 200;
static const size_t MAX_NAME_LENGTH = 200;
// the fields or the condition of a rule
static const size_t MAX_RULE_TEXT_LENGTH = 1000;

static const uint32_t DEFAULT_DATA_POINTS = 1000;

static const uint32_t DEFAULT_EVENTS = 100;
static const uint32_t MAX_EVENTS = 1000;

// seconds of a row
static const double MIN_EXPORT_PERIOD = 1e-6;
static const double MAX_EXPORT_PERIOD = 86400;

////////////////////////////////////////////////////////////////////////////////

// an optional integer parameter, value is the default
static bool getCountParam(scpi_t *context, uint32_t &value, uint32_t min, uint32_t max) {
    uint32_t param;
    if (!SCPI_ParamUInt32(context, &param, false)) {
        return !SCPI_ParamErrorOccurred(context);
    }
    if (param < min || param > max) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    value = param;
    return true;
}

static bool checkResult(scpi_t *context, history::Result result) {
    if (result == history::RESULT_OK) {
        return true;
    }
    SCPI_ErrorPush(context,
        result == history::RESULT_NOT_FOUND ? SCPI_ERROR_ILLEGAL_PARAMETER_VALUE :
        result == history::RESULT_PROTECTED || result == history::RESULT_BUSY ? SCPI_ERROR_EXECUTION_ERROR :
        result == history::RESULT_TOO_BIG ? SCPI_ERROR_TOO_MUCH_DATA :
        result == history::RESULT_DISK_FULL ? SCPI_ERROR_MEDIA_FULL :
        SCPI_ERROR_MASS_STORAGE_ERROR);
    return false;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_senseHistoryBookmark(scpi_t *context) {
    std::string text;
    if (!getStringParam(context, text, MAX_BOOKMARK_LENGTH)) {
        return SCPI_RES_ERR;
    }

    int slotIndex = -1;
    int channelIndex = -1;
    double time = NAN;
    scpi_parameter_t param;
    bool hasParam = SCPI_Parameter(context, &param, false);
    if (hasParam && param.type == SCPI_TOKEN_PROGRAM_EXPRESSION) {
        ChannelList channelList;
        if (!getChannelListFromParam(context, param, channelList, true)) {
            return SCPI_RES_ERR;
        }
        if (channelList.numChannels != 1) {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
        slotIndex = channelList.channels[0].slotIndex;
        channelIndex = channelList.channels[0].channelIndex;
        hasParam = SCPI_Parameter(context, &param, false);
    }
    if (SCPI_ParamErrorOccurred(context)) {
        return SCPI_RES_ERR;
    }
    if (hasParam) {
        if (!SCPI_ParamToDouble(context, &param, &time)) {
            SCPI_ErrorPush(context, SCPI_ERROR_DATA_TYPE_ERROR);
            return SCPI_RES_ERR;
        }
        if (!(time >= 0 && time <= history::getTime())) {
            SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
            return SCPI_RES_ERR;
        }
    }

    if (!history::addEvent(history::EVENT_BOOKMARK, slotIndex, channelIndex, text.c_str(), time)) {
        SCPI_ErrorPush(context, SCPI_ERROR_MASS_STORAGE_ERROR);
        return SCPI_RES_ERR;
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryTimeQ(scpi_t *context) {
    resultNumber(context, round(history::getTime() * 1000) / 1000);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryCatalogQ(scpi_t *context) {
    std::vector<history::CatalogEntry> catalog;
    if (!checkResult(context, history::getCatalog(catalog))) {
        return SCPI_RES_ERR;
    }
    for (const auto &entry : catalog) {
        const history::FieldInfo &info = entry.field.info;
        SCPI_ResultText(context, entry.source.key.c_str());
        SCPI_ResultText(context, info.name.c_str());
        SCPI_ResultText(context, info.label.c_str());
        SCPI_ResultText(context, info.color.c_str());
        SCPI_ResultInt(context, info.channel + 1);
        SCPI_ResultText(context, getUnitName((Unit)info.unit));
        SCPI_ResultInt(context, info.bits);
        resultNumber(context, (double)entry.field.firstTime);
        resultNumber(context, (double)entry.field.lastTime);
    }
    if (catalog.empty()) {
        SCPI_ResultText(context, "");
    }
    return SCPI_RES_OK;
}

// A field of the history, or of a recording if the id is not 0.
struct FieldQuery {
    int64_t recordingId = 0;
    std::string source;
    std::string field;
};

static bool getFieldQueryParams(scpi_t *context, bool isRecording, FieldQuery &query) {
    if (isRecording) {
        if (!SCPI_ParamInt64(context, &query.recordingId, true)) {
            return false;
        }
        if (query.recordingId <= 0) {
            return checkResult(context, history::RESULT_NOT_FOUND);
        }
    }
    return getStringParam(context, query.source, MAX_NAME_LENGTH) && getStringParam(context, query.field, MAX_NAME_LENGTH);
}

static scpi_result_t resultData(scpi_t *context, const std::vector<history::DataPoint> &data) {
    SCPI_ResultUInt32(context, (uint32_t)data.size());
    for (const auto &point : data) {
        // microseconds, as in the files
        resultNumber(context, round(point.time * 1e6) / 1e6);
        resultNumber(context, (float)point.length);
        resultNumber(context, point.record.min);
        resultNumber(context, point.record.max);
        resultNumber(context, point.record.avg);
        resultNumber(context, point.record.validTime);
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryDataQ(scpi_t *context) {
    std::string source;
    std::string field;
    double from;
    double to;
    uint32_t maxPoints = DEFAULT_DATA_POINTS;
    if (!getStringParam(context, source, MAX_NAME_LENGTH) || !getStringParam(context, field, MAX_NAME_LENGTH) ||
        !getTimeRangeParams(context, from, to) || !getCountParam(context, maxPoints, 1, history::MAX_DATA_POINTS)) {
        return SCPI_RES_ERR;
    }

    std::vector<history::DataPoint> data;
    if (!checkResult(context, history::getData(source, field, from, to, maxPoints, data))) {
        return SCPI_RES_ERR;
    }
    return resultData(context, data);
}

static scpi_result_t resultSampleAt(scpi_t *context, bool isRecording) {
    FieldQuery query;
    double time;
    if (!getFieldQueryParams(context, isRecording, query) || !getRangeParam(context, time, 0, MAX_TIME)) {
        return SCPI_RES_ERR;
    }
    history::DataPoint point;
    history::Result result = query.recordingId ? history::getRecordingSampleAt(query.recordingId, query.source, query.field, time, point)
                                               : history::getSampleAt(query.source, query.field, time, point);
    if (!checkResult(context, result)) {
        return SCPI_RES_ERR;
    }
    std::vector<history::DataPoint> data;
    if (point.record.validTime > 0) {
        data.push_back(point);
    }
    return resultData(context, data);
}

scpi_result_t scpi_cmd_senseHistorySampleQ(scpi_t *context) {
    return resultSampleAt(context, false);
}

static bool getMeasuredRangeParams(scpi_t *context, bool isRecording, history::RangeMeasurement::Range &range) {
    FieldQuery query;
    if (!getFieldQueryParams(context, isRecording, query) || !getTimeRangeParams(context, range.from, range.to) ||
        (!SCPI_ParamBool(context, &range.areSamplesNeeded, false) && SCPI_ParamErrorOccurred(context))) {
        return false;
    }
    range.recordingId = query.recordingId;
    range.sourceKey = query.source;
    range.fieldName = query.field;
    return true;
}

static scpi_result_t resultStatistics(scpi_t *context, bool isRecording) {
    history::RangeMeasurement::Range range;
    history::RangeMeasurement measurement;
    if (!getMeasuredRangeParams(context, isRecording, range) || !checkResult(context, measurement.start(range))) {
        return SCPI_RES_ERR;
    }
    measurement.measureSamples([] { return false; });
    for (double value : measurement.getValues()) {
        resultNumber(context, value);
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryStatisticsQ(scpi_t *context) {
    return resultStatistics(context, false);
}

static bool getRecordingParam(scpi_t *context, int64_t &id) {
    return SCPI_ParamInt64(context, &id, true);
}

// err: 0 or a SCPI error
static scpi_result_t finishCommand(scpi_t *context, int err) {
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }
    return SCPI_RES_OK;
}

static scpi_result_t requestHistory(scpi_t *context, bool isRecording) {
    uint32_t id;
    int64_t recordingId = 0;
    std::string source;
    std::string field;
    double from;
    double to;
    uint32_t maxPoints = DEFAULT_DATA_POINTS;
    if (!SCPI_ParamUInt32(context, &id, true) || (isRecording && !getRecordingParam(context, recordingId)) ||
        !getStringParam(context, source, MAX_NAME_LENGTH) || !getStringParam(context, field, MAX_NAME_LENGTH) ||
        !getTimeRangeParams(context, from, to) || !getCountParam(context, maxPoints, 1, history::MAX_REQUEST_POINTS)) {
        return SCPI_RES_ERR;
    }
    if (isRecording && recordingId <= 0) {
        checkResult(context, history::RESULT_NOT_FOUND);
        return SCPI_RES_ERR;
    }
    return finishCommand(context, push::requestHistory(context, id, recordingId, source, field, from, to, maxPoints));
}

scpi_result_t scpi_cmd_senseHistoryRequest(scpi_t *context) {
    return requestHistory(context, false);
}

static scpi_result_t requestStatistics(scpi_t *context, bool isRecording) {
    uint32_t id;
    history::RangeMeasurement::Range range;
    if (!SCPI_ParamUInt32(context, &id, true) || !getMeasuredRangeParams(context, isRecording, range)) {
        return SCPI_RES_ERR;
    }
    return finishCommand(context, push::requestStatistics(context, id, range));
}

scpi_result_t scpi_cmd_senseHistoryRequestStatistics(scpi_t *context) {
    return requestStatistics(context, false);
}

scpi_result_t scpi_cmd_senseHistoryRequestStatisticsAbort(scpi_t *context) {
    uint32_t id;
    if (!SCPI_ParamUInt32(context, &id, true)) {
        return SCPI_RES_ERR;
    }
    return finishCommand(context, push::abortStatistics(context, id));
}

scpi_result_t scpi_cmd_senseHistoryEventsQ(scpi_t *context) {
    double from;
    double to;
    uint32_t count = DEFAULT_EVENTS;
    uint32_t offset = 0;
    if (!getTimeRangeParams(context, from, to, true) || !getCountParam(context, count, 1, MAX_EVENTS) ||
        !getCountParam(context, offset, 0, UINT32_MAX)) {
        return SCPI_RES_ERR;
    }

    std::vector<history::Event> events;
    if (!checkResult(context, history::getEvents(from, to, count, offset, events))) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt32(context, (uint32_t)events.size());
    for (const auto &event : events) {
        // milliseconds are enough
        resultNumber(context, round(event.time * 1000) / 1000);
        SCPI_ResultText(context, event.type.c_str());
        SCPI_ResultText(context, event.sourceKey.c_str());
        SCPI_ResultInt(context, event.slotIndex + 1);
        SCPI_ResultInt(context, event.channelIndex + 1);
        SCPI_ResultText(context, event.field.c_str());
        resultNumber(context, (float)event.value);
        SCPI_ResultText(context, event.text.c_str());
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryIntegralQ(scpi_t *context) {
    std::string source;
    std::string field;
    double from;
    double to;
    if (!getStringParam(context, source, MAX_NAME_LENGTH) || !getStringParam(context, field, MAX_NAME_LENGTH) ||
        !getTimeRangeParams(context, from, to)) {
        return SCPI_RES_ERR;
    }
    history::Statistics statistics;
    if (!checkResult(context, history::getStatistics(source, field, from, to, statistics))) {
        return SCPI_RES_ERR;
    }
    resultNumber(context, statistics.integral);
    resultNumber(context, statistics.time);
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The export

// the source and the field, once or more times
static bool getFieldsParam(scpi_t *context, std::vector<std::pair<std::string, std::string>> &fields) {
    std::string source;
    std::string field;
    while (getStringParam(context, source, MAX_NAME_LENGTH, fields.empty())) {
        if (!getStringParam(context, field, MAX_NAME_LENGTH)) {
            return false;
        }
        fields.push_back({ source, field });
    }
    return !SCPI_ParamErrorOccurred(context);
}

static bool checkExport(scpi_t *context, const history::ExportParameters &parameters) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return false;
    }
    if (parameters.period != 0 && !(parameters.period >= MIN_EXPORT_PERIOD && parameters.period <= MAX_EXPORT_PERIOD)) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    return true;
}

scpi_result_t scpi_cmd_senseHistoryExport(scpi_t *context) {
    history::ExportParameters parameters;
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getTimeRangeParams(context, parameters.from, parameters.to) || !getFilePath(context, filePath, true) ||
        !SCPI_ParamDouble(context, &parameters.period, true) || !checkExport(context, parameters)) {
        return SCPI_RES_ERR;
    }
    if (parameters.to == parameters.from) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }
    parameters.filePath = filePath;
    if (!getFieldsParam(context, parameters.fields)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::startExport(parameters)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryExportQ(scpi_t *context) {
    // history::ExportState
    static const char *const STATES[] = { "NONE", "RUNNING", "DONE", "FAILED", "ABORTED" };

    history::ExportStatus status;
    if (!checkResult(context, history::getExportStatus(status))) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultText(context, STATES[status.state]);
    resultNumber(context, round(status.progress * 1000) / 1000);
    resultNumber(context, status.period);
    SCPI_ResultText(context, status.filePath.c_str());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryExportAbort(scpi_t *context) {
    return checkResult(context, history::abortExport()) ? SCPI_RES_OK : SCPI_RES_ERR;
}

////////////////////////////////////////////////////////////////////////////////
// The detail

scpi_result_t scpi_cmd_senseHistoryRule(scpi_t *context) {
    std::string source;
    std::string fields;
    history::Rule rule;
    double maxSize;
    if (!getStringParam(context, source, MAX_NAME_LENGTH) || !getStringParam(context, rule.name, MAX_NAME_LENGTH) ||
        !getStringParam(context, fields, MAX_RULE_TEXT_LENGTH) || !getStringParam(context, rule.condition, MAX_RULE_TEXT_LENGTH) ||
        !getRangeParam(context, rule.period, 0, history::MAX_RULE_PERIOD) ||
        !getRangeParam(context, rule.before, 0, history::MAX_RULE_BEFORE) ||
        !getRangeParam(context, rule.after, 0, history::MAX_RULE_AFTER) || !getRangeParam(context, rule.keep, 0, MAX_TIME) ||
        !getRangeParam(context, maxSize, 0, 1e15)) {
        return SCPI_RES_ERR;
    }
    rule.fields = history::splitFields(fields);
    rule.maxSize = (int64_t)maxSize;
    history::Condition condition;
    if (!history::isValidRuleName(rule.name) || rule.fields.empty() || !condition.parse(rule.condition)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::setRule(source, rule)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryRuleQ(scpi_t *context) {
    std::string source;
    std::vector<history::Rule> rules;
    if (!getStringParam(context, source, MAX_NAME_LENGTH) || !checkResult(context, history::getRules(source, rules))) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultUInt32(context, (uint32_t)rules.size());
    for (const auto &rule : rules) {
        SCPI_ResultText(context, rule.name.c_str());
        SCPI_ResultText(context, history::joinFields(rule.fields).c_str());
        SCPI_ResultText(context, rule.condition.c_str());
        resultNumber(context, rule.period);
        resultNumber(context, rule.before);
        resultNumber(context, rule.after);
        resultNumber(context, rule.keep);
        resultNumber(context, (double)rule.maxSize);
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryRuleDelete(scpi_t *context) {
    std::string source;
    std::string name;
    if (!getStringParam(context, source, MAX_NAME_LENGTH) || !getStringParam(context, name, MAX_NAME_LENGTH)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::deleteRule(source, name)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryRuleDefault(scpi_t *context) {
    std::string source;
    if (!getStringParam(context, source, MAX_NAME_LENGTH)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::restoreDefaultRules(source)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryProtect(scpi_t *context) {
    history::ProtectedRange range;
    if (!getTimeRangeParams(context, range.from, range.to) || !getStringParam(context, range.text, MAX_BOOKMARK_LENGTH)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::addProtectedRange(range)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryProtectQ(scpi_t *context) {
    std::vector<history::ProtectedRange> ranges;
    if (!checkResult(context, history::getProtectedRanges(ranges))) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultUInt32(context, (uint32_t)ranges.size());
    for (const auto &range : ranges) {
        resultNumber(context, range.from);
        resultNumber(context, range.to);
        SCPI_ResultText(context, range.text.c_str());
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryProtectDelete(scpi_t *context) {
    double from;
    double to;
    if (!getTimeRangeParams(context, from, to)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::deleteProtectedRange(from, to)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryDelete(scpi_t *context) {
    double from;
    double to;
    std::string source;
    if (!getTimeRangeParams(context, from, to) || !getStringParam(context, source, MAX_NAME_LENGTH)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::deleteRange(from, to, source)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryLimit(scpi_t *context) {
    history::Limits limits;
    if (!getRangeParam(context, limits.maxSize, 0, 100) || !getRangeParam(context, limits.minFree, 0, 100)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::setLimits(limits)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryLimitQ(scpi_t *context) {
    history::Usage usage;
    if (!checkResult(context, history::getUsage(usage))) {
        return SCPI_RES_ERR;
    }
    resultNumber(context, usage.limits.maxSize);
    resultNumber(context, usage.limits.minFree);
    resultNumber(context, (double)usage.size);
    resultNumber(context, (double)usage.freeSpace);
    resultNumber(context, (double)usage.diskSize);
    resultNumber(context, (double)usage.recordingsSize);
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The recordings

scpi_result_t scpi_cmd_senseHistoryRecordingCatalogQ(scpi_t *context) {
    // history::RecordingState
    static const char *const STATES[] = { "ARMED", "RUNNING", "DONE", "INTERRUPTED", "SAVING" };

    std::vector<history::Recording> recordings;
    if (!checkResult(context, history::getRecordings(recordings))) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultUInt32(context, (uint32_t)recordings.size());
    for (const auto &recording : recordings) {
        SCPI_ResultInt64(context, recording.id);
        SCPI_ResultText(context, recording.name.c_str());
        // microseconds, as in the files; all the samples are in this range
        resultNumber(context, floor(recording.from * 1e6) / 1e6);
        resultNumber(context, ceil(recording.to * 1e6) / 1e6);
        resultNumber(context, floor(recording.triggerTime * 1e6) / 1e6);
        resultNumber(context, (float)recording.period);
        SCPI_ResultUInt32(context, (uint32_t)recording.columns.size());
        resultNumber(context, (double)recording.size);
        SCPI_ResultText(context, STATES[recording.state]);
        SCPI_ResultText(context, recording.filePath.c_str());
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryRecordingFieldsQ(scpi_t *context) {
    int64_t id;
    std::vector<history::Recording> recordings;
    if (!getRecordingParam(context, id) || !checkResult(context, history::getRecordings(recordings))) {
        return SCPI_RES_ERR;
    }
    for (const auto &recording : recordings) {
        if (recording.id == id) {
            SCPI_ResultUInt32(context, (uint32_t)recording.columns.size());
            for (const auto &column : recording.columns) {
                SCPI_ResultText(context, column.sourceKey.c_str());
                SCPI_ResultText(context, column.info.name.c_str());
                SCPI_ResultInt(context, column.bit + 1);
                SCPI_ResultText(context, column.info.label.c_str());
                SCPI_ResultText(context, getUnitName((Unit)column.info.unit));
                SCPI_ResultText(context, column.info.color.c_str());
                SCPI_ResultInt(context, column.info.channel + 1);
                SCPI_ResultInt(context, column.info.bits);
            }
            return SCPI_RES_OK;
        }
    }
    checkResult(context, history::RESULT_NOT_FOUND);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryRecordingViewQ(scpi_t *context) {
    int64_t id;
    std::string fields;
    if (!getRecordingParam(context, id) || !checkResult(context, history::getRecordingEditFields(id, fields))) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultArbitraryBlock(context, fields.data(), fields.size());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseHistoryRecordingDataQ(scpi_t *context) {
    int64_t id;
    std::string source;
    std::string field;
    double from;
    double to;
    uint32_t maxPoints = DEFAULT_DATA_POINTS;
    std::vector<history::DataPoint> data;
    if (!getRecordingParam(context, id) || !getStringParam(context, source, MAX_NAME_LENGTH) ||
        !getStringParam(context, field, MAX_NAME_LENGTH) || !getTimeRangeParams(context, from, to) ||
        !getCountParam(context, maxPoints, 1, history::MAX_DATA_POINTS) ||
        !checkResult(context, history::getRecordingData(id, source, field, from, to, maxPoints, data))) {
        return SCPI_RES_ERR;
    }
    return resultData(context, data);
}

scpi_result_t scpi_cmd_senseHistoryRecordingSampleQ(scpi_t *context) {
    return resultSampleAt(context, true);
}

scpi_result_t scpi_cmd_senseHistoryRecordingStatisticsQ(scpi_t *context) {
    return resultStatistics(context, true);
}

scpi_result_t scpi_cmd_senseHistoryRecordingRequest(scpi_t *context) {
    return requestHistory(context, true);
}

scpi_result_t scpi_cmd_senseHistoryRecordingRequestStatistics(scpi_t *context) {
    return requestStatistics(context, true);
}

scpi_result_t scpi_cmd_senseHistoryRecordingExport(scpi_t *context) {
    history::ExportParameters parameters;
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getRecordingParam(context, parameters.recordingId) || !getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }
    if (parameters.recordingId <= 0) {
        checkResult(context, history::RESULT_NOT_FOUND);
        return SCPI_RES_ERR;
    }
    if ((!SCPI_ParamDouble(context, &parameters.period, false) && SCPI_ParamErrorOccurred(context)) || !checkExport(context, parameters)) {
        return SCPI_RES_ERR;
    }
    parameters.filePath = filePath;
    return checkResult(context, history::startExport(parameters)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryRecordingName(scpi_t *context) {
    int64_t id;
    std::string name;
    if (!getRecordingParam(context, id) || !getStringParam(context, name, dlog_record::MAX_NAME_LENGTH)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::setRecordingName(id, name)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryRecordingDelete(scpi_t *context) {
    int64_t id;
    if (!getRecordingParam(context, id)) {
        return SCPI_RES_ERR;
    }
    return checkResult(context, history::deleteRecording(id)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_senseHistoryRecordingSave(scpi_t *context) {
    history::SaveParameters parameters;
    if (!getStringParam(context, parameters.name, dlog_record::MAX_NAME_LENGTH) ||
        !getTimeRangeParams(context, parameters.from, parameters.to) || !getFieldsParam(context, parameters.fields)) {
        return SCPI_RES_ERR;
    }
    int64_t id;
    return checkResult(context, history::saveRecording(parameters, id)) ? SCPI_RES_OK : SCPI_RES_ERR;
}

} // namespace scpi
} // namespace eez
