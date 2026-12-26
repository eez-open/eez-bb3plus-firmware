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
#include <iterator>
#include <string>
#include <vector>

#include <eez/flow/private.h>

#include <bb3/datetime.h>
#include <bb3/firmware.h>
#include <bb3/conf_advanced.h>
#include <bb3/analysis/analysis_view_gui.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/data.h>
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_stacks.h>
#include <bb3/history/history_gui.h>
#include <bb3/history/history_view.h>
#include <bb3/history/history_view_gui.h>
#include <bb3/history/measure_rows.h>
#include <bb3/history/recordings_gui.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/persist_conf.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace gui {

using namespace history_view;
using namespace history_gui;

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

static void openExportedFile() {
    showOnHistoryPage([] { showFile(g_exportedFilePath); });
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
        if (getSelectedValueCursor() != -1) {
            moveValueCursor(getSelectedValueCursor(), value.getInt());
        } else {
            if (isNaN(time) || time < getStart() || time >= getEnd()) {
                time = (getStart() + getEnd()) / 2;
            } else {
                time = addPixels(time, value.getInt());
            }
            setCursor(cursor, std::clamp(time, getStart(), getEnd() - getSecondsPerPixel()));
        }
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
        setTimeStep(getTimeStepAfter(value.getInt()));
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
    setTimeStep(getTimeStepAfter(-1));
}

void action_history_zoom_out() {
    setTimeStep(getTimeStepAfter(1));
}

void data_history_can_zoom_in(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getTimeStepAfter(-1) >= getMinTimeStep();
    }
}

void data_history_can_zoom_out(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getTimeStepAfter(1) <= getMaxTimeStep();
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

////////////////////////////////////////////////////////////////////////////////
// What the page shows

// What the page showed before, the last one is shown again with Back. The page opened from a module has its
// own.
static std::vector<Shown> &getShownBefore() {
    static std::vector<Shown> g_shownBefore;
    static std::vector<Shown> g_shownBeforeOnModulePage;
    return isModulePage() ? g_shownBeforeOnModulePage : g_shownBefore;
}

static void showOnHistoryPage(const std::function<void()> &show, bool isByUser) {
    bool isOpen = isPageOnShownStack(PAGE_ID_HISTORY);
    std::vector<Shown> &shownBefore = getShownBefore();
    if (!isOpen) {
        shownBefore.clear();
    }
    Shown shown = getShown();
    show();
    if (isOpen && !(shown == getShown()) && (isByUser || shown.source == SOURCE_HISTORY)) {
        shownBefore.push_back(shown);
    }
    if (isByUser || !isOpen) {
        openPage(PAGE_ID_HISTORY);
    }
}

void showOnHistoryPage(const std::function<void()> &show) {
    showOnHistoryPage(show, true);
}

void replaceOnHistoryPage(const std::function<void()> &show) {
    showOnHistoryPage(show, false);
}

void action_show_history() {
    leaveModule();
    getShownBefore().clear();
    showHistory();
    openPage(PAGE_ID_HISTORY);
}

void action_history_back() {
    std::vector<Shown> &shownBefore = getShownBefore();
    if (shownBefore.empty()) {
        popPage();
    } else {
        Shown shown = shownBefore.back();
        shownBefore.pop_back();
        showAgain(shown);
    }
}

void closeDeletedRecording(int64_t id) {
    std::vector<Shown> &shownBefore = getShownBefore();
    shownBefore.erase(
        std::remove_if(shownBefore.begin(), shownBefore.end(), [id](const Shown &shown) { return shown.recordingId == id; }),
        shownBefore.end()
    );
    if (getActivePageId() == PAGE_ID_HISTORY && isRecording() && getRecordingInfo().stored.id == id) {
        action_history_back();
    }
}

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
        getShownBefore().clear();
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
        double first = info.rowAxis.first;
        double end = info.rowAxis.getEnd(info.numRows);
        std::string text;
        if (getAxis().isTime()) {
            text = history::formatDuration(end - first);
        } else {
            std::string label = info.parameters->xAxis.label;
            double step = info.rowAxis.step;
            text = (label.empty() ? "" : label + " ") + history::formatPosition(getAxis(), first, step) + " \u2013 " + history::formatPosition(getAxis(), end, step);
        }
        char size[32];
        formatBytes(info.size, size, sizeof(size));
        value = makeText(text + ", " + size, 0x5e1ab81a);
    }
}

