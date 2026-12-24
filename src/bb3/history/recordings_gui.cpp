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

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include <bb3/firmware.h>
#include <bb3/analysis/analysis_axes.h>
#include <bb3/dlog/dlog_parameters.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_stacks.h>
#include <bb3/history/history_gui.h>
#include <bb3/history/history_view.h>
#include <bb3/history/history_view_gui.h>
#include <bb3/history/recordings_gui.h>

namespace eez {
namespace gui {

using namespace history_view;
using namespace history_gui;
using history::Recording;
using history::Result;

static const uint32_t READ_INTERVAL_MS = 1000;

static const std::string SEPARATOR = " \u00b7 ";

////////////////////////////////////////////////////////////////////////////////
// The list

static Result g_result;
static bool g_isRead;
static uint32_t g_readTime;
static std::vector<Recording> g_recordings; // the newest first

static void readRecordings() {
    g_readTime = millis();
    auto setRecordings = [](Result result, const std::vector<Recording> &recordings) {
        g_isRead = true;
        g_result = result;
        g_recordings = recordings;
    };
    bool ok = history::post("recordings", [setRecordings]() {
        auto recordings = std::make_shared<std::vector<Recording>>();
        Result result = history::getRecordings(*recordings);
        callInGui([=]() { setRecordings(result, *recordings); });
    });
    if (!ok) {
        setRecordings(history::RESULT_OFF, {});
    }
}

void tickRecordings() {
    // at once when a recording starts or ends
    static bool g_wasIdle;
    bool isIdle = dlog_record::isIdle();
    bool isChanged = isIdle != g_wasIdle;
    g_wasIdle = isIdle;
    if ((isChanged || millis() - g_readTime >= READ_INTERVAL_MS) && isPageOnShownStack(PAGE_ID_RECORDINGS)) {
        readRecordings();
    }
}

void action_show_recordings() {
    readRecordings();
    pushPage(PAGE_ID_RECORDINGS);
}

// 0: there is something to say instead of the list (recordings_message)
void data_recordings_are_shown(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !g_recordings.empty() ? 1 : 0;
    }
}

void data_recordings_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !g_isRead ? "Reading the recordings..." : g_result != history::RESULT_OK ? getErrorText(g_result) :
            "There are no recordings. Start one, or save a part of the history in the menu of its page.";
    }
}

void data_recordings_can_start(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = dlog_record::isIdle() && !dlog_record::isStarting() ? 1 : 0;
    }
}

void data_recordings(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT || operation == DATA_OPERATION_GET) {
        value = (int)g_recordings.size();
    }
}

static const Recording *getListedRecording(const WidgetCursor &widgetCursor) {
    int i = widgetCursor.cursor;
    return i >= 0 && i < (int)g_recordings.size() ? &g_recordings[i] : nullptr;
}

void data_recording_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Recording *recording = getListedRecording(widgetCursor);
    if (operation == DATA_OPERATION_GET && recording) {
        value = makeText(getRecordingName(recording->id, recording->name), 0x5e1ab850);
    }
}

// "U, I, P", of more fields or modules only how many there are
static std::string getFieldsText(const Recording &recording) {
    static const size_t MAX_FIELDS = 4;
    std::string text;
    for (const auto &column : recording.columns) {
        if (recording.columns.size() > MAX_FIELDS || column.sourceKey != recording.columns[0].sourceKey) {
            return std::to_string(recording.columns.size()) + " fields";
        }
        const std::string &label = column.info.label.empty() ? column.info.name : column.info.label;
        text += (text.empty() ? "" : ", ") + label + (column.bit == -1 ? "" : std::to_string(getPinNumber(column.sourceKey, column.info, column.bit)));
    }
    return text;
}

