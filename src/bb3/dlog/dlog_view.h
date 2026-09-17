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

#include <bb3/dlog/dlog_file.h>
#include <bb3/trigger.h>

/* DLOG File Format

OFFSET    TYPE    WIDTH    DESCRIPTION
----------------------------------------------------------------------
0               U32     4        MAGIC1 = 0x2D5A4545L

4               U32     4        MAGIC2 = 0x474F4C44L

8               U16     2        VERSION = 0x0001L

10              U16     2        Flags: RRRR RRRR RRRR RRRJ
                                    J - Jitter enabled
                                    R - Reserverd

12              U32     4        Columns: RRRR RRRR RPIU RPIU RPIU RPIU RPIU RPIU
                                                     Ch6  Ch5  Ch4  Ch3  Ch2  Ch1
                                    U - voltage
                                    I - current
                                    P - power
                                    R - reserved

16              Float   4        Period

20              Float   4        Duration

24              U32     4        Start time, timestamp

28+(n*N+m)*4    Float   4        n-th row and m-th column value, N - number of columns
*/

namespace eez {

enum DlogResourceType {
    DLOG_RESOURCE_TYPE_NONE,

    DLOG_RESOURCE_TYPE_U,
    DLOG_RESOURCE_TYPE_I,
    DLOG_RESOURCE_TYPE_P,

    DLOG_RESOURCE_TYPE_DIN0,
    DLOG_RESOURCE_TYPE_DIN1,
    DLOG_RESOURCE_TYPE_DIN2,
    DLOG_RESOURCE_TYPE_DIN3,
    DLOG_RESOURCE_TYPE_DIN4,
    DLOG_RESOURCE_TYPE_DIN5,
    DLOG_RESOURCE_TYPE_DIN6,
    DLOG_RESOURCE_TYPE_DIN7,
};

namespace dlog_view {

////////////////////////////////////////////////////////////////////////////////

static const float PERIOD_MIN = 1 / 128000.0f;
static const float PERIOD_MAX = 120.0f;
static const float PERIOD_DEFAULT = 0.02f;

static const float DURATION_MIN = 1.0f;
static const float DURATION_MAX = 86400000.0f;
static const float DURATION_DEFAULT = 60.0f;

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

// initial position of the floating legend overlays
static const int LEGEND_OVERLAY_X = 66;
static const int LEGEND_OVERLAY_Y = 13;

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

struct DlogItem {
	uint8_t slotIndex;
	uint8_t subchannelIndex;
	uint8_t resourceIndex;
	uint8_t resourceType;
};

struct Parameters : public dlog_file::Parameters {
	char filePath[MAX_PATH_LENGTH + 1] = { 0 };

    DlogItem dlogItems[MAX_NUM_OF_Y_AXES];
    int numDlogItems = 0;

    bool isDlogItemAvailable(ChannelAddress channelAddress, int resourceIndex);

    eez_err_t enableDlogItem(ChannelAddress channelAddress, int resourceIndex, bool enable);
    eez_err_t enableDlogItem(ChannelAddress channelAddress, DlogResourceType resourceType, bool enable);
    bool isDlogItemEnabled(ChannelAddress channelAddress, int resourceIndex);
    bool isDlogItemEnabled(ChannelAddress channelAddress, DlogResourceType resourceType);

    trigger::Source triggerSource = trigger::SOURCE_IMMEDIATE;

private:
    bool findDlogItemIndex(ChannelAddress channelAddress, int resourceIndex, int &dlogItemIndex);
};

struct DlogValueParams {
    int isVisible;
    double offset;
    double div;
};

struct Recording {
    Parameters parameters;

    DlogValueParams dlogValues[MAX_NUM_OF_Y_AXES];

    uint32_t size;

    double xAxisOffset;
    double xAxisDiv;

    double cursorOffset;

    float (*getValue)(uint32_t rowIndex, uint8_t columnIndex, float *max);

    uint32_t numSamples;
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

// open dlog file for viewing
bool openFile(const char *filePath, int *err = nullptr);

extern State getState();

void loadSamples();
bool isValidSample(Recording &recording, uint8_t *rowData);
float getSample(Recording &recording, uint8_t *rowData, unsigned columnIndex);

// this is called from the thread that owns SD card
void loadBookmarks();

void init();

// this is called from the thread that owns SD card
void tick();

// this should be called during GUI state managment phase
void stateManagment();

Recording &getRecording();

void initDlogValues(Recording &recording);
void calcColumnIndexes(Recording &g_recording);
int getDlogValueIndex(Recording &recording, int visibleDlogValueIndex);
bool isMulipleValuesOverlayHeuristic(Recording &recording);

/// The style of a legend label (DATA_ID_DLOG_VISIBLE_VALUE_LABEL, the cursor
/// is the visible value index) of the opened recording: the style of its trace.
const gui::Style *getLegendLabelStyle(const gui::WidgetCursor &widgetCursor);

void getLabel(Recording& recording, int valueIndex, char *text, int count);

void uploadFile();

float getSample(Recording &recording, uint8_t *rowData, unsigned columnIndex);

void appendLiveBookmark(uint32_t position, const char *bookmarkText, size_t bookmarkTextLen);

////////////////////////////////////////////////////////////////////////////////

} // namespace dlog_view
} // namespace eez
