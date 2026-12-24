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

// The GUI of the page "history" and of its popups: the data and the actions. What the
// page shows is in history_view.cpp.

#include <eez/conf-internal.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include <eez/flow/private.h>

#include <bb3/datetime.h>
#include <bb3/firmware.h>
#include <bb3/conf_advanced.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_stacks.h>
#include <bb3/history/history_gui.h>
#include <bb3/history/history_view.h>
#include <bb3/history/history_view_gui.h>
#include <bb3/history/recordings_gui.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/persist_conf.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace gui {

using namespace history_view;
using namespace history_gui;
using history::ValueScale;

// a detent of the encoder moves the chart by so many pixels
static const double START_STEP = 8;

static const int MAX_BOOKMARK_TEXT_LENGTH = 64;

static const double EXPORT_STATUS_INTERVAL = 0.3;

static int g_selectedTrace;

// Changes the history, then says that it is done, or why not.
static void change(const std::string &doneText, const std::function<history::Result()> &function) {
    run(function, [doneText](history::Result result) {
        if (result == history::RESULT_OK) {
            g_deviceAppContext.infoMessage(makeText(doneText, 0x5e1ab8c2));
        } else {
            showError(result);
        }
        reload();
    });
}

////////////////////////////////////////////////////////////////////////////////
// The DLOG files that are saved

static bool g_isExporting;
static bool g_isExportStatusRequested;
static uint32_t g_exportStatusTime;
static std::string g_exportedFilePath;

// where Back goes from the recording with the id (RecordingInfo::id)
static HistoryBack g_back;
static uint32_t g_backRecordingId;
// HISTORY_BACK_RECORDING: the recording of the history, and where Back goes from it
static int64_t g_backStoredId;
static HistoryBack g_backOfStored;

void setHistoryBack(HistoryBack back) {
    g_back = back;
    g_backRecordingId = getRecordingInfo().id;
}

HistoryBack getHistoryBack() {
    if (!isRecording()) {
        return HISTORY_BACK_PAGE;
    }
    // (a recording that was started is opened without setHistoryBack)
    return g_backRecordingId == getRecordingInfo().id ? g_back : isOpenedFromRecordings() ? HISTORY_BACK_RECORDINGS : HISTORY_BACK_PAGE;
}

static void openExportedFile() {
    // the analysis page is closed by showFile
    bool isOnHistory = getActivePageId() == PAGE_ID_HISTORY || getActivePageId() == PAGE_ID_ANALYSIS;
    HistoryBack back = isOnHistory && !isRecording() ? HISTORY_BACK_HISTORY : HISTORY_BACK_PAGE;
    if (isOnHistory && isRecording() && getRecordingInfo().stored.id) {
        back = HISTORY_BACK_RECORDING;
        g_backStoredId = getRecordingInfo().stored.id;
        g_backOfStored = getHistoryBack();
    }
    showFile(g_exportedFilePath);
    setHistoryBack(back);
    if (getActivePageId() != PAGE_ID_HISTORY) {
        pushPage(PAGE_ID_HISTORY);
    }
}

void showSavedMessage(const std::string &filePath) {
    g_exportedFilePath = filePath;
    g_deviceAppContext.infoMessage(makeText("Saved as\n" + filePath, 0x5e1ab8c1), openExportedFile, "Open");
}

static void abortExport() {
    history::post("", []() { history::abortExport(); });
}

static void endExport() {
    g_isExporting = false;
    if (getActivePageId() == PAGE_ID_PROGRESS) {
        hideProgressPage();
    }
}

void exportHistory(const history::ExportParameters &parameters) {
    g_isExporting = true;
    g_isExportStatusRequested = true;
    g_exportStatusTime = millis();
    showProgressPage("Saving...", abortExport);
    run([parameters]() { return history::startExport(parameters); }, [](history::Result result) {
        g_isExportStatusRequested = false;
        if (result != history::RESULT_OK) {
            endExport();
            showError(result);
        }
    });
}

static void onExportStatus(const history::ExportStatus &status) {
    g_isExportStatusRequested = false;
    if (!g_isExporting || status.state == history::EXPORT_NONE) {
        return;
    }
    if (status.state == history::EXPORT_RUNNING) {
        updateProgressPage((size_t)(status.progress * 1000), 1000);
        return;
    }
    endExport();
    if (status.state == history::EXPORT_DONE) {
        showSavedMessage(status.filePath);
    } else if (status.state == history::EXPORT_FAILED) {
        g_deviceAppContext.errorMessage("The file can't be saved");
    }
}