// "20 ms", "128 kSPS"
static std::string getPeriodText(double period) {
    static const double MIN_PERIOD = 0.001;
    if (period < MIN_PERIOD) {
        return analysis::formatSampleRate(1 / period);
    }
    char text[32];
    snprintf(text, sizeof(text), "%.4g %s", period < 1 ? period * 1000 : period, period < 1 ? "ms" : "s");
    return text;
}

// "22 Dec 09:05 · 6 h 12 min · U, I, P · 20 ms"
static std::string getInfoText(const Recording &recording) {
    std::string text;
    if (recording.from == 0) {
        text = recording.state == history::RECORDING_ARMED ? "Waiting for the trigger" : "Starting";
    } else if (recording.state == history::RECORDING_RUNNING) {
        int seconds = (int)std::max(history::getTime() - recording.from, 0.0);
        text = "Now" + SEPARATOR + (seconds < 60 ? std::to_string(seconds) + " s" : history::formatDuration(seconds));
    } else {
        text = (recording.state == history::RECORDING_SAVING ? "Saving" : formatDateAndTime(recording.from, false)) + SEPARATOR +
            history::formatDuration(recording.to - recording.from);
    }
    text += SEPARATOR + getFieldsText(recording);
    return recording.period > 0 ? text + SEPARATOR + getPeriodText(recording.period) : text;
}

void data_recording_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Recording *recording = getListedRecording(widgetCursor);
    if (operation == DATA_OPERATION_GET && recording) {
        value = makeText(getInfoText(*recording), 0x5e1ab851);
    }
}

// the samples of a recording with a file are deleted after some days
void data_recording_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Recording *recording = getListedRecording(widgetCursor);
    if (operation == DATA_OPERATION_GET && recording) {
        value = recording->size > 0 ? makeText(formatSize(recording->size), 0x5e1ab852) : Value("");
    }
}

void data_recording_has_file(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Recording *recording = getListedRecording(widgetCursor);
    if (operation == DATA_OPERATION_GET && recording) {
        value = !recording->filePath.empty() ? 1 : 0;
    }
}

void data_recording_is_running(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Recording *recording = getListedRecording(widgetCursor);
    if (operation == DATA_OPERATION_GET && recording) {
        value = recording->state == history::RECORDING_RUNNING ? 1 : 0;
    }
}

void action_recording_open() {
    const Recording *recording = getListedRecording(getFoundWidgetAtDown());
    if (!recording) {
        return;
    }
    popPage();
    showStoredRecording(recording->id);
    setHistoryBack(HISTORY_BACK_RECORDINGS);
    if (getActivePageId() != PAGE_ID_HISTORY) {
        pushPage(PAGE_ID_HISTORY);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The recording that is shown on the history page

static bool isFinished(const Recording &recording) {
    return recording.state == history::RECORDING_DONE || recording.state == history::RECORDING_INTERRUPTED;
}

void data_recording_can_export(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const RecordingInfo &info = getRecordingInfo();
        value = info.state == RECORDING_READY && !info.isLive && !info.isFile ? 1 : 0;
    }
}

void data_recording_can_show_in_history(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getRecordingInfo().stored.from != 0 ? 1 : 0;
    }
}

void data_recording_can_delete(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isFinished(getRecordingInfo().stored) ? 1 : 0;
    }
}

static void renameRecording(char *text) {
    std::string name = text;
    popPage();
    int64_t id = getRecordingInfo().stored.id;
    run([id, name]() { return history::setRecordingName(id, name); }, [](Result result) {
        if (result != history::RESULT_OK) {
            showError(result);
        }
        reloadRecording();
    });
}

void action_recording_rename() {
    popPage();
    startTextKeypad("Name: ", getRecordingInfo().stored.name.c_str(), 0, dlog_record::MAX_NAME_LENGTH, false, renameRecording, popPage);
}

void action_recording_export() {
    popPage();
    const Recording &stored = getRecordingInfo().stored;
    history::ExportParameters parameters;
    parameters.recordingId = stored.id;
    parameters.filePath = getRecordingFilePath(getRecordingName(stored.id, stored.name));
    exportHistory(parameters);
}

