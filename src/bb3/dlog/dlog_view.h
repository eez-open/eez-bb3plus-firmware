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

#include <eez/gui/gui.h>
#include <eez/gui/widgets/yt_graph.h>

#include <bb3/dlog/dlog_parameters.h>

namespace eez {

namespace dlog_view {

////////////////////////////////////////////////////////////////////////////////
// Layout of the "dlog_view" page.
//
// These values must match the widget sizes of the "dlog_view" page in
// bb3-plus-firmware.eez-project. When that page layout changes, update only
// the values here: everything in dlog_view.cpp is derived from them.

// page size
static const int VIEW_PAGE_WIDTH = 800;
static const int VIEW_PAGE_HEIGHT = 480;

// YT graph size when the right drawer is closed and the legend is not docked
static const int MAX_VIEW_WIDTH = 800;
static const int MAX_VIEW_HEIGHT = 424;

// YT graph width when the right drawer is open (drawer is on the right of the graph)
static const int VIEW_WIDTH_WITH_DRAWER = 533;

// YT graph height when the legend is docked (docked legend is above the graph)
static const int VIEW_HEIGHT_WITH_DOCKED_LEGEND = 361;

// the floating legends of the dlog_view page (the containers "multiple values
// legend" and "single value legend"): the position, the height of the labels
// row and of a value row of the multiple values legend
static const int LEGEND_X = 66;
static const int LEGEND_Y = 13;
static const int MULTIPLE_VALUES_LEGEND_WIDTH = 443;
static const int MULTIPLE_VALUES_LEGEND_LABELS_HEIGHT = 56;
static const int MULTIPLE_VALUES_LEGEND_ROW_HEIGHT = 40;
static const int SINGLE_VALUE_LEGEND_WIDTH = 508;
static const int SINGLE_VALUE_LEGEND_HEIGHT = 98;

// touch region around the cursor, at the bottom of the YT graph, used to drag the cursor
static const int CURSOR_DRAG_REGION_WIDTH = 133;
static const int CURSOR_DRAG_REGION_HEIGHT = 66;

// width of one horizontal grid division (12 divisions when the drawer is closed)
static const uint32_t WIDTH_PER_DIVISION = MAX_VIEW_WIDTH / 12;

////////////////////////////////////////////////////////////////////////////////

enum State {
    STATE_STARTING,
    STATE_LOADING,
    STATE_ERROR,
    STATE_READY
};

struct DlogValueParams {
    int isVisible;
    double offset;
    double div;
};

// A recording the view shows: the live recording (dlog_record) or a file.
struct Recording {
    // parameters.period is the period of the rows
    dlog_record::Parameters parameters;

    DlogValueParams dlogValues[MAX_NUM_OF_Y_AXES];

    // the rows: written so far (the live recording) or in the file
    uint32_t numRows;

    // The time of a screen column (the period of the rows times the zoom)
    // and the number of screen columns of the whole recording at that zoom.
    // The live recording is not zoomed: a row per column.
    double viewPeriod;
    uint32_t viewSize;

    double xAxisOffset;
    double xAxisDiv;

    double cursorOffset;

    // the value of a column at a screen column (the min and the max of the
    // rows in it)
    float (*getValue)(uint32_t position, uint8_t columnIndex, float *max);

    double xAxisDivMin;
    double xAxisDivMax;

    uint32_t dataOffset;

    uint8_t selectedValueIndex;

    uint32_t columnDataIndexes[MAX_NUM_OF_Y_AXES];
    uint8_t columnBitMask[MAX_NUM_OF_Y_AXES];
    uint32_t numBytesPerRow;
};

////////////////////////////////////////////////////////////////////////////////

extern bool g_showLatest;

////////////////////////////////////////////////////////////////////////////////

// Opens the DLOG file for viewing (in the background thread, the call from
// another thread is sent to it). The error is reported in err if given.
bool openFile(const char *filePath, int *err = nullptr);

State getState();

// the background thread: the rows of the file view, the bookmarks of the
// visible part
void loadSamples();
void loadBookmarks();

bool isValidSample(const Recording &recording, const uint8_t *rowData);
// the value of the column in the row, rowData at the start of the row
float getSample(const Recording &recording, const uint8_t *rowData, unsigned columnIndex);

void init();

// background thread tick
void tick();

// called during the GUI state management phase (stateManagment)
void stateManagment();

Recording &getRecording();

void initDlogValues(Recording &recording);
void calcColumnIndexes(Recording &recording);
int getDlogValueIndex(Recording &recording, int visibleDlogValueIndex);
bool isMultipleValuesOverlayHeuristic(Recording &recording);

void getLabel(Recording& recording, int valueIndex, char *text, int count);

// The color of the column in the selected theme (r, g, b), from the file: the
// field color, or the channel color with channelColor. False if the column
// has no color (SENSe:DLOG:TRACe), then the trace has the color of its
// style.
bool getColor(Recording &recording, int valueIndex, bool channelColor, uint8_t &r, uint8_t &g, uint8_t &b);

// The color index of the trace of the column: its color (the field color, or
// the channel color with the "Channel colors" option of the view) as the
// runtime color of the column index (display::setRuntimeColor), or
// TRANSPARENT_COLOR_INDEX if the column has no color.
uint16_t getTraceColor(Recording &recording, int valueIndex);

/// The color of a legend label (DATA_ID_DLOG_VISIBLE_VALUE_LABEL, the cursor
/// is the visible value index) of the opened recording: the color of its
/// trace.
uint16_t getLegendLabelColor(const gui::WidgetCursor &widgetCursor);

void uploadFile();

void appendLiveBookmark(uint32_t position, const char *bookmarkText, size_t bookmarkTextLen);

////////////////////////////////////////////////////////////////////////////////

} // namespace dlog_view
} // namespace eez