static void updateExport() {
    if (!g_isExporting || g_isExportStatusRequested || millis() - g_exportStatusTime < EXPORT_STATUS_INTERVAL * 1000) {
        return;
    }
    g_exportStatusTime = millis();
    g_isExportStatusRequested = history::post("history_view/export", []() {
        history::ExportStatus status;
        history::getExportStatus(status);
        callInGui([status]() { onExportStatus(status); });
    });
}

////////////////////////////////////////////////////////////////////////////////
// Go to date: also the editor of the start and of the cursors

enum DateTarget {
    DATE_TARGET_START,
    DATE_TARGET_CURSOR_A,
    DATE_TARGET_CURSOR_B
};
static DateTarget g_dateTarget;
static uint32_t g_date; // local time

enum DatePart {
    DATE_PART_DAY,
    DATE_PART_MONTH,
    DATE_PART_YEAR,
    DATE_PART_HOUR,
    DATE_PART_MINUTE,
    DATE_PART_SECOND,
    NUM_DATE_PARTS
};

static const struct {
    const char *name;
    int min;
    int max;
} DATE_PARTS[NUM_DATE_PARTS] = {
    { "Day", 1, 31 }, { "Month", 1, 12 }, { "Year", 2020, 2099 }, { "Hour", 0, 23 }, { "Minute", 0, 59 }, { "Second", 0, 59 }
};

static void getDateParts(int parts[NUM_DATE_PARTS]) {
    datetime::breakTime(
        g_date, parts[DATE_PART_YEAR], parts[DATE_PART_MONTH], parts[DATE_PART_DAY], parts[DATE_PART_HOUR],
        parts[DATE_PART_MINUTE], parts[DATE_PART_SECOND]
    );
}

static void setDatePart(DatePart part, int value) {
    int parts[NUM_DATE_PARTS];
    getDateParts(parts);
    parts[part] = std::clamp(value, DATE_PARTS[part].min, DATE_PARTS[part].max);
    // the last day of a shorter month
    static const int DAYS[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int year = parts[DATE_PART_YEAR];
    int month = parts[DATE_PART_MONTH];
    bool isLeapYear = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    parts[DATE_PART_DAY] = std::min(parts[DATE_PART_DAY], DAYS[month - 1] + (month == 2 && isLeapYear ? 1 : 0));
    g_date = datetime::makeTime(
        year, month, parts[DATE_PART_DAY], parts[DATE_PART_HOUR], parts[DATE_PART_MINUTE], parts[DATE_PART_SECOND]
    );
}

// the next day after the last one of a month is the first one of the next month
static void incrementDatePart(DatePart part, int counter) {
    int parts[NUM_DATE_PARTS];
    getDateParts(parts);
    static const int SECONDS[NUM_DATE_PARTS] = { 24 * 60 * 60, 0, 0, 60 * 60, 60, 1 };
    if (SECONDS[part]) {
        int64_t date = (int64_t)g_date + (int64_t)counter * SECONDS[part];
        int64_t min = datetime::makeTime(DATE_PARTS[DATE_PART_YEAR].min, 1, 1, 0, 0, 0);
        int64_t max = datetime::makeTime(DATE_PARTS[DATE_PART_YEAR].max, 12, 31, 23, 59, 59);
        g_date = (uint32_t)std::clamp(date, min, max);
    } else if (part == DATE_PART_MONTH) {
        int months = parts[DATE_PART_YEAR] * 12 + parts[DATE_PART_MONTH] - 1 + counter;
        int year = months / 12;
        if (year >= DATE_PARTS[DATE_PART_YEAR].min && year <= DATE_PARTS[DATE_PART_YEAR].max) {
            setDatePart(DATE_PART_YEAR, year);
            setDatePart(DATE_PART_MONTH, months % 12 + 1);
        }
    } else {
        setDatePart(DATE_PART_YEAR, parts[DATE_PART_YEAR] + counter);
    }
}

static void showDatePage(DateTarget target, double time) {
    g_dateTarget = target;
    g_date = datetime::utcToLocal((uint32_t)std::max(time, 0.0));
    pushPage(PAGE_ID_HISTORY_DATE);
}

static void dataDatePart(DatePart part, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int parts[NUM_DATE_PARTS];
        getDateParts(parts);
        value = parts[part];
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = DATE_PARTS[part].name;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value((float)DATE_PARTS[part].min, UNIT_NONE);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value((float)DATE_PARTS[part].max, UNIT_NONE);
    } else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
        int parts[NUM_DATE_PARTS];
        getDateParts(parts);
        value = Value((float)parts[part], UNIT_NONE);
    } else if (operation == DATA_OPERATION_SET) {
        setDatePart(part, (int)roundf(value.toFloat()));
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        incrementDatePart(part, value.getInt());
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

void data_history_date_day(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataDatePart(DATE_PART_DAY, operation, value);
}

void data_history_date_month(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataDatePart(DATE_PART_MONTH, operation, value);
}

void data_history_date_year(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataDatePart(DATE_PART_YEAR, operation, value);
}

void data_history_date_hour(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataDatePart(DATE_PART_HOUR, operation, value);
}

void data_history_date_minute(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataDatePart(DATE_PART_MINUTE, operation, value);
}

void data_history_date_second(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataDatePart(DATE_PART_SECOND, operation, value);
}

void data_history_date_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_dateTarget == DATE_TARGET_START ? "Start of the chart" : g_dateTarget == DATE_TARGET_CURSOR_A ? "Cursor A" : "Cursor B";
    }
}