void data_history_recording_comment(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(getComment(), 0x5e1ab81b);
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
    if (isRecording()) {
        history_view::addBookmark(g_bookmarkTime, bookmarkText);
    } else if (history::addEvent(history::EVENT_BOOKMARK, -1, -1, bookmarkText.c_str(), g_bookmarkTime)) {
        reload();
    } else {
        showError(history::RESULT_OFF);
    }
}

void data_history_can_add_bookmark(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !isRecording() || canAddBookmark() ? 1 : 0;
    }
}

// At the cursor if it is shown, otherwise now, or in the middle of what is shown of a recording that is
// finished.
void action_history_add_bookmark() {
    popPage();
    double cursor = getCursor(getActiveCursor());
    double end = std::min(getEnd(), getLast());
    g_bookmarkTime = cursor >= getStart() && cursor < getEnd() ? cursor :
        !isRecording() ? history::getTime() : getRecordingInfo().isLive ? getLast() : (getStart() + end) / 2;
    std::string time = isRecording() ? formatShownTime(g_bookmarkTime) : formatTime(g_bookmarkTime);
    startTextKeypad(("Bookmark at " + time + ": ").c_str(), "", 0, MAX_BOOKMARK_TEXT_LENGTH, false, addBookmark, popPage);
}

static void setEnteredComment(char *text) {
    std::string comment = text;
    popPage();
    setComment(comment);
}

void data_history_can_change_comment(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canChangeComment() ? 1 : 0;
    }
}

void action_history_change_comment() {
    popPage();
    startTextKeypad("Comment: ", getComment().c_str(), 0, dlog_file::MAX_COMMENT_LENGTH, false, setEnteredComment, popPage);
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
            float div = getLaneScale(trace->getUnit()).lines.div;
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

void data_history_event_is_editable(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const EventItem *item = getEventItem(widgetCursor);
        value = item && item->isEditable ? 1 : 0;
    }
}

static EventItem g_editedEvent;

void action_history_edit_event() {
    const EventItem *item = getEventItem(getFoundWidgetAtDown());
    if (item && item->isEditable) {
        g_editedEvent = *item;
        pushPage(PAGE_ID_HISTORY_BOOKMARK_MENU);
    }
}

void data_history_bookmark_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_editedEvent.text.empty() ? Value("Bookmark") : makeText(g_editedEvent.text, 0x5e1ab810);
    }
}

void data_history_bookmark_time(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(formatShownTime(g_editedEvent.time), 0x5e1ab81c);
    }
}

static void setBookmarkText(char *text) {
    std::string bookmarkText = text;
    popPage();
    changeBookmark(g_editedEvent, bookmarkText);
}

void action_history_change_bookmark() {
    popPage();
    startTextKeypad("Bookmark: ", g_editedEvent.text.c_str(), 1, MAX_BOOKMARK_TEXT_LENGTH, false, setBookmarkText, popPage);
}

void action_history_delete_bookmark() {
    popPage();
    changeBookmark(g_editedEvent, "");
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
    setShownMeasured(false);
}

// 1: only between the cursors
void data_history_are_cursors_measured(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = areBothCursorsSet() && !isShownMeasured() ? 1 : 0;
    }
}

void data_history_are_cursors_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = areBothCursorsSet() ? 1 : 0;
    }
}

void action_history_measure_shown() {
    if (areBothCursorsSet()) {
        setShownMeasured(true);
    }
}

void action_history_measure_cursors() {
    setShownMeasured(false);
}

static std::vector<MeasureRow> g_measureRows;

static const MeasureRow *getMeasureRow(const WidgetCursor &widgetCursor) {
    int index = widgetCursor.cursor;
    return index >= 0 && index < (int)g_measureRows.size() ? &g_measureRows[index] : nullptr;
}