void action_recording_show_in_history() {
    popPage();
    showRecordingInHistory();
}

static int64_t g_deletedId;

static void deleteShownRecording() {
    int64_t id = g_deletedId;
    run([id]() { return history::deleteRecording(id); }, [id](Result result) {
        if (result != history::RESULT_OK) {
            showError(result);
        } else if (isRecording() && getRecordingInfo().stored.id == id) {
            action_history_back();
        }
    });
}

void action_recording_delete() {
    popPage();
    const Recording &stored = getRecordingInfo().stored;
    g_deletedId = stored.id;
    std::string question = "Delete " + getRecordingName(stored.id, stored.name) + "?";
    ask(stored.filePath.empty() ? question : question + "\nIts DLOG file stays.", deleteShownRecording);
}

void openRecordingOfEvent(int64_t id) {
    auto recording = std::make_shared<Recording>();
    run([id, recording]() { return history::getRecording(id, *recording); }, [id](Result result) {
        if (result == history::RESULT_NOT_FOUND) {
            g_deviceAppContext.infoMessage("This recording was deleted");
        } else if (result != history::RESULT_OK) {
            showError(result);
        } else if (getActivePageId() == PAGE_ID_HISTORY) {
            showStoredRecording(id);
            setHistoryBack(HISTORY_BACK_HISTORY);
        }
    });
}

////////////////////////////////////////////////////////////////////////////////
// A part of the history as a recording

static history::SaveParameters g_saveParameters;
static int64_t g_savedId;

static void openSavedRecording() {
    bool isOnHistory = getActivePageId() == PAGE_ID_HISTORY || getActivePageId() == PAGE_ID_ANALYSIS;
    showStoredRecording(g_savedId);
    setHistoryBack(isOnHistory ? HISTORY_BACK_HISTORY : HISTORY_BACK_PAGE);
    if (getActivePageId() != PAGE_ID_HISTORY) {
        pushPage(PAGE_ID_HISTORY);
    }
}

static void saveRecording(char *name) {
    g_saveParameters.name = name;
    popPage();

    struct Saved {
        int64_t id = 0;
        bool hasDetail = false;
    };
    auto saved = std::make_shared<Saved>();
    history::SaveParameters parameters = g_saveParameters;
    run([parameters, saved]() {
        std::vector<std::string> sourceKeys;
        for (const auto &field : parameters.fields) {
            sourceKeys.push_back(field.first);
        }
        std::vector<history::TimeRange> detail;
        Result result = history::getDetailRanges(sourceKeys, parameters.from, parameters.to, detail);
        saved->hasDetail = !detail.empty();
        return result == history::RESULT_OK ? history::saveRecording(parameters, saved->id) : result;
    }, [parameters, saved](Result result) {
        if (result == history::RESULT_NOT_FOUND) {
            g_deviceAppContext.errorMessage("Nothing was recorded of these traces in this time");
        } else if (result != history::RESULT_OK) {
            showError(result);
        } else {
            g_savedId = saved->id;
            std::string text = "Saved as\n" + getRecordingName(saved->id, parameters.name);
            if (!saved->hasDetail) {
                // (a message has at most 3 lines)
                text += "\nOnly 1 s values were recorded";
            }
            g_deviceAppContext.infoMessage(makeText(text, 0x5e1ab853), openSavedRecording, "Open");
        }
    });
}

// between the cursors, or the time shown: the traces that are shown
void action_history_save_recording() {
    popPage();
    g_saveParameters = history::SaveParameters();
    getRange(g_saveParameters.from, g_saveParameters.to);
    for (const auto &trace : getTraces()) {
        g_saveParameters.fields.push_back({ trace.sourceKey, trace.fieldName });
    }
    startTextKeypad("Name: ", "", 0, dlog_record::MAX_NAME_LENGTH, false, saveRecording, popPage);
}

} // namespace gui
} // namespace eez
