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

// What the page "history" shows: the time, the traces with their scales, the
// cursors, the events and the values between the cursors, of the history or of a
// recording. It reads them in the thread of the source and makes the scene of the
// chart. The data and the actions of the page are in history_view_gui.cpp. Everything
// here is for the GUI thread if it doesn't say otherwise.
//
// A "time" of a recording is the position on its axis (chart_axes.h), which can be
// something else.

#include <stdint.h>

#include <string>
#include <vector>

#include <eez/gui/gui.h>
#include <eez/gui/chart_scene.h>

#include <bb3/history/chart_axes.h>
#include <bb3/history/data_source.h>
#include <bb3/history/history.h>
#include <bb3/history/recording_source.h>
#include <bb3/history/saved_view.h>

namespace eez {
namespace history_view {

static const int NUM_CURSORS = 2;

enum DrawerTab {
    DRAWER_TAB_TRACES,
    DRAWER_TAB_EVENTS,
    DRAWER_TAB_MEASURE
};

// a field that can be a trace
struct CatalogField {
    std::string sourceKey;
    std::string sourceName; // "DCP405+ #1", or with the serial number if it is not in use
    std::string fieldLabel; // "U"
    history::FieldInfo info;
    bool isInUse;
    int slotIndex; // -1: BB3+ itself, not in use, or of a recording
    // of a recording: the color its file has for the channel
    std::string channelColor;

    std::string getName() const {
        // the columns of a recording of a script have only a label
        return sourceName.empty() ? fieldLabel : sourceName + " " + fieldLabel;
    }
};

// "DCP405+ ...123456" of a module that is not in a slot
std::string getUninstalledName(const history::SourceInfo &info, const std::string &sourceKey);

// "Recording 24" if it has no name
std::string getRecordingName(int64_t id, const std::string &name);

// The fields of the catalog of the history: the modules in the slots, BB3+ itself, then the
// modules that are not here. Fields of a module are one after the other.
std::vector<CatalogField> makeCatalog(const std::vector<history::CatalogEntry> &entries);

struct Trace {
    int id; // of its requests
    std::string sourceKey;
    std::string fieldName;
    uint8_t color; // as in persist_conf::HistoryTrace

    // false until the catalog is here, and if the history has no such field
    bool isKnown = false;
    CatalogField field;

    // what is read: the points of a period (seconds) in from <= time < to
    struct Range {
        double from = 0;
        double to = 0;
        double period = 0;
    };
    Range loaded;
    std::vector<history::DataPoint> points;
    // the last request, 0: it is answered
    uint32_t request = 0;
    Range requested;
    double tailTime = 0; // of the last request of only the newest part
    double limit = 0; // there was nothing after it at the last request

    // between the cursors
    bool hasStatistics = false;
    history::Statistics statistics;

    bool isBits() const {
        return field.info.bits > 0;
    }
    Unit getUnit() const {
        return (Unit)field.info.unit;
    }
};

enum ShownSource {
    SOURCE_HISTORY,
    // a recording of the history, or the file of SENSe:DLOG:TRACe while it is written
    SOURCE_RECORDING,
    // a DLOG file
    SOURCE_FILE
};
ShownSource getSource();
void showHistory();
void showStoredRecording(int64_t id);
void showFile(const std::string &filePath);
// Any thread: the page is opened with the file, empty: with the recording in progress or the last one.
void requestRecording(const std::string &filePath);

// what the page shows, to show it again
struct Shown {
    ShownSource source = SOURCE_HISTORY;
    // of the history, 0: only a DLOG file
    int64_t recordingId = 0;
    std::string filePath;