void action_history_date_set() {
    popPage();
    double time = datetime::localToUtc(g_date);
    if (g_dateTarget == DATE_TARGET_START) {
        setStart(time);
    } else {
        int cursor = g_dateTarget == DATE_TARGET_CURSOR_A ? 0 : 1;
        setCursor(cursor, time);
        setActiveCursor(cursor);
        showTime(time);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The chart and the bar

void data_history_chart(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        updateExport();
        update();
        value = Value(getChartSource(widgetCursor), VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        int cursor = getActiveCursor();
        double time = getCursor(cursor);
        if (isNaN(time) || time < getStart() || time >= getEnd()) {
            time = (getStart() + getEnd()) / 2;
        } else {
            time = addPixels(time, value.getInt());
        }
        setCursor(cursor, std::clamp(time, getStart(), getEnd() - getSecondsPerPixel()));
        value = Value(true, VALUE_TYPE_BOOLEAN);
    } else if (operation == DATA_OPERATION_EDIT) {
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

// A position of a recording is a number: it is edited with the keypad. True if the operation is
// one of the editing.
static bool editPosition(DataOperationEnum operation, const char *name, double time, Value &value, double &newTime) {
    if (!isRecording()) {
        return false;
    }
    Unit unit = getAxis().isTime() ? UNIT_SECOND : getAxis().unit;
    if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
        value = Value((float)toAxisValue(time), unit);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = unit;
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = name;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value((float)toAxisValue(getFirst()), unit);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value((float)toAxisValue(getLast()), unit);
    } else if (operation == DATA_OPERATION_SET) {
        newTime = fromAxisValue(value.toFloat());
    } else {
        // the keypad is opened
        return operation == DATA_OPERATION_EDIT;
    }
    return true;
}

void data_history_start(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    double newStart = NAN;
    if (operation == DATA_OPERATION_GET) {
        value = makeFittedText(formatStart(), 0x5e1ab801);
    } else if (editPosition(operation, "Start", getStart(), value, newStart)) {
        if (!isNaN(newStart)) {
            setStart(newStart);
        }
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        setStart(getStart() + value.getInt() * START_STEP * getSecondsPerPixel());
        value = Value(true, VALUE_TYPE_BOOLEAN);
    } else if (operation == DATA_OPERATION_EDIT) {
        showDatePage(DATE_TARGET_START, getStart());
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

void data_history_time_per_division(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(getTimeStepText(getTimeStep()), 0x5e1ab802);
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        setTimeStep(getTimeStep() + value.getInt());
        value = Value(true, VALUE_TYPE_BOOLEAN);
    } else if (operation == DATA_OPERATION_EDIT) {
        pushPage(PAGE_ID_HISTORY_TIME_STEPS);
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

void data_history_time_steps_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getAxis().isTime() ? "Time per division" : "Per division";
    }
}

void data_history_time_steps(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = getMaxTimeStep() - getMinTimeStep() + 1;
    }
}

void data_history_time_step(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int step = getMinTimeStep() + widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET && widgetCursor.cursor >= 0 && step <= getMaxTimeStep()) {
        value = makeText(getTimeStepText(step), 0x5e1ab803);
    }
}

void data_history_time_step_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getMinTimeStep() + widgetCursor.cursor == getTimeStep() ? 1 : 0;
    }
}