void data_history_measure_rows(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        g_measureRows = makeMeasureRows();
        value = (int)g_measureRows.size();
    }
}

void data_history_measure_row_kind(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const MeasureRow *row = getMeasureRow(widgetCursor);
        value = row ? (int)row->kind : 0;
    }
}

void data_history_measure_row_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const MeasureRow *row = getMeasureRow(widgetCursor);
        value = row ? makeText(row->name, 0x5e1ab80d) : Value("");
    }
}

void data_history_measure_row_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const MeasureRow *row = getMeasureRow(widgetCursor);
        value = row ? makeText(row->value, 0x5e1ab80e) : Value("");
    }
}

void data_history_measure_row_color(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = "";
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        const MeasureRow *row = getMeasureRow(widgetCursor);
        if (row && row->trace != -1) {
            value = Value(getTraceColor(row->trace), VALUE_TYPE_UINT16);
        }
    }
}

// a tap on the heading opens the analysis of the trace
void data_history_measure_row_can_analyze(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const MeasureRow *row = getMeasureRow(widgetCursor);
        value = row && row->kind == MeasureRow::HEADING && canAnalyzeTrace(row->trace) ? 1 : 0;
    }
}

// The values of a chart have no range to show on the keypad, this only keeps them in what a float can do.
static const float MAX_CHART_VALUE = 1e6f;

static int g_enteredValueCursor;

static void setEnteredValueCursor(float value) {
    popPage();
    setValueCursor(g_enteredValueCursor, std::clamp(value, -MAX_CHART_VALUE, MAX_CHART_VALUE));
}

static void enterValueCursor(int cursor) {
    const Trace *trace = getTrace(getValueCursorTrace());
    if (!trace) {
        return;
    }
    g_enteredValueCursor = cursor;
    selectValueCursor(cursor);
    NumericKeypadOptions options;
    options.editValueUnit = trace->getUnit();
    options.min = -INFINITY;
    options.flags.dotButtonEnabled = true;
    double value = getValueCursor(cursor);
    startNumericKeypad(cursor == 0 ? "Y1" : "Y2", Value(isNaN(value) ? 0 : (float)value, trace->getUnit()), options, setEnteredValueCursor, nullptr, nullptr);
}

void action_history_select_measure_row() {
    const MeasureRow *row = getMeasureRow(getFoundWidgetAtDown());
    if (!row || row->trace == -1) {
        return;
    }
    if (row->kind == MeasureRow::HEADING) {
        showTraceAnalysis(row->trace);
    } else if (row->valueCursor != -1) {
        enterValueCursor(row->valueCursor);
    } else if (getPossibleMeasurements(*getTrace(row->trace))) {
        g_selectedTrace = row->trace;
        pushPage(PAGE_ID_HISTORY_MEASUREMENTS);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The page with the measurements of a trace

static std::vector<dlog_file::Measurement> getShownMeasurements() {
    std::vector<dlog_file::Measurement> measurements;
    const Trace *trace = getTrace(g_selectedTrace);
    uint32_t possible = trace ? getPossibleMeasurements(*trace) : 0;
    std::copy_if(std::begin(MEASUREMENTS), std::end(MEASUREMENTS), std::back_inserter(measurements), [possible](dlog_file::Measurement measurement) {
        return possible >> measurement & 1;
    });
    return measurements;
}

void data_history_measurements(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)getShownMeasurements().size();
    }
}

void data_history_measurement_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        std::vector<dlog_file::Measurement> measurements = getShownMeasurements();
        bool isValid = widgetCursor.cursor >= 0 && widgetCursor.cursor < (int)measurements.size();
        value = isValid ? getMeasurementName(measurements[widgetCursor.cursor]) : "";
    }
}

void data_history_measurement_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        std::vector<dlog_file::Measurement> measurements = getShownMeasurements();
        bool isValid = widgetCursor.cursor >= 0 && widgetCursor.cursor < (int)measurements.size();
        value = isValid ? (int)(getMeasurements(*getTrace(g_selectedTrace)) >> measurements[widgetCursor.cursor] & 1) : 0;
    }
}