    bool operator==(const Shown &other) const {
        return source == other.source && recordingId == other.recordingId && filePath == other.filePath;
    }
};
Shown getShown();
void showAgain(const Shown &shown);

// In every frame, also while the page is not shown: opens the page when a recording starts and
// when it ends, and saves how a recording or the history of a module is shown.
void tick();

// In every frame while the page is shown.
void update();

// The page opened from the slot view of a module. Every module has its own traces, time, scales and
// settings of the analysis there, the page is shown as the last time; after a restart of BB3+ it
// follows the newest data again. The first time: the first values of different units of the module (for a
// power channel U, I and P), up to now and at most the last 30 s. What was shown before is shown
// again when it is closed.
void showModule(int slotIndex);
bool isModulePage();
// Done by itself when the page is closed.
void leaveModule();

// for the Chart widget
gui::chart::Source *getChartSource(const gui::WidgetCursor &widgetCursor);

////////////////////////////////////////////////////////////////////////////////
// The time

bool isRecording();
const history::HorizontalAxis &getAxis();

double getStart();
double getEnd();
// what there is: from <= time < to
double getFirst();
double getLast();
// moves the chart: it doesn't follow the newest data any more
void setStart(double time);
int getTimeStep(); // of history::getAxisSteps
int getMinTimeStep();
int getMaxTimeStep();
std::string getTimeStepText(int step);
// Around the cursor, or around the middle if it is not visible. With the longest step of a
// recording all of it is shown.
void setTimeStep(int step);
// Following: the newest data, or the whole recording if it is finished (or its axis is not the
// time).
bool canFollow();
bool isFollowing();
// Follows, or stops where the chart is. A whole recording stays whole.
void toggleLive();
double getSecondsPerPixel();
// the time so many pixels later, always another one
double addPixels(double time, int pixels);

history::TimeFormat getTimeFormat();
double getUtcOffset(double time);
// "22 Dec 14:10:00", without the date with the parts of a second
std::string formatStart();
// the time without the date, with the parts of a second that a pixel is, at most so many
// decimals
std::string formatTime(double time, int maxDecimals = 6);
// with the date and without the seconds if a division is an hour or longer; withYear: the date with the
// year if it is not this year
std::string formatShownTime(double time, int maxDecimals = 6, bool withYear = true);

// the value on the axis and back, they differ only on a logarithmic one
double toAxisValue(double time);
double fromAxisValue(double value);

// between two times, of another axis between its values
std::string formatDifference(double from, double to);

// NAN: not set
double getCursor(int cursor);
void setCursor(int cursor, double time);
int getActiveCursor();
void setActiveCursor(int cursor);
// moves the chart if the time is not visible
void showTime(double time);
// All of the time range of the history, with the cursors at its ends.
void showRange(double from, double to);
// The time of the recording that is shown, in the history. Its fields that are not a trace there are
// added if there is room.
void showRecordingInHistory();
// The recording that is shown has not started yet.
bool isWaitingForTrigger();

// The time between the cursors if both are set, otherwise the time shown. True: between
// the cursors.
bool getRange(double &from, double &to);

////////////////////////////////////////////////////////////////////////////////
// The traces

// for the GUI, instead of the traces: the history is off, it is read
const std::string &getMessage();

// The revision changes with the catalog. Fields of a module are one after the other.
const std::vector<CatalogField> &getCatalog();
uint32_t getCatalogRevision();
const std::vector<Trace> &getTraces();
// nullptr if there is no such trace
const Trace *getTrace(int index);
int findTrace(const std::string &sourceKey, const std::string &fieldName);
// where the samples of the traces are
DataSource &getDataSource();
// false: too many
bool addTrace(const CatalogField &field);
void removeTrace(int index);
// 0: the color of the field, 1 .. labels_and_colors::NUM_COLORS
void setTraceColor(int index, uint8_t color);
// the color index for the widgets
uint16_t getTraceColor(int index);
uint16_t getTraceColor(int index, uint8_t color);

// The color of the field, "": it has none or the trace has another color.
std::string getTraceColorText(int index);

// The traces of the recording have the colors of their channels. The last choice is also for the
// recordings that are shown the first time.
bool isChannelColors();
void setChannelColors(bool channelColors);

// The lane has no scale, it shows all the values.
bool isLogarithmic(const Trace &trace);
// The scale of the lane of the unit, the traces of a unit have the same one.
history::ValueScale getScale(Unit unit);
void setScale(Unit unit, const history::ValueScale &scale);
// "12.003 V", with the decimals for the scale, of a logarithmic lane with so many digits
std::string formatTraceValue(const Trace &trace, double value, int logarithmicDigits = 4);
bool isAutoScale(Unit unit);
bool isAutoScale(); // of all the lanes
void setAutoScale();
// all the lanes to what is shown
void fit();

bool isOverlay();
void setOverlay(bool overlay);

////////////////////////////////////////////////////////////////////////////////
// The drawer

bool isDrawerOpen();
void setDrawerOpen(bool isOpen);
DrawerTab getDrawerTab();
void setDrawerTab(DrawerTab tab);

struct EventItem {
    double time;
    std::string title; // "Output off"
    std::string source; // "DCP405+ #1", or the text of a bookmark
    uint16_t color;
    // the recording that started or stopped, 0: another event
    int64_t recordingId;
};
// the events of the time shown, the newest first
const std::vector<EventItem> &getEventItems();
// The events and the points are read again: after a bookmark or a deleted range.
void reload();

////////////////////////////////////////////////////////////////////////////////
// What the analysis page (analysis/analysis_view.h) keeps of what is shown: the history, every module and
// every recording has its own

const persist_conf::AnalysisView &getAnalysisSettings();
void setAnalysisSettings(const persist_conf::AnalysisView &settings);
// of the trace that was analysed the last time
const AnalysisZoom &getAnalysisZoom();
void setAnalysisZoom(const AnalysisZoom &zoom);
// It is another one when the page shows something else.
uint32_t getViewId();
// The trace is of the field. In a recording the name is enough, it is the number of the column.
bool isField(const Trace &trace, const std::string &sourceKey, const std::string &fieldName);

} // namespace history_view
} // namespace eez