void action_history_select_time_step() {
    int step = getMinTimeStep() + getFoundWidgetAtDown().cursor;
    popPage();
    setTimeStep(step);
}

void action_history_zoom_in() {
    setTimeStep(getTimeStep() - 1);
}

void action_history_zoom_out() {
    setTimeStep(getTimeStep() + 1);
}

void data_history_can_zoom_in(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getTimeStep() > getMinTimeStep();
    }
}

void data_history_can_zoom_out(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getTimeStep() < getMaxTimeStep();
    }
}

// Live, or All of a recording that is finished
void data_history_live_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (canFollow() ? 0 : 2) + (isFollowing() ? 1 : 0);
    }
}

void action_history_toggle_live() {
    toggleLive();
}

void action_show_history() {
    leaveModule();
    onShow();
    openPage(PAGE_ID_HISTORY);
}

void action_history_back() {
    HistoryBack back = getHistoryBack();
    if (back == HISTORY_BACK_PAGE) {
        popPage();
    } else if (back == HISTORY_BACK_RECORDING) {
        showStoredRecording(g_backStoredId);
        setHistoryBack(g_backOfStored);
    } else {
        showHistory();
        if (back == HISTORY_BACK_RECORDINGS) {
            action_show_recordings();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The source

static const char *getFileName(const std::string &filePath) {
    const char *name = strrchr(filePath.c_str(), '/');
    return name ? name + 1 : filePath.c_str();
}

void data_history_source_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSource() == SOURCE_HISTORY ? "History" : getSource() == SOURCE_RECORDING ? "Recording" : "File";
    }
}

void data_history_is_live(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isRecording() && (getRecordingInfo().isLive || isWaitingForTrigger()) ? 1 : 0;
    }
}

static void dataSource(ShownSource source, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSource() == source ? 1 : 0;
    }
}

void data_history_is_history(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataSource(SOURCE_HISTORY, operation, value);
}

void data_history_is_recording(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataSource(SOURCE_RECORDING, operation, value);
}

void data_history_is_file(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataSource(SOURCE_FILE, operation, value);
}

void data_history_has_file(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !getOpenedFilePath().empty() ? 1 : 0;
    }
}

void data_history_file_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const std::string &filePath = getOpenedFilePath();
        value = filePath.empty() ? Value("No file is open") : makeText(getFileName(filePath), 0x5e1ab818);
    }
}

void action_history_show_sources() {
    pushPage(PAGE_ID_HISTORY_SOURCES);
}

void action_history_select_history() {
    popPage();
    showHistory();
}

void action_history_select_recordings() {
    popPage();
    action_show_recordings();
}

void action_history_select_file() {
    popPage();
    if (getSource() != SOURCE_FILE) {
        showFile(getOpenedFilePath());
    }
}

// a button of a module page
void action_show_module_history() {
    const WidgetCursor &widgetCursor = getFoundWidgetAtDown();
    if (!widgetCursor || !widgetCursor.flowState) {
        return;
    }
    // the assets of a module have its slot (Module::boot)
    Assets *assets = widgetCursor.flowState->assets;
    if (assets->external && assets->reserved < NUM_SLOTS) {
        showModule((int)assets->reserved);
        // out of the main page, and back into it
        pushPage(PAGE_ID_HISTORY, PAGE_ANIMATION_ZOOM);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The menu: what is done with a time range

static std::string getRangeText() {
    double from;
    double to;
    getRange(from, to);
    history::TimeFormat format = getTimeFormat();
    double localNow = history::getTime() + getUtcOffset(history::getTime());
    double localFrom = from + getUtcOffset(from);
    double localTo = to + getUtcOffset(to);
    std::string fromDate = history::formatDate(localFrom, format, localNow);
    std::string toDate = history::formatDate(localTo, format, localNow);
    static const int MAX_DECIMALS = 2;
    return fromDate + " " + formatTime(from, MAX_DECIMALS) + " \u2013 " + (toDate == fromDate ? "" : toDate + " ") + formatTime(to, MAX_DECIMALS);
}

void data_history_range(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeFittedText(getRangeText(), 0x5e1ab804);
    }
}

void data_history_range_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        double from;
        double to;
        value = getRange(from, to) ? "Between the cursors" : "The time shown";
    }
}