void action_history_toggle_measurement() {
    std::vector<dlog_file::Measurement> measurements = getShownMeasurements();
    int index = getFoundWidgetAtDown().cursor;
    if (index >= 0 && index < (int)measurements.size()) {
        setMeasurements(g_selectedTrace, getMeasurements(*getTrace(g_selectedTrace)) ^ 1u << measurements[index]);
    }
}

void action_history_show_measurements() {
    pushPage(PAGE_ID_HISTORY_MEASUREMENTS);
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

static const Trace *getScaledTrace() {
    const Trace *trace = getTrace(g_selectedTrace);
    return trace && trace->isKnown && !trace->isBits() && !isLogarithmic(*trace) ? trace : nullptr;
}

struct ScaleMode {
    dlog_file::AxisMode mode;
    const char *name;
};

// the full range only if the recording has it
static std::vector<ScaleMode> getScaleModes(Unit unit) {
    std::vector<ScaleMode> modes = {
        { dlog_file::AXIS_MODE_AUTO, "Auto" },
        { dlog_file::AXIS_MODE_GROW, "Only grows" }
    };
    if (canBeFullScale(unit) || getScaleSettings(unit).mode == dlog_file::AXIS_MODE_FULL) {
        modes.push_back({ dlog_file::AXIS_MODE_FULL, "Full range" });
    }
    modes.push_back({ dlog_file::AXIS_MODE_FIXED, "Fixed" });
    return modes;
}

void data_history_trace_scale_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Trace *trace = getScaledTrace();
    if (!trace) {
        return;
    }
    std::vector<ScaleMode> modes = getScaleModes(trace->getUnit());
    SavedView::Scale scale = getScaleSettings(trace->getUnit());
    if (operation == DATA_OPERATION_GET) {
        auto mode = std::find_if(modes.begin(), modes.end(), [&](const ScaleMode &mode) { return mode.mode == scale.mode; });
        value = (int)(mode - modes.begin());
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        if (index >= 0 && index < (int)modes.size()) {
            scale.mode = modes[index].mode;
            // it stays as it is now
            scale.min = getLaneScale(trace->getUnit()).min;
            scale.max = getLaneScale(trace->getUnit()).max;
            setScaleSettings(scale);
        }
    }
}

void data_history_trace_scale_modes(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Trace *trace = getScaledTrace();
    if (operation == DATA_OPERATION_GET && trace) {
        std::vector<ScaleMode> modes = getScaleModes(trace->getUnit());
        value = makeOptions((int)modes.size(), [&](int i) { return Value(modes[i].name); });
    }
}

void data_history_trace_include_zero(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Trace *trace = getScaledTrace();
    if (!trace) {
        return;
    }
    SavedView::Scale scale = getScaleSettings(trace->getUnit());
    if (operation == DATA_OPERATION_GET) {
        value = scale.includeZero ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        scale.includeZero = value.toBool();
        setScaleSettings(scale);
    }
}

void data_history_trace_is_fixed_scale(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getScaledTrace();
        value = trace && getScaleSettings(trace->getUnit()).mode == dlog_file::AXIS_MODE_FIXED ? 1 : 0;
    }
}

