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

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <float.h>
#include <assert.h>

#include <bb3/system.h>
#include <bb3/hmi.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/storage/file_transfer.h>
#include <bb3/dlog/dlog_view_internal.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/scpi/scpi.h>
#include <bb3/serial_scpi.h>
#include <bb3/gui/app_context.h>
#include <bb3/scripting/script_gui.h>
#include <bb3/gui/animations.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/ethernet_scpi.h>

#include <eez/gui/gui.h>
#include <eez/gui/widgets/containers/container.h>

#include <bb3/storage/file.h>

#include <bb3/gui/document.h>

namespace eez {

using namespace scpi;

namespace dlog_view {

////////////////////////////////////////////////////////////////////////////////

int g_viewWidth = MAX_VIEW_WIDTH;
int g_viewHeight = MAX_VIEW_HEIGHT;
int g_numHorzDivisions = MAX_VIEW_WIDTH / WIDTH_PER_DIVISION;

// getState is STATE_STARTING (no loading indicator yet) for this long after
// the loading started
static const uint32_t STARTING_STATE_MS = 1000;

// loadBlockElements loads for at most this long, the rest in the next tick
static const uint32_t LOAD_BLOCK_ELEMENTS_MAX_MS = 50;

static State g_state;
static uint32_t g_loadingStartTickCount;
bool g_showLatest = true;
static char g_filePath[MAX_PATH_LENGTH + 1];
Recording g_dlogFile;
static Recording g_previousDlogFile;
uint32_t g_refreshCounter;

// the rows, the bookmarks and the block elements of the view of a file (see
// init), first the header and the meta fields of the file (openFile)
static const uint32_t VIEW_BUFFER_SIZE = 3 * 512 * 1024;
alignas(8) static uint8_t g_viewBuffer[VIEW_BUFFER_SIZE];

static uint8_t *g_rowDataStart;
static const uint32_t ROW_DATA_BUFFER_SIZE = 65536;

static uint8_t *g_bookmarksDataStart;
Bookmark *g_bookmarks;
static const uint32_t BOOKMARKS_DATA_SIZE = 2 * (BOOKMARKS_PER_PAGE * (sizeof(Bookmark) + dlog_file::MAX_BOOKMARK_TEXT_LEN + 1));
uint32_t g_selectedBookmarkIndex = -1;
uint32_t g_bookmarksScrollPosition = 0;
uint32_t g_loadedBookmarksScrollPosition = 0;
static uint8_t *g_visibleBookmarksBuffer;
uint8_t *g_visibleBookmarks;
static uint32_t *g_visibleBookmarkIndexesBuffer;
static uint32_t *g_visibleBookmarkIndexes;

struct BlockElement {
    float min;
    float max;
};
static BlockElement *g_blockElements;
static uint32_t g_rowIndexStart;
static uint32_t g_rowIndexEnd;
static double g_loadScale;
static uint32_t g_loadedRowIndex;
static void loadBlockElements();

static bool g_fileIsOpen;
static storage::File g_file;
static uint32_t g_cacheRowIndexStart;
static uint32_t g_cacheRowIndexEnd;

static bool g_isLoading;
static bool g_refreshed;
static bool g_wasExecuting;

static Recording *g_cacheRecording;
static int g_cacheDlogValueIndex;
static float g_cacheMin;
static float g_cacheMax;

////////////////////////////////////////////////////////////////////////////////

static void loadVisibleBookmarks(uint32_t positionStart, uint32_t positionEnd);

////////////////////////////////////////////////////////////////////////////////

void init() {
    g_rowDataStart = g_viewBuffer;
    g_bookmarksDataStart = g_rowDataStart + ROW_DATA_BUFFER_SIZE;
    g_bookmarks = (Bookmark *)g_bookmarksDataStart;
    g_visibleBookmarksBuffer = g_bookmarksDataStart + BOOKMARKS_DATA_SIZE;
    g_visibleBookmarkIndexesBuffer = (uint32_t *)(g_visibleBookmarksBuffer + 2 * MAX_VIEW_WIDTH);
    g_blockElements = (BlockElement *)(g_visibleBookmarkIndexesBuffer + 2 * MAX_VIEW_WIDTH);
}

void tick() {
	if (gui::isPageOnStack(PAGE_ID_DLOG_VIEW) && &getRecording() == &g_dlogFile && g_state == STATE_READY) {
		loadSamples();

		if (g_bookmarksScrollPosition != g_loadedBookmarksScrollPosition) {
			loadBookmarks();
		}
	}
}

void loadSamples() {
    uint32_t rowIndexStart = dlog_view::getPosition(getRecording());
    uint32_t rowIndexEnd = rowIndexStart + g_viewWidth;
    if (rowIndexStart > 0) {
        rowIndexStart = rowIndexStart - 1;
    }
    auto loadScale = g_dlogFile.xAxisDiv / g_dlogFile.xAxisDivMin;

    uint32_t numRows = rowIndexEnd - rowIndexStart;

    if (rowIndexStart != g_rowIndexStart || rowIndexEnd != g_rowIndexEnd || loadScale != g_loadScale) {
        uint32_t n = numRows * g_dlogFile.parameters.numYAxes;
        for (unsigned i = 0; i < n; i++) {
            g_blockElements[i].min = NAN;
            g_blockElements[i].max = NAN;
        }
        g_rowIndexStart = rowIndexStart;
        g_rowIndexEnd = rowIndexEnd;
        g_loadScale = loadScale;
        g_loadedRowIndex = 0;

        auto positionStart = (uint32_t)floorf(rowIndexStart * loadScale);
        auto positionEnd = (uint32_t)ceilf(rowIndexEnd * loadScale);
        loadVisibleBookmarks(positionStart, positionEnd);
    }

    if (g_loadedRowIndex < numRows) {
        loadBlockElements();

		g_cacheRecording = nullptr;
    }
}

State getState() {
    if (g_showLatest) {
        if (g_wasExecuting) {
            return STATE_READY;
        }
    }

    if (g_state == STATE_LOADING) {
        if (millis() - g_loadingStartTickCount < STARTING_STATE_MS) {
            return STATE_STARTING;
        }
        return STATE_LOADING;
    }

    return g_state;
}

void stateManagment() {
    auto newViewWidth = persist_conf::devConf.dlogViewDrawerIsOpen ? VIEW_WIDTH_WITH_DRAWER : MAX_VIEW_WIDTH;
    if (newViewWidth != g_viewWidth) {
        g_viewWidth = newViewWidth;
        g_numHorzDivisions = g_viewWidth / WIDTH_PER_DIVISION;

        auto &recording = getRecording();
        if (&recording == &g_dlogFile) {
            g_dlogFile.xAxisDivMin = g_viewWidth * g_dlogFile.parameters.xAxis.step / g_numHorzDivisions;
            g_dlogFile.xAxisDivMax = MAX(g_dlogFile.numRows, (uint32_t)g_viewWidth) * g_dlogFile.parameters.xAxis.step / g_numHorzDivisions;
            if (g_dlogFile.xAxisDiv < g_dlogFile.xAxisDivMin) {
                changeXAxisDiv(g_dlogFile, g_dlogFile.xAxisDivMin);
            } else if (g_dlogFile.xAxisDiv > g_dlogFile.xAxisDivMax) {
                changeXAxisDiv(g_dlogFile, g_dlogFile.xAxisDivMax);
            }
        }

        if (recording.cursorOffset >= (g_viewWidth - 1) * recording.viewPeriod) {
            recording.cursorOffset = (g_viewWidth - 1) * recording.viewPeriod;
        }
    }

    auto newViewHeight = persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK && !persist_conf::devConf.dlogViewDrawerIsOpen ? VIEW_HEIGHT_WITH_DOCKED_LEGEND : MAX_VIEW_HEIGHT;
    if (newViewHeight != g_viewHeight) {
        g_viewHeight = newViewHeight;
    }

	// the page of an app or the GUI of a script is on the page stack: the
	// script shows the recording when it wants to, the view doesn't replace
	// its page
	auto isScriptPageOnStack = [] {
		return gui::isExternalPageOnStack() || scripting::scriptGuiIsOnStack();
	};

	auto isExecuting = dlog_record::isExecuting();
	if (!isExecuting && g_wasExecuting) {
		if (gui::isPageOnStack(PAGE_ID_DLOG_VIEW)) {
			if (isScriptPageOnStack()) {
				gui::removePageFromStack(PAGE_ID_DLOG_VIEW);
			} else {
				openFile(dlog_record::getLatestFilePath());
			}
		} else {
			if (isScriptPageOnStack()) {
			} else {
				gui::showPage(PAGE_ID_DLOG_VIEW);
				openFile(dlog_record::getLatestFilePath());
			}
		}
	} else if (isExecuting && !g_wasExecuting) {
		if (!isScriptPageOnStack()) {
            g_showLatest = true;
            if (!gui::isPageOnStack(PAGE_ID_DLOG_VIEW)) {
                gui::showPage(PAGE_ID_DLOG_VIEW);
            } else {
                eez::gui::refreshScreen();
            }
		}
    }
	g_wasExecuting = isExecuting;

	if (g_refreshed) {
		++g_refreshCounter;
		g_refreshed = false;
	}
}

bool isValidSample(const Recording &recording, const uint8_t *rowData) {
	return !recording.parameters.dataContainsSampleValidityBit || (*rowData & 0x80);
}

float getSample(const Recording &recording, const uint8_t *rowData, unsigned columnIndex) {
	auto &yAxis = recording.parameters.yAxes[columnIndex];
	auto columnData = rowData + recording.columnDataIndexes[columnIndex];

	if (yAxis.dataType == dlog_file::DATA_TYPE_BIT) {
		return *columnData & recording.columnBitMask[columnIndex] ? 1.0f : 0.0f;
	}

	if (yAxis.dataType == dlog_file::DATA_TYPE_INT16_BE) {
		auto iValue = int16_t((columnData[0] << 8) | columnData[1]);
		return float(yAxis.transformOffset + yAxis.transformScale * iValue);
	}

	if (yAxis.dataType == dlog_file::DATA_TYPE_INT24_BE) {
		auto iValue = ((int32_t)((columnData[0] << 24) | (columnData[1] << 16) | (columnData[2] << 8))) >> 8;
		return float(yAxis.transformOffset + yAxis.transformScale * iValue);
	}

	if (yAxis.dataType == dlog_file::DATA_TYPE_FLOAT) {
		float value;
		memcpy(&value, columnData, sizeof(float));
		return value;
	}

	// calcColumnIndexes accepts only the types above
	return NAN;
}

static uint8_t *readMoreSamples(uint32_t rowIndex) {
	if (!g_fileIsOpen) {
		if (!g_file.open(g_filePath, storage::File::MODE_READ)) {
			return nullptr;
		}
		g_fileIsOpen = true;
	}

    auto filePosition = g_dlogFile.dataOffset + rowIndex * g_dlogFile.numBytesPerRow;

	if (!g_file.seek(filePosition)) {
		return nullptr;
	}
	
	auto numSamplesPerValue = (unsigned)round(g_loadScale);
    auto remaining = g_file.size() - filePosition;
    auto maxRequiredPerView = (g_rowIndexEnd - g_rowIndexStart) * numSamplesPerValue * g_dlogFile.numBytesPerRow;
	uint32_t bytesToRead = (uint32_t)MIN(MIN(ROW_DATA_BUFFER_SIZE, remaining), maxRequiredPerView);
    bytesToRead = (bytesToRead / g_dlogFile.numBytesPerRow) * g_dlogFile.numBytesPerRow;

	uint32_t bytesRead = (uint32_t)g_file.read(g_rowDataStart, bytesToRead);
	if (bytesRead != bytesToRead) {
		return nullptr;
	}

	g_cacheRowIndexStart = rowIndex;
	g_cacheRowIndexEnd = rowIndex + bytesRead / g_dlogFile.numBytesPerRow;

	return g_rowDataStart;
}

static uint32_t g_liveBookmarkPositions[MAX_VIEW_WIDTH];

void appendLiveBookmark(uint32_t position, const char *bookmarkText, size_t bookmarkTextLen) {
	auto &recording = getRecording();

	auto bookmarks = g_bookmarks == (Bookmark *)g_bookmarksDataStart ? (Bookmark *)(g_bookmarksDataStart + BOOKMARKS_DATA_SIZE / 2) : (Bookmark *)g_bookmarksDataStart;

	recording.parameters.bookmarksSize++;

    int i;
    char *text = (char *)(bookmarks + BOOKMARKS_PER_PAGE);

    if (recording.parameters.bookmarksSize > BOOKMARKS_PER_PAGE) {
		for (uint32_t i = 1; i < BOOKMARKS_PER_PAGE; i++) {
			bookmarks[i-1].position = g_bookmarks[i].position;
			bookmarks[i-1].text = text;
			auto len = strlen(g_bookmarks[i].text);
			memcpy(text, g_bookmarks[i].text, len + 1);
			text += len + 1;
		}
		i = BOOKMARKS_PER_PAGE - 1;
	} else {
		memcpy(bookmarks, g_bookmarks, (recording.parameters.bookmarksSize - 1) * sizeof(Bookmark));

        i = recording.parameters.bookmarksSize - 1;
        if (i > 0) {
            text = (char *)(bookmarks[i-1].text + strlen(bookmarks[i-1].text) + 1);
        }
    }

    bookmarks[i].position = position;
    bookmarks[i].text = text;
    memcpy(text, bookmarkText, bookmarkTextLen);
    text[bookmarkTextLen] = 0;

	g_bookmarks = bookmarks;

    if (recording.parameters.bookmarksSize <= MAX_VIEW_WIDTH) {
        g_liveBookmarkPositions[recording.parameters.bookmarksSize - 1] = position;
    } else {
        for (int i = 1; i < MAX_VIEW_WIDTH; i++) {
            g_liveBookmarkPositions[i-1] = g_liveBookmarkPositions[i];
        }
        g_liveBookmarkPositions[MAX_VIEW_WIDTH - 1] = position;
    }
}

uint8_t *getLiveVisibleBookmarks() {
	auto &recording = getRecording();

	uint8_t *visibleBookmarks = g_visibleBookmarksBuffer;

	for (int i = 0; i < g_viewWidth; i++) {
		visibleBookmarks[i] = 0;
	}

    for (int i = MIN(MAX_VIEW_WIDTH, recording.parameters.bookmarksSize) - 1; i >= 0; i--) {
        int x = MIN((uint32_t)g_viewWidth, recording.viewSize) - (recording.viewSize - g_liveBookmarkPositions[i]);
        if (x < 0) {
            break;
        }
		visibleBookmarks[x] = 1;
    }

    return visibleBookmarks;
}

static void loadBlockElements() {
	auto numSamplesPerBlock = (unsigned)round(g_loadScale);

	uint32_t startTime = millis();

	if (g_loadedRowIndex == 0) {
		g_cacheRowIndexStart = 0;
		g_cacheRowIndexEnd = 0;
	}

	uint32_t n = g_rowIndexEnd - g_rowIndexStart;
	while (g_loadedRowIndex < n) {
		BlockElement *blockElementStart = g_blockElements + g_loadedRowIndex * g_dlogFile.parameters.numYAxes;

		auto rowIndex = (uint32_t)round((g_rowIndexStart + g_loadedRowIndex) * g_loadScale);

        uint8_t *rowData = g_rowDataStart + (rowIndex - g_cacheRowIndexStart) * g_dlogFile.numBytesPerRow;

		for (unsigned blockSampleIndex = 0; blockSampleIndex < numSamplesPerBlock; blockSampleIndex++) {
			if (rowIndex < g_cacheRowIndexStart || rowIndex >= g_cacheRowIndexEnd) {
				rowData = readMoreSamples(rowIndex);
				if (!rowData) {
					goto Exit;
				}
			}

            if (isValidSample(g_dlogFile, rowData)) {
				BlockElement *blockElement = blockElementStart;
				
				for (uint32_t columnIndex = 0; columnIndex < g_dlogFile.parameters.numYAxes; columnIndex++, blockElement++) {
					float value = getSample(g_dlogFile, rowData, columnIndex);
                    if (blockSampleIndex == 0) {
                        blockElement->min = blockElement->max = value;
                    } else if (value < blockElement->min) {
                        blockElement->min = value;
                    } else if (value > blockElement->max) {
                        blockElement->max = value;
                    }
                }
            }

			rowIndex++;
            rowData += g_dlogFile.numBytesPerRow;
		}

		g_loadedRowIndex++;
		g_refreshed = true;

		if (millis() - startTime > LOAD_BLOCK_ELEMENTS_MAX_MS) {
			break;
		}
	}

Exit:
	if (g_fileIsOpen) {
		g_file.close();
		g_fileIsOpen = false;
	}
}

static float getValue(uint32_t rowIndex, uint8_t columnIndex, float *max) {
	if (rowIndex >= g_rowIndexStart && rowIndex < g_rowIndexEnd) {
		BlockElement *blockElement = g_blockElements + (rowIndex - g_rowIndexStart) * g_dlogFile.parameters.numYAxes + columnIndex;

		if (g_dlogFile.parameters.yAxisScaleType == dlog_file::SCALE_LOGARITHMIC) {
			float logOffset = 1 - g_dlogFile.parameters.yAxes[columnIndex].range.min;
			*max = log10f(logOffset + blockElement->max);
			return log10f(logOffset + blockElement->min);
		}

		*max = blockElement->max;
		return blockElement->min;

	} else {
		*max = NAN;
		return NAN;
	}
}

float getDuration(Recording &recording) {
	return recording.numRows > 0 ? (recording.numRows - 1) * recording.parameters.xAxis.step : 0;
}

////////////////////////////////////////////////////////////////////////////////

void getRangeOfScreenData(Recording &recording, int dlogValueIndex, float &totalMin, float &totalMax) {
	if (g_cacheRecording == &recording && g_cacheDlogValueIndex == dlogValueIndex) {
		totalMin = g_cacheMin;
		totalMax = g_cacheMax;
		return;
	}

	totalMin = FLT_MAX;
	totalMax = -FLT_MAX;
	auto startPosition = getPosition(recording);
	for (auto position = startPosition; position < startPosition + g_viewWidth; position++) {
		float max;
		float min = recording.getValue(position, dlogValueIndex, &max);
		if (min < totalMin) {
			totalMin = min;
		}
		if (max > totalMax) {
			totalMax = max;
		}
	}

	g_cacheRecording = &recording;
	g_cacheDlogValueIndex = dlogValueIndex;
	g_cacheMin = totalMin;
	g_cacheMax = totalMax;
}

////////////////////////////////////////////////////////////////////////////////

void adjustXAxisOffset(Recording &recording) {
    auto duration = getDuration(recording);
    if (recording.xAxisOffset + g_viewWidth * recording.viewPeriod > duration) {
        recording.xAxisOffset = duration - g_viewWidth * recording.viewPeriod;
    }
    if (recording.xAxisOffset < 0) {
        recording.xAxisOffset = 0;
    }
    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_DLOG_LOAD_SAMPLES);
}

uint32_t getPosition(Recording& recording) {
    if (&recording == &dlog_record::g_activeRecording) {
        return recording.viewSize > (uint32_t)g_viewWidth ? recording.viewSize - g_viewWidth : 0;
    } else {
        auto position = recording.xAxisOffset / recording.viewPeriod;
        if (position < 0) {
            return 0;
        } else if (position > recording.viewSize - g_viewWidth) {
            return recording.viewSize - g_viewWidth;
        } else {
            return (uint32_t)round(position);
        }
    }
}

void changeXAxisOffset(Recording &recording, double xAxisOffset) {
    if (&g_dlogFile == &recording) {
        auto newXAxisOffset = xAxisOffset;
        if (newXAxisOffset != recording.xAxisOffset) {
            recording.xAxisOffset = newXAxisOffset;
            adjustXAxisOffset(recording);
        }
    } else {
        recording.xAxisOffset = xAxisOffset;
    }
}

void changeXAxisDiv(Recording &recording, double xAxisDiv) {
    if (recording.xAxisDiv != xAxisDiv) {
        recording.xAxisDiv = xAxisDiv;

        auto periodBefore = recording.viewPeriod;

        if (recording.xAxisDiv == recording.xAxisDivMin) {
            recording.viewPeriod = recording.parameters.xAxis.step;
            recording.viewSize = recording.numRows;
        } else {
            recording.viewPeriod = recording.parameters.xAxis.step * recording.xAxisDiv / recording.xAxisDivMin;
            recording.viewSize = (uint32_t)round(recording.numRows * recording.xAxisDivMin / recording.xAxisDiv);
        }

        recording.cursorOffset *= recording.viewPeriod / periodBefore;

        adjustXAxisOffset(recording);
    }
}

// The label of the column with more of its name at each level: 0 the item
// label, 1 the channel label before it (the slot label if the item label
// starts with the channel label, e.g. "DIN1" of the channel "DIN"), 2 the
// slot label before it.
static void getLabelAtLevel(const dlog_file::YAxis &yAxis, int level, char *text, int count) {
    const char *prefix = nullptr;
    if (level == 1 && yAxis.channelLabel[0] && strncicmp(yAxis.label, yAxis.channelLabel, (int)strlen(yAxis.channelLabel)) != 0) {
        prefix = yAxis.channelLabel;
    } else if (level >= 1 && yAxis.slotLabel[0]) {
        prefix = yAxis.slotLabel;
    }
    if (prefix) {
        snprintf(text, count, "%s %s", prefix, yAxis.label);
    } else {
        stringCopy(text, count, yAxis.label);
    }
}

// The label of the column: the first level of getLabelAtLevel that no other
// column has, e.g. "U", "Ch1 U" or "MIO168+ DIN1". A column without a label
// (SENSe:DLOG:TRACe) is "Y<column number>".
void getLabel(Recording& recording, int valueIndex, char *text, int count) {
    auto &yAxis = recording.parameters.yAxes[valueIndex];
    if (!yAxis.label[0]) {
        snprintf(text, count, "Y%d", valueIndex + 1);
        return;
    }

    for (int level = 0; level <= 2; level++) {
        getLabelAtLevel(yAxis, level, text, count);
        bool unique = true;
        for (int i = 0; i < recording.parameters.numYAxes && unique; i++) {
            if (i != valueIndex) {
                char other[64];
                getLabelAtLevel(recording.parameters.yAxes[i], level, other, sizeof(other));
                unique = strcicmp(other, text) != 0;
            }
        }
        if (unique) {
            return;
        }
    }
}

static int hexDigit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// "#RRGGBB" or "#RRGGBBAA" (the alpha is not used) at text
static bool parseColor(const char *text, uint8_t &r, uint8_t &g, uint8_t &b) {
    if (*text != '#') {
        return false;
    }
    uint8_t rgb[3];
    for (int i = 0; i < 3; i++) {
        int high = hexDigit(text[1 + 2 * i]);
        int low = high == -1 ? -1 : hexDigit(text[2 + 2 * i]);
        if (low == -1) {
            return false;
        }
        rgb[i] = (uint8_t)(high * 16 + low);
    }
    r = rgb[0];
    g = rgb[1];
    b = rgb[2];
    return true;
}

// The color of the theme in a color per theme ("Dark=#F8B440;Light=#A05C00"):
// the entry with the theme name, else the first entry.
static bool getThemeColor(const char *text, const char *themeName, uint8_t &r, uint8_t &g, uint8_t &b) {
    const char *first = nullptr;
    size_t nameLength = themeName ? strlen(themeName) : 0;
    for (const char *entry = text; *entry;) {
        const char *end = strchr(entry, ';');
        const char *equal = strchr(entry, '=');
        if (equal && (!end || equal < end)) {
            if (!first) {
                first = equal + 1;
            }
            if (nameLength > 0 && (size_t)(equal - entry) == nameLength && strncmp(entry, themeName, nameLength) == 0) {
                return parseColor(equal + 1, r, g, b);
            }
        }
        if (!end) {
            break;
        }
        entry = end + 1;
    }
    return first && parseColor(first, r, g, b);
}

bool getColor(Recording &recording, int valueIndex, bool channelColor, uint8_t &r, uint8_t &g, uint8_t &b) {
    if (valueIndex < 0 || valueIndex >= recording.parameters.numYAxes) {
        return false;
    }
    auto &yAxis = recording.parameters.yAxes[valueIndex];
    return getThemeColor(channelColor ? yAxis.channelColor : yAxis.color, getThemeName(gui::g_hooks.getSelectedThemeIndex()), r, g, b);
}

uint16_t getTraceColor(Recording &recording, int valueIndex) {
    uint8_t r, g, b;
    if (!getColor(recording, valueIndex, persist_conf::devConf.dlogViewChannelColors, r, g, b)) {
        return TRANSPARENT_COLOR_INDEX;
    }
    return gui::display::setRuntimeColor(valueIndex, r, g, b);
}

void initDlogValues(Recording &recording) {
    uint8_t yAxisIndex;

    int numBitValues = 0;
    for (yAxisIndex = 0; yAxisIndex < recording.parameters.numYAxes; yAxisIndex++) {
        if (recording.parameters.yAxes[yAxisIndex].dataType == dlog_file::DATA_TYPE_BIT) {
            numBitValues++;
        }
    }

    int bitValueIndex = 0;

    for (yAxisIndex = 0; yAxisIndex < recording.parameters.numYAxes; yAxisIndex++) {
        recording.dlogValues[yAxisIndex].isVisible = yAxisIndex < MAX_NUM_OF_Y_VALUES;

        float rangeMin = recording.parameters.yAxes[yAxisIndex].range.min;
        float rangeMax = recording.parameters.yAxes[yAxisIndex].range.max;

        if (recording.parameters.yAxes[yAxisIndex].dataType == dlog_file::DATA_TYPE_BIT) {
            float numDivisions = 1.0f * NUM_VERT_DIVISIONS / numBitValues;
            recording.dlogValues[yAxisIndex].div = 1.1f / numDivisions;
            recording.dlogValues[yAxisIndex].offset = recording.dlogValues[yAxisIndex].div * (NUM_VERT_DIVISIONS / 2 - (bitValueIndex++ + 1) * numDivisions);
        } else {
            if (recording.parameters.yAxisScaleType == dlog_file::SCALE_LOGARITHMIC) {
                float logOffset = 1 - rangeMin;
                rangeMin = 0;
                rangeMax = log10f(logOffset + rangeMax);
            }

            float div = (rangeMax - rangeMin) / NUM_VERT_DIVISIONS;
            recording.dlogValues[yAxisIndex].div = div;
            recording.dlogValues[yAxisIndex].offset = -rangeMin - div * NUM_VERT_DIVISIONS / 2;
        }
    }

    for (; yAxisIndex < MAX_NUM_OF_Y_AXES; yAxisIndex++) {
        recording.dlogValues[yAxisIndex].isVisible = false;
    }

    recording.selectedValueIndex = 0;
}

void calcColumnIndexes(Recording &recording) {
    uint32_t columnDataIndex = 0;
    uint32_t bitMask = 0;

    if (recording.parameters.dataContainsSampleValidityBit) {
        bitMask = 0x80;
    }

    for (int yAxisIndex = 0; yAxisIndex < recording.parameters.numYAxes; yAxisIndex++) {
        auto &yAxis = recording.parameters.yAxes[yAxisIndex];
        
        if (yAxis.dataType == dlog_file::DATA_TYPE_BIT) {
            if (bitMask == 0) {
                bitMask = 0x80;
            } else {
                bitMask >>= 1;
            }

            recording.columnDataIndexes[yAxisIndex] = columnDataIndex;
            recording.columnBitMask[yAxisIndex] = bitMask;

            if (bitMask == 1) {
                columnDataIndex += 1;
                bitMask = 0;
            }
        } else {
            if (bitMask != 0) {
                columnDataIndex += 1;
                bitMask = 0;
            }

            recording.columnDataIndexes[yAxisIndex] = columnDataIndex;

            if (yAxis.dataType == dlog_file::DATA_TYPE_INT16_BE) {
                columnDataIndex += 2;
            } else if (yAxis.dataType == dlog_file::DATA_TYPE_INT24_BE) {
                columnDataIndex += 3;
            } else if (yAxis.dataType == dlog_file::DATA_TYPE_FLOAT) {
                columnDataIndex += 4;
            } else {
                assert(false);
            }
        }
    }

    if (bitMask != 0) {
        columnDataIndex += 1;
    }

    recording.numBytesPerRow = columnDataIndex;
}

int getNumVisibleDlogValues(const Recording &recording) {
    int count = 0;
    for (int dlogValueIndex = 0; dlogValueIndex < MAX_NUM_OF_Y_AXES; dlogValueIndex++) {
        if (recording.dlogValues[dlogValueIndex].isVisible) {
            count++;
        }
    }
    return count;
}

int getDlogValueIndex(Recording &recording, int visibleDlogValueIndex) {
    int i = 0;
    for (int dlogValueIndex = 0; dlogValueIndex < MAX_NUM_OF_Y_AXES; dlogValueIndex++) {
        if (recording.dlogValues[dlogValueIndex].isVisible) {
            if (i == visibleDlogValueIndex) {
                return dlogValueIndex;
            }
            i++;
        }
    }
    return -1;
}

static bool compareWithPreviousDlogFile() {
    if (
        g_previousDlogFile.parameters.xAxis.range.min != g_dlogFile.parameters.xAxis.range.min ||
		g_previousDlogFile.parameters.xAxis.range.max != g_dlogFile.parameters.xAxis.range.max ||
        g_previousDlogFile.parameters.xAxis.scaleType != g_dlogFile.parameters.xAxis.scaleType ||
        fabs(g_previousDlogFile.parameters.xAxis.step - g_dlogFile.parameters.xAxis.step) > 0.05 * g_dlogFile.parameters.xAxis.step ||
        g_previousDlogFile.parameters.xAxis.unit != g_dlogFile.parameters.xAxis.unit
    ) {
        return false;
    }

    if (g_previousDlogFile.parameters.numYAxes != g_dlogFile.parameters.numYAxes) {
        return false;
    }

    for (int i = 0; i < g_previousDlogFile.parameters.numYAxes; i++) {
        if (
            g_previousDlogFile.parameters.yAxes[i].slot != g_dlogFile.parameters.yAxes[i].slot ||
            g_previousDlogFile.parameters.yAxes[i].channel != g_dlogFile.parameters.yAxes[i].channel ||
            strcmp(g_previousDlogFile.parameters.yAxes[i].label, g_dlogFile.parameters.yAxes[i].label) != 0 ||
            g_previousDlogFile.parameters.yAxes[i].dataType != g_dlogFile.parameters.yAxes[i].dataType ||
            g_previousDlogFile.parameters.yAxes[i].range.min != g_dlogFile.parameters.yAxes[i].range.min ||
			g_previousDlogFile.parameters.yAxes[i].range.max != g_dlogFile.parameters.yAxes[i].range.max ||
            g_previousDlogFile.parameters.yAxes[i].unit != g_dlogFile.parameters.yAxes[i].unit
        ) {
			return false;
        }
    }

    return true;
}

static void copyParamsFromPreviousDlogFile() {
	for (int dlogValueIndex = 0; dlogValueIndex < g_previousDlogFile.parameters.numYAxes; dlogValueIndex++) {
		DlogValueParams &previousDlogValueParams = g_previousDlogFile.dlogValues[dlogValueIndex];
        DlogValueParams &dlogValueParams = g_dlogFile.dlogValues[dlogValueIndex];

        dlogValueParams.isVisible = previousDlogValueParams.isVisible;
        dlogValueParams.div = previousDlogValueParams.div;
        dlogValueParams.offset = previousDlogValueParams.offset;
	}

    changeXAxisDiv(g_dlogFile, g_previousDlogFile.xAxisDiv);
    g_dlogFile.xAxisOffset = g_previousDlogFile.xAxisOffset;
    adjustXAxisOffset(g_dlogFile);
    g_dlogFile.cursorOffset = g_previousDlogFile.cursorOffset;
}

bool isMultipleValuesOverlayHeuristic(Recording &recording) {
    // return true if X axis is time
    if (recording.parameters.xAxis.unit == UNIT_SECOND) {
        return true;
    }

    // return true if Y axis values have different units
    for (auto yAxisIndex = 1; yAxisIndex < recording.parameters.numYAxes; yAxisIndex++) {
        if (recording.parameters.yAxes[yAxisIndex].unit != recording.parameters.yAxes[0].unit) {
            return true;
        }
    }

    return false;
}

static void getRange(Recording &recording, int dlogValueIndex, float &rangeMin, float &rangeMax) {
    rangeMin = recording.parameters.yAxes[dlogValueIndex].range.min;
    rangeMax = recording.parameters.yAxes[dlogValueIndex].range.max;

    if (recording.parameters.yAxisScaleType == dlog_file::SCALE_LOGARITHMIC) {
        float logOffset = 1 - rangeMin;
        rangeMin = 0;
        rangeMax = log10f(logOffset + rangeMax);
    }
}

void autoScale(Recording &recording) {
    auto numVisibleDlogValues = getNumVisibleDlogValues(recording);

    for (auto visibleDlogValueIndex = 0; visibleDlogValueIndex < numVisibleDlogValues; visibleDlogValueIndex++) {
        int dlogValueIndex = getDlogValueIndex(recording, visibleDlogValueIndex);
        DlogValueParams &dlogValueParams = recording.dlogValues[dlogValueIndex];

        float numDivisions = 1.0f * NUM_VERT_DIVISIONS / numVisibleDlogValues;

        float rangeMin;
        float rangeMax;
        getRange(recording, dlogValueIndex, rangeMin, rangeMax);

        if (recording.parameters.yAxes[dlogValueIndex].dataType == dlog_file::DATA_TYPE_BIT) {
            dlogValueParams.div = 1.1f / numDivisions;
            dlogValueParams.offset = dlogValueParams.div * (NUM_VERT_DIVISIONS / 2 - (visibleDlogValueIndex + 1) * numDivisions);
        } else {
            dlogValueParams.div = (rangeMax - rangeMin) / numDivisions;
            dlogValueParams.offset = -rangeMin + dlogValueParams.div * (NUM_VERT_DIVISIONS / 2 - (visibleDlogValueIndex + 1) * numDivisions);
        }
    }
}

void scaleToFit(Recording &recording) {
    auto numVisibleDlogValues = getNumVisibleDlogValues(recording);
    auto startPosition = getPosition(recording);

    float totalMin = FLT_MAX;
    float totalMax = -FLT_MAX;

    for (auto position = startPosition; position < startPosition + g_viewWidth; position++) {
        for (auto visibleDlogValueIndex = 0; visibleDlogValueIndex < numVisibleDlogValues; visibleDlogValueIndex++) {
            int dlogValueIndex = getDlogValueIndex(recording, visibleDlogValueIndex);

            float max;
            float min = recording.getValue(position, dlogValueIndex, &max);
            if (min < totalMin) {
                totalMin = min;
            }
            if (max > totalMax) {
                totalMax = max;
            }
        }
    }

	if (totalMin == totalMax) {
		int dlogValueIndex = getDlogValueIndex(recording, 0);

		totalMin = recording.parameters.yAxes[dlogValueIndex].range.min;
		totalMax = recording.parameters.yAxes[dlogValueIndex].range.max;
	}

    for (auto visibleDlogValueIndex = 0; visibleDlogValueIndex < numVisibleDlogValues; visibleDlogValueIndex++) {
        int dlogValueIndex = getDlogValueIndex(recording, visibleDlogValueIndex);
        DlogValueParams &dlogValueParams = recording.dlogValues[dlogValueIndex];
        float numDivisions = 1.0f * NUM_VERT_DIVISIONS;
        dlogValueParams.div = (totalMax - totalMin) / numDivisions;
        dlogValueParams.offset = -totalMin - dlogValueParams.div * NUM_VERT_DIVISIONS / 2;
    }
}

void setBookmarksScrollPosition(uint32_t scrollPosition) {
	auto &recording = getRecording();

	if (scrollPosition + BOOKMARKS_PER_PAGE > recording.parameters.bookmarksSize) {
		scrollPosition = recording.parameters.bookmarksSize - BOOKMARKS_PER_PAGE;
	}

    g_bookmarksScrollPosition = scrollPosition;
}

void loadBookmarks() {
	auto &recording = getRecording();

    auto scrollPosition = g_bookmarksScrollPosition;
	auto bookmarks = g_bookmarks == (Bookmark *)g_bookmarksDataStart ? (Bookmark *)(g_bookmarksDataStart + BOOKMARKS_DATA_SIZE / 2) : (Bookmark *)g_bookmarksDataStart;

	int n = MIN(recording.parameters.bookmarksSize - scrollPosition, BOOKMARKS_PER_PAGE);

	if (n <= 0) {
		return;
	}

    storage::File file;
    if (!file.open(g_filePath, storage::File::MODE_READ)) {
        // TODO report error
        return;
    }

    uint32_t bookmarksIndexOffset = recording.dataOffset + recording.parameters.dataSize * recording.numBytesPerRow;

    if (!file.seek(bookmarksIndexOffset + scrollPosition * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX)) {
        // TODO report error
    	file.close();
    	return;
    }

    uint8_t buffer[(BOOKMARKS_PER_PAGE + 1) * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX];
    if (file.read(buffer, (n + 1) * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX) != (n + 1) * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX) {
        // TODO report error
    	file.close();
    	return;
    }

    auto text = (char *)(bookmarks + BOOKMARKS_PER_PAGE);

	uint32_t bookmarksTextOffset = bookmarksIndexOffset + (recording.parameters.bookmarksSize + 1) * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX;
	
	uint8_t textLen[BOOKMARKS_PER_PAGE];
	uint32_t previous_textOffset = 0;
    for (int i = 0; i <= n; i++) {
		uint32_t textOffset = ((uint32_t *)(buffer + i * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX))[1];
		if (i == 0) {
			bookmarksTextOffset += textOffset;
		} else {
			textLen[i - 1] = textOffset - previous_textOffset;
			text += textLen[i - 1] + 1;
		}

		if (i < n) {
			bookmarks[i].position = ((uint32_t *)(buffer + i * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX))[0];
			bookmarks[i].text = text;
		}

		previous_textOffset = textOffset;
	}

    if (!file.seek(bookmarksTextOffset)) {
        // TODO report error
    	file.close();
    	return;
    }

    text = (char *)(bookmarks + BOOKMARKS_PER_PAGE);

    for (int i = 0; i < n; i++) {
        if (file.read(text, textLen[i]) != textLen[i]) {
            // TODO report error
        	file.close();
        	return;
        }
		text[textLen[i]] = 0;
        text += textLen[i] + 1;
    }

    g_loadedBookmarksScrollPosition = scrollPosition;
	g_bookmarks = bookmarks;

    file.close();
}

static void loadVisibleBookmarks(uint32_t positionStart, uint32_t positionEnd) {
	auto &recording = getRecording();

    storage::File file;
    if (!file.open(g_filePath, storage::File::MODE_READ)) {
        // TODO report error
        return;
    }

    uint32_t bookmarksIndexOffset = recording.dataOffset + recording.parameters.dataSize * recording.numBytesPerRow;

    if (!file.seek(bookmarksIndexOffset)) {
        // TODO report error
    	file.close();
    	return;
    }

	uint32_t a = 0;
	uint32_t b = recording.parameters.bookmarksSize - 1;
	while (a < b) {
		uint32_t c = (a + b) / 2;

		if (!file.seek(bookmarksIndexOffset + c * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX)) {
			// TODO report error
			file.close();
			return;
		}

		uint32_t position;
		if (file.read(&position, sizeof(uint32_t)) != sizeof(uint32_t)) {
			// TODO report error
			file.close();
			return;
		}

		if (position < positionStart) {
			if (a == c) {
				break;
			}
			a = c;
		} else {
			if (b == c) {
				break;
			}
			b = c;
		}
	}

	uint8_t *visibleBookmarks = g_visibleBookmarks == g_visibleBookmarksBuffer ? g_visibleBookmarksBuffer + MAX_VIEW_WIDTH : g_visibleBookmarksBuffer;
    uint32_t *visibleBookmarkIndexes = g_visibleBookmarkIndexes == g_visibleBookmarkIndexesBuffer ? g_visibleBookmarkIndexesBuffer + MAX_VIEW_WIDTH : g_visibleBookmarkIndexesBuffer;

	for (int i = 0; i < g_viewWidth; i++) {
		visibleBookmarks[i] = 0;
        visibleBookmarkIndexes[i] = 0;
	}

	for (; a < recording.parameters.bookmarksSize; a++) {
		if (!file.seek(bookmarksIndexOffset + a * dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX)) {
			// TODO report error
			file.close();
			return;
		}
		uint32_t position;
		if (file.read(&position, sizeof(uint32_t)) != sizeof(uint32_t)) {
			// TODO report error
			file.close();
			return;
		}
		
		if (position >= positionEnd) {
			break;
		}

		auto i = (int)roundf((position - positionStart) * recording.parameters.xAxis.step / recording.viewPeriod);

        if (i >= 0 && i < MAX_VIEW_WIDTH) {
			visibleBookmarks[i] = 1;
            visibleBookmarkIndexes[i] = a;
        }
	}

	g_visibleBookmarks = visibleBookmarks;
    g_visibleBookmarkIndexes = visibleBookmarkIndexes;

    file.close();
}

void findNearestBookmark() {
    auto &recording = getRecording();
    auto i = (int)round(recording.cursorOffset / g_dlogFile.viewPeriod);
    if (i < 0) i = 0;
    if (i >= MAX_VIEW_WIDTH) i = MAX_VIEW_WIDTH - 1;
	if (g_visibleBookmarks) {
		uint32_t bookmarkIndex = 0;
		bool found = false;
		for (int j = i, k = i; j < MAX_VIEW_WIDTH || k >= 0; j++, k--) {
			if (j < MAX_VIEW_WIDTH && g_visibleBookmarks[j]) {
				bookmarkIndex = g_visibleBookmarkIndexes[j];
				found = true;
				break;
			}
			if (k >= 0 && g_visibleBookmarks[k]) {
				bookmarkIndex = g_visibleBookmarkIndexes[k];
				found = true;
				break;
			}
		}
		if (found) {
			if (bookmarkIndex < g_bookmarksScrollPosition || bookmarkIndex >= g_bookmarksScrollPosition + BOOKMARKS_PER_PAGE) {
				// the bookmark in the middle of the page
				uint32_t bookmarksSize = recording.parameters.bookmarksSize;
				uint32_t maxScrollPosition = bookmarksSize > BOOKMARKS_PER_PAGE ? bookmarksSize - BOOKMARKS_PER_PAGE : 0;
				g_bookmarksScrollPosition = bookmarkIndex > BOOKMARKS_PER_PAGE / 2 ? bookmarkIndex - BOOKMARKS_PER_PAGE / 2 : 0;
				if (g_bookmarksScrollPosition > maxScrollPosition) {
					g_bookmarksScrollPosition = maxScrollPosition;
				}
			}
			g_selectedBookmarkIndex = bookmarkIndex;
		}
	}
}

bool openFile(const char *filePath, int *err) {
    g_state = STATE_LOADING;
    g_loadingStartTickCount = millis();

	if (filePath) {
		stringCopy(g_filePath, sizeof(g_filePath), filePath);
	}

    if (!isBackgroundThread()) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_DLOG_SHOW_FILE);
        return true;
    }

	g_previousDlogFile = g_dlogFile;

	memset(&g_dlogFile, 0, sizeof(Recording));

	g_selectedBookmarkIndex = -1;
	g_bookmarksScrollPosition = 0;
	g_visibleBookmarks = 0;

    storage::File file;
    if (file.open(g_filePath, storage::File::MODE_READ)) {
        // the header and the meta fields, the view buffer is free until the
        // rows are loaded
        uint8_t *buffer = g_viewBuffer;
        dlog_file::Reader reader(buffer);
        bool result = file.read(buffer, dlog_file::HEADER_SIZE) == dlog_file::HEADER_SIZE &&
            reader.readHeader() &&
            reader.getDataOffset() <= VIEW_BUFFER_SIZE;
        if (result) {
            uint32_t metaFieldsSize = reader.getDataOffset() - dlog_file::HEADER_SIZE;
            result = file.read(buffer + dlog_file::HEADER_SIZE, metaFieldsSize) == metaFieldsSize &&
                reader.readMetaFields(g_dlogFile.parameters);
        }

        if (result) {
            g_dlogFile.dataOffset = reader.getDataOffset();

            initDlogValues(g_dlogFile);
            calcColumnIndexes(g_dlogFile);

            g_dlogFile.numRows = g_dlogFile.parameters.dataSize ?
                g_dlogFile.parameters.dataSize :
                ((uint32_t)file.size() - g_dlogFile.dataOffset) / g_dlogFile.numBytesPerRow;

            g_dlogFile.xAxisDivMin = g_viewWidth * g_dlogFile.parameters.period / g_numHorzDivisions;
            g_dlogFile.xAxisDivMax = MAX(g_dlogFile.numRows, (uint32_t)g_viewWidth) * g_dlogFile.parameters.period / g_numHorzDivisions;

            g_dlogFile.viewPeriod = g_dlogFile.parameters.period;
            g_dlogFile.viewSize = g_dlogFile.numRows;

            g_dlogFile.xAxisOffset = 0.0;
            g_dlogFile.xAxisDiv = g_dlogFile.xAxisDivMin;

            g_dlogFile.cursorOffset = g_viewWidth * g_dlogFile.viewPeriod / 2;

            g_dlogFile.getValue = getValue;
            g_isLoading = false;

            if (compareWithPreviousDlogFile()) {
                copyParamsFromPreviousDlogFile();
            } else if (isMultipleValuesOverlayHeuristic(g_dlogFile)) {
                autoScale(g_dlogFile);
            }

            g_state = STATE_READY;
        } else if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
    } else {
        if (err) {
            *err = SCPI_ERROR_FILE_NOT_FOUND;
        }
    }

    file.close();

    if (g_state == STATE_READY) {
		g_rowIndexStart = 0;
		g_rowIndexEnd = 0;
		g_loadScale = 1.0;

        loadBookmarks();
    } else {
        g_state = STATE_ERROR;
    }

    return g_state != STATE_ERROR;
}

Recording &getRecording() {
    return g_showLatest && g_wasExecuting ? dlog_record::g_activeRecording : g_dlogFile;
}

// Sends the file to the client connected to the SCPI port over Ethernet
// (MMEMory:UPLoad).
void uploadFile() {
    if (!isBackgroundThread()) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_DLOG_UPLOAD_FILE);
        return;
    }

    scpi_t *context = ethernet::getUploadContext();
    if (context) {
        int err;
        file_transfer::upload(g_filePath, context, &err);
    }
}

uint16_t getLegendLabelColor(const gui::WidgetCursor &widgetCursor) {
    auto &recording = getRecording();
    int dlogValueIndex =
        !isMultipleValuesOverlayHeuristic(recording) ||
        persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK
        ? recording.selectedValueIndex : getDlogValueIndex(recording, widgetCursor.cursor);
    const gui::Style *style = gui::ytDataGetStyle(widgetCursor, gui::DATA_ID_RECORDING, dlogValueIndex);
    return gui::ytDataGetColor(widgetCursor, gui::DATA_ID_RECORDING, dlogValueIndex, style);
}

} // namespace dlog_view

} // namespace eez