void action_history_show_menu() {
    pushPage(!isRecording() ? PAGE_ID_HISTORY_MENU : getRecordingInfo().stored.id ? PAGE_ID_HISTORY_RECORDING_MENU : PAGE_ID_HISTORY_FILE_MENU);
}

void data_history_recording_file(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const RecordingInfo &info = getRecordingInfo();
        value = makeText(info.stored.id ? getRecordingName(info.stored.id, info.stored.name) : getFileName(info.filePath), 0x5e1ab819);
    }
}

// "1 min 40 s, 2.4 MB", of another axis than the time its label and range
void data_history_recording_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const RecordingInfo &info = getRecordingInfo();
        if (info.state != RECORDING_READY) {
            value = "";
            return;
        }
        double end = info.getPosition(info.numRows);
        std::string text;
        if (getAxis().isTime()) {
            text = history::formatDuration(end - info.first);
        } else {
            double last = info.getPosition(info.numRows > 0 ? info.numRows - 1 : 0);
            std::string label = info.parameters->xAxis.label;
            text = (label.empty() ? "" : label + " ") + history::formatPosition(getAxis(), info.first, info.step) + " \u2013 " + history::formatPosition(getAxis(), last, info.step);
        }
        char size[32];
        formatBytes(info.size, size, sizeof(size));
        value = makeText(text + ", " + size, 0x5e1ab81a);
    }
}

void data_history_recording_comment(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const RecordingInfo &info = getRecordingInfo();
        value = info.parameters ? makeText(info.parameters->comment, 0x5e1ab81b) : Value("");
    }
}

void data_history_can_upload(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canUploadRecording() ? 1 : 0;
    }
}

void action_history_upload() {
    popPage();
    uploadRecording();
}

void data_history_is_channel_colors(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isChannelColors() ? 1 : 0;
    }
}

void action_history_toggle_channel_colors() {
    popPage();
    setChannelColors(!isChannelColors());
}

static double g_bookmarkTime;

static void addBookmark(char *text) {
    std::string bookmarkText = text;
    popPage();
    if (history::addEvent(history::EVENT_BOOKMARK, -1, -1, bookmarkText.c_str(), g_bookmarkTime)) {
        reload();
    } else {
        showError(history::RESULT_OFF);
    }
}

// at the cursor if it is shown, otherwise now
void action_history_add_bookmark() {
    popPage();
    double cursor = getCursor(getActiveCursor());
    g_bookmarkTime = cursor >= getStart() && cursor < getEnd() ? cursor : history::getTime();
    std::string label = "Bookmark at " + formatTime(g_bookmarkTime) + ": ";
    startTextKeypad(label.c_str(), "", 0, MAX_BOOKMARK_TEXT_LENGTH, false, addBookmark, popPage);
}

void action_history_protect() {
    popPage();
    history::ProtectedRange range;
    getRange(range.from, range.to);
    change("Protected\n" + getRangeText(), [range]() { return history::addProtectedRange(range); });
}

static void deleteShownRange() {
    double from;
    double to;
    getRange(from, to);
    change("Deleted", [from, to]() { return history::deleteRange(from, to, ""); });
}

void action_history_delete() {
    popPage();
    std::string message = "Delete the history of all the modules?\n" + getRangeText();
    static char g_text[128];
    stringCopy(g_text, sizeof(g_text), message.c_str());
    areYouSureWithMessage(g_text, deleteShownRange);
}

void action_history_export() {
    popPage();
    history::ExportParameters parameters;
    getRange(parameters.from, parameters.to);
    for (const auto &trace : getTraces()) {
        parameters.fields.push_back({ trace.sourceKey, trace.fieldName });
    }
    int year, month, day, hour, minute, second;
    datetime::breakTime(datetime::utcToLocal((uint32_t)std::max(parameters.from, 0.0)), year, month, day, hour, minute, second);
    char name[64];
    snprintf(name, sizeof(name), "History %04d-%02d-%02d %02d-%02d-%02d", year, month, day, hour, minute, second);
    parameters.filePath = getRecordingFilePath(name);
    exportHistory(parameters);
}

void action_history_go_to_date() {
    popPage();
    showDatePage(DATE_TARGET_START, getStart());
}

void data_history_can_export(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !getTraces().empty();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The drawer

void data_history_is_drawer_open(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isDrawerOpen();
    }
}

void action_history_toggle_drawer() {
    setDrawerOpen(!isDrawerOpen());
}

void data_history_drawer_tab(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)getDrawerTab();
    }
}