static void dataScale(bool isDiv, DataOperationEnum operation, Value &value) {
    static const float MIN_DIV = 1e-6f;
    const Trace *trace = getScaledTrace();
    if (!trace) {
        return;
    }
    Unit unit = trace->getUnit();
    const LaneScale scale = getLaneScale(unit);
    float div = scale.lines.div;
    if (operation == DATA_OPERATION_GET) {
        value = isDiv ? makeText(history::formatLevel(div, div, unit), 0x5e1ab812) :
            makeText(history::formatLevel(scale.min, std::min(div, (float)fabs(scale.min - scale.lines.offset) + div), unit), 0x5e1ab813);
    } else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
        value = Value(isDiv ? div : scale.min, unit);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = isDiv ? "Per division" : "Lowest value";
    } else if (operation == DATA_OPERATION_GET_MIN) {
        // Without it a division is not negative. None has a max.
        if (!isDiv) {
            value = Value(-INFINITY, unit);
        }
    } else if (operation == DATA_OPERATION_SET) {
        float newValue = value.toFloat();
        if (!isDiv) {
            setScaleMin(unit, std::clamp(newValue, -MAX_CHART_VALUE, MAX_CHART_VALUE));
        } else if (newValue > 0) {
            setScaleDiv(unit, std::clamp(newValue, MIN_DIV, MAX_CHART_VALUE));
        }
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        if (isDiv) {
            setScaleDiv(unit, std::clamp(history::stepDiv(div, value.getInt()), MIN_DIV, MAX_CHART_VALUE));
        } else {
            // at the multiples of the division
            setScaleMin(unit, std::clamp((roundf(scale.min / div) + (float)value.getInt()) * div, -MAX_CHART_VALUE, MAX_CHART_VALUE));
        }
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

void data_history_trace_div(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataScale(true, operation, value);
}

void data_history_trace_min(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataScale(false, operation, value);
}

// of values, also logarithmic ones
void data_history_trace_has_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(g_selectedTrace);
        value = trace && trace->isKnown && !trace->isBits() ? 1 : 0;
    }
}

void data_history_trace_has_value_cursors(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getValueCursorTrace() == g_selectedTrace ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        setValueCursorTrace(value.toBool() ? g_selectedTrace : -1);
    }
}

// "Mean, Min, Max", or how many
void data_history_trace_measurements(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    static const int MAX_NAMES = 2;
    const Trace *trace = getTrace(g_selectedTrace);
    if (operation != DATA_OPERATION_GET || !trace) {
        return;
    }
    uint32_t chosen = getMeasurements(*trace);
    std::string names;
    int count = 0;
    for (dlog_file::Measurement measurement : MEASUREMENTS) {
        if (chosen >> measurement & 1) {
            names += (count > 0 ? ", " : "") + std::string(getMeasurementName(measurement));
            count++;
        }
    }
    value = count == 0 ? Value("None") : makeText(count > MAX_NAMES ? std::to_string(count) : names, 0x5e1ab80f);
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
        value = trace && trace->customColor.empty() && trace->color == widgetCursor.cursor ? 1 : 0;
    }
}

void action_history_select_color() {
    setTraceColor(g_selectedTrace, (uint8_t)getFoundWidgetAtDown().cursor);
}

void data_history_has_custom_color(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Trace *trace = getTrace(g_selectedTrace);
        value = trace && !trace->customColor.empty() ? 1 : 0;
    }
}

void data_history_custom_color(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = "";
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        value = Value(getTraceColor(g_selectedTrace), VALUE_TYPE_UINT16);
    }
}

// Without the "#": the first page of the keypad doesn't have it.
static void setEnteredColor(char *text) {
    static const size_t NUM_DIGITS = 6;
    std::string digits = *text == '#' ? text + 1 : text;
    if (digits.size() != NUM_DIGITS || digits.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
        g_deviceAppContext.errorMessage("6 digits: RRGGBB, each 0 - 9 or A - F");
        return;
    }
    popPage();
    std::transform(digits.begin(), digits.end(), digits.begin(), [](char digit) { return (char)toupper(digit); });
    setTraceCustomColor(g_selectedTrace, "#" + digits);
}

void action_history_enter_color() {
    static const int MAX_LENGTH = 7;
    uint8_t r = 0, g = 0, b = 0;
    getTraceRgb(g_selectedTrace, r, g, b);
    char text[MAX_LENGTH + 1];
    snprintf(text, sizeof(text), "%02X%02X%02X", r, g, b);
    startTextKeypad("Color RRGGBB: ", text, MAX_LENGTH - 1, MAX_LENGTH, false, setEnteredColor, popPage);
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
    if (!isRecording()) {
        // reads it again
        showHistory();
    }
    pushPage(PAGE_ID_HISTORY_CATALOG);
}

} // namespace gui
} // namespace eez