void action_history_show_traces() {
    setDrawerTab(DRAWER_TAB_TRACES);
}

void action_history_show_events() {
    setDrawerTab(DRAWER_TAB_EVENTS);
}

void action_history_show_measure() {
    setDrawerTab(DRAWER_TAB_MEASURE);
}

// the traces, also the ones in Measure

void data_history_traces(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)getTraces().size();
    }
}

void data_history_trace_color(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = "";
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        value = Value(getTraceColor(widgetCursor.cursor), VALUE_TYPE_UINT16);
    }
}

void data_history_trace_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(widgetCursor.cursor);
        if (trace) {
            value = makeText(trace->isKnown ? trace->field.fieldLabel : trace->fieldName, 0x5e1ab805);
        }
    }
}

void data_history_trace_source(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(widgetCursor.cursor);
        if (trace) {
            std::string source = trace->isKnown ? trace->field.sourceName : trace->sourceKey;
            // a column of a recording of a script
            value = makeText(source.empty() ? "Column " + std::to_string(atoi(trace->fieldName.c_str()) + 1) : source, 0x5e1ab806);
        }
    }
}

void data_history_trace_scale(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(widgetCursor.cursor);
        if (trace && isLogarithmic(*trace)) {
            value = "log";
        } else if (trace && trace->isKnown && !trace->isBits()) {
            float div = getScale(trace->getUnit()).div;
            value = makeFittedText(history::formatLevel(div, div, trace->getUnit()) + "/div", 0x5e1ab807);
        } else {
            value = "";
        }
    }
}

void action_history_fit() {
    fit();
}

void action_history_auto_scale() {
    setAutoScale();
}

void data_history_is_auto_scale(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isAutoScale();
    }
}

void data_history_is_overlay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isOverlay();
    }
}

void action_history_toggle_overlay() {
    setOverlay(!isOverlay());
}

// the events

void data_history_events(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)getEventItems().size();
    }
}

void data_history_has_events(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !getEventItems().empty() ? 1 : 0;
    }
}

static const EventItem *getEventItem(const WidgetCursor &widgetCursor) {
    const auto &items = getEventItems();
    return widgetCursor.cursor >= 0 && widgetCursor.cursor < (int)items.size() ? &items[widgetCursor.cursor] : nullptr;
}

void data_history_event_time(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const EventItem *item = getEventItem(widgetCursor);
        if (item) {
            value = makeFittedText(formatShownTime(item->time, 3, false), 0x5e1ab808);
        }
    }
}

void data_history_event_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const EventItem *item = getEventItem(widgetCursor);
        if (item) {
            value = makeText(item->title, 0x5e1ab809);
        }
    }
}

void data_history_event_source(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const EventItem *item = getEventItem(widgetCursor);
        if (item) {
            value = makeText(item->source, 0x5e1ab80a);
        }
    }
}

void data_history_event_color(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = "";
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        const EventItem *item = getEventItem(widgetCursor);
        if (item) {
            value = Value(item->color, VALUE_TYPE_UINT16);
        }
    }
}

// a recording started or stopped: a tap opens it
void data_history_event_is_recording(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const EventItem *item = getEventItem(widgetCursor);
        value = item && item->recordingId ? 1 : 0;
    }
}

void action_history_select_event() {
    const EventItem *item = getEventItem(getFoundWidgetAtDown());
    if (item) {
        setCursor(getActiveCursor(), item->time);
        if (item->recordingId) {
            openRecordingOfEvent(item->recordingId);
        }
    }
}

// the cursors

static void dataCursor(int cursor, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    double time = getCursor(cursor);
    double newTime = NAN;
    if (operation == DATA_OPERATION_GET) {
        // a tap on the chart then sets this one
        if (g_deviceAppContext.isFocusWidget(widgetCursor)) {
            setActiveCursor(cursor);
        }
        value = isNaN(time) ? Value("---") : makeFittedText(formatShownTime(time), 0x5e1ab80b + cursor);
    } else if (editPosition(operation, cursor == 0 ? "A" : "B", isNaN(time) ? getStart() : time, value, newTime)) {
        if (!isNaN(newTime)) {
            setCursor(cursor, newTime);
            setActiveCursor(cursor);
            showTime(newTime);
        }
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        time = isNaN(time) ? (getStart() + getEnd()) / 2 : addPixels(time, value.getInt());
        setCursor(cursor, time);
        setActiveCursor(cursor);
        showTime(time);
        value = Value(true, VALUE_TYPE_BOOLEAN);
    } else if (operation == DATA_OPERATION_EDIT) {
        showDatePage(cursor == 0 ? DATE_TARGET_CURSOR_A : DATE_TARGET_CURSOR_B, isNaN(time) ? (getStart() + getEnd()) / 2 : time);
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

void data_history_cursor_a(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataCursor(0, operation, widgetCursor, value);
}

void data_history_cursor_b(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataCursor(1, operation, widgetCursor, value);
}

void action_history_clear_cursors() {
    setCursor(0, NAN);
    setCursor(1, NAN);
    setActiveCursor(0);
}

void data_history_is_measured(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        double from;
        double to;
        value = getRange(from, to) ? 1 : 0;
    }
}

void data_history_cursor_difference(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(formatDifference(getCursor(0), getCursor(1)), 0x5e1ab80d);
    }
}

static const Trace *getMeasuredTrace(const WidgetCursor &widgetCursor) {
    const Trace *trace = getTrace(widgetCursor.cursor);
    return trace && trace->isKnown && trace->hasStatistics ? trace : nullptr;
}

void data_history_mean(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getMeasuredTrace(widgetCursor);
        value = trace ? makeText(formatTraceValue(*trace, trace->statistics.getMean()), 0x5e1ab80e) : Value("---");
    }
}

void data_history_min_max(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getMeasuredTrace(widgetCursor);
        if (trace) {
            // the unit only once
            static const int LOGARITHMIC_DIGITS = 3;
            std::string min = formatTraceValue(*trace, trace->statistics.min, LOGARITHMIC_DIGITS);
            std::string max = formatTraceValue(*trace, trace->statistics.max, LOGARITHMIC_DIGITS);
            value = makeFittedText(min.substr(0, min.find(' ')) + " \u2013 " + max, 0x5e1ab80f);
        } else {
            value = "";
        }
    }
}

// of a current the charge, of a power the energy
static bool hasTotal(const Trace &trace) {
    return getAxis().isTime() && (trace.getUnit() == UNIT_AMPER || trace.getUnit() == UNIT_WATT);
}

void data_history_has_total(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getMeasuredTrace(widgetCursor);
        value = trace && hasTotal(*trace);
    }
}

void data_history_total(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = "";
        const Trace *trace = getMeasuredTrace(widgetCursor);
        if (trace && hasTotal(*trace)) {
            Unit unit = trace->getUnit() == UNIT_AMPER ? UNIT_AMPER_HOUR : UNIT_WATT_HOUR;
            value = makeText(history::formatTotal(trace->statistics.integral / 3600, unit), 0x5e1ab810);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The scale and the color of a trace

void action_history_show_trace() {
    int index = getFoundWidgetAtDown().cursor;
    if (getTrace(index)) {
        g_selectedTrace = index;
        pushPage(PAGE_ID_HISTORY_TRACE);
    }
}

void data_history_trace_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(g_selectedTrace);
        value = trace ? makeText(trace->isKnown ? trace->field.getName() : trace->fieldName, 0x5e1ab811) : Value("");
    }
}

void data_history_trace_has_scale(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(g_selectedTrace);
        value = trace && trace->isKnown && !trace->isBits() && !isLogarithmic(*trace);
    }
}

static void dataScale(bool isDiv, DataOperationEnum operation, Value &value) {
    const Trace *trace = getTrace(g_selectedTrace);
    if (!trace || !trace->isKnown || trace->isBits()) {
        return;
    }
    Unit unit = trace->getUnit();
    ValueScale scale = getScale(unit);
    if (operation == DATA_OPERATION_GET) {
        value = makeText(history::formatLevel(isDiv ? scale.div : scale.offset, scale.div, unit), isDiv ? 0x5e1ab812 : 0x5e1ab813);
    } else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
        value = Value(isDiv ? scale.div : scale.offset, unit);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = isDiv ? "Per division" : "Lowest line";
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(isDiv ? 1e-6f : -1e6f, unit);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(1e6f, unit);
    } else if (operation == DATA_OPERATION_SET) {
        (isDiv ? scale.div : scale.offset) = value.toFloat();
        setScale(unit, scale);
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        if (isDiv) {
            scale.div = std::clamp(history::stepDiv(scale.div, value.getInt()), 1e-6f, 1e6f);
        } else {
            // the lines stay at the multiples of the division
            scale.offset = std::clamp((roundf(scale.offset / scale.div) + (float)value.getInt()) * scale.div, -1e6f, 1e6f);
        }
        setScale(unit, scale);
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

void data_history_trace_div(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataScale(true, operation, value);
}

void data_history_trace_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataScale(false, operation, value);
}

// the color of the field, then the colors of the channels
void data_history_colors(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = 1 + labels_and_colors::NUM_COLORS;
    }
}

void data_history_color(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = "";
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        value = Value(getTraceColor(g_selectedTrace, (uint8_t)widgetCursor.cursor), VALUE_TYPE_UINT16);
    }
}

void data_history_color_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(g_selectedTrace);
        value = trace && trace->color == widgetCursor.cursor ? 1 : 0;
    }
}

void action_history_select_color() {
    setTraceColor(g_selectedTrace, (uint8_t)getFoundWidgetAtDown().cursor);
}

void action_history_remove_trace() {
    popPage();
    removeTrace(g_selectedTrace);
}

////////////////////////////////////////////////////////////////////////////////
// The page with all the recorded fields: a heading for each module, then its fields

struct CatalogRow {
    int field; // of the catalog, of a heading the first one of the module
    bool isHeading;
};

static const std::vector<CatalogRow> &getCatalogRows() {
    // The catalog changes when a module starts: they are made again.
    static std::vector<CatalogRow> g_rows;
    static uint32_t g_revision;
    if (g_revision != getCatalogRevision()) {
        g_revision = getCatalogRevision();
        g_rows.clear();
        const auto &catalog = getCatalog();
        for (size_t i = 0; i < catalog.size(); i++) {
            if (i == 0 || catalog[i].sourceKey != catalog[i - 1].sourceKey) {
                g_rows.push_back({ (int)i, true });
            }
            g_rows.push_back({ (int)i, false });
        }
    }
    return g_rows;
}

static const CatalogRow *getCatalogRow(int index) {
    const auto &rows = getCatalogRows();
    return index >= 0 && index < (int)rows.size() ? &rows[index] : nullptr;
}

void data_history_catalog(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)getCatalogRows().size();
    }
}

void data_history_catalog_is_heading(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const CatalogRow *row = getCatalogRow(widgetCursor.cursor);
        value = row && row->isHeading ? 1 : 0;
    }
}

void data_history_catalog_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const CatalogRow *row = getCatalogRow(widgetCursor.cursor);
        if (row) {
            const CatalogField &field = getCatalog()[row->field];
            std::string sourceName = field.sourceName.empty() ? "Columns" : field.sourceName;
            value = makeText(row->isHeading ? sourceName + (field.isInUse ? "" : " (not installed)") : field.fieldLabel, 0x5e1ab814);
        }
    }
}

void data_history_catalog_unit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const CatalogRow *row = getCatalogRow(widgetCursor.cursor);
        if (row && !row->isHeading) {
            const history::FieldInfo &info = getCatalog()[row->field].info;
            value = info.bits > 0 ? makeText(std::to_string(info.bits) + (info.bits == 1 ? " bit" : " bits"), 0x5e1ab815)
                                  : Value(getUnitName((Unit)info.unit));
        }
    }
}

void data_history_catalog_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const CatalogRow *row = getCatalogRow(widgetCursor.cursor);
        if (row && !row->isHeading) {
            const CatalogField &field = getCatalog()[row->field];
            value = findTrace(field.sourceKey, field.info.name) != -1 ? 1 : 0;
        }
    }
}

void action_history_toggle_catalog_field() {
    const CatalogRow *row = getCatalogRow(getFoundWidgetAtDown().cursor);
    if (!row || row->isHeading) {
        return;
    }
    const CatalogField field = getCatalog()[row->field];
    int index = findTrace(field.sourceKey, field.info.name);
    if (index != -1) {
        removeTrace(index);
    } else if (!addTrace(field)) {
        g_deviceAppContext.errorMessage(makeText("At most " + std::to_string(persist_conf::MAX_HISTORY_TRACES) + " traces", 0x5e1ab816));
    }
}

void data_history_catalog_count(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(
            std::to_string(getTraces().size()) + " of " + std::to_string(persist_conf::MAX_HISTORY_TRACES), 0x5e1ab817
        );
    }
}

void action_history_show_catalog() {
    onShow();
    pushPage(PAGE_ID_HISTORY_CATALOG);
}

} // namespace gui
} // namespace eez
