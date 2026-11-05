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

// The GUI of the "dlog_view" page: the data and action handlers. The file
// reader and the view model are in dlog_view.cpp.

#include <eez/conf-internal.h>

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <bb3/dlog/dlog_view_internal.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/animations.h>
#include <bb3/gui/edit_mode.h>

#include <eez/gui/gui.h>
#include <eez/gui/widgets/containers/container.h>

#include <bb3/gui/document.h>

namespace eez {

namespace dlog_view {

static enum Tab {
    TAB_Y_VALUES,
	TAB_BOOKMARKS,
	TAB_OPTIONS
} g_selectedTab = TAB_Y_VALUES;

static const uint32_t Y_VALUES_PER_PAGE = 5;
static uint32_t g_yValuesScrollPosition = 0;

static Overlay g_multipleValuesOverlay;
static Overlay g_singleValueOverlay;

static Unit getXAxisUnit(Recording& recording) {
    return recording.parameters.xAxis.scaleType == dlog_file::SCALE_LINEAR ? recording.parameters.xAxis.unit : UNIT_UNKNOWN;
}

static Unit getYAxisUnit(Recording& recording, int dlogValueIndex) {
    return recording.parameters.yAxisScaleType == dlog_file::SCALE_LINEAR ? recording.parameters.yAxes[dlogValueIndex].unit : UNIT_UNKNOWN;
}

static uint32_t getCursorPosition(Recording &recording) {
    int32_t cursorPosition = (int32_t)round(recording.cursorOffset / recording.viewPeriod);
    if (cursorPosition < 0) {
        return 0;
    }
    if (cursorPosition > g_viewWidth - 1) {
        return g_viewWidth - 1;
    }
    return (uint32_t)cursorPosition;
}

static int getSelectedDlogValueIndex(Recording &recording, Cursor cursor) {
    return (
        cursor == -1 ||
        !dlog_view::isMultipleValuesOverlayHeuristic(recording) ||
        persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK
    ) ? recording.selectedValueIndex : dlog_view::getDlogValueIndex(recording, cursor);
}

static float roundValueOnXAxis(Recording &recording, float value) {
    return roundPrec(value, recording.parameters.xAxis.step);
}

static float roundValueOnYAxis(float value) {
	float prec;
	if (fabs(value) < 1E-5f) {
		prec = 1E-5f;
	} else {
		prec = powf(10.0f, floorf(log10f(fabs(value)))) / 1000.0f;
	}
    return roundPrec(value, prec);
}

} // namespace dlog_view

namespace gui {

using namespace dlog_record;
using namespace dlog_view;

void data_dlog_view_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = dlog_view::getState();
    }
}

void data_recording_ready(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isExecuting() || getLatestFilePath() ? 1 : 0;
    }
}

void action_show_dlog_view() {
    g_numHorzDivisions = g_viewWidth / WIDTH_PER_DIVISION;
    dlog_view::g_showLatest = true;
    if (!dlog_record::isExecuting()) {
        dlog_view::openFile(dlog_record::getLatestFilePath());
    }
    showPage(PAGE_ID_DLOG_VIEW);
}

void data_dlog_view_is_drawer_open(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = persist_conf::devConf.dlogViewDrawerIsOpen ? 1 : 0;
	}
}

static bool isMultipleValuesOverlay(Recording &recording) {
	return persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_FLOAT && dlog_view::isMultipleValuesOverlayHeuristic(recording);
}

static bool isSingleValueOverlay(Recording &recording) {
	return persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_FLOAT && !dlog_view::isMultipleValuesOverlayHeuristic(recording);
}

static const int DOCKED_LEGEND_HEIGHT = MAX_VIEW_HEIGHT - VIEW_HEIGHT_WITH_DOCKED_LEGEND;
static const int RIGHT_DRAWER_WIDTH = VIEW_PAGE_WIDTH - VIEW_WIDTH_WITH_DRAWER;

static const Rect g_dockedLegend = { 0, 0, MAX_VIEW_WIDTH, DOCKED_LEGEND_HEIGHT };
static const Rect g_chartWithDockedLegend = { 0, DOCKED_LEGEND_HEIGHT, MAX_VIEW_WIDTH, VIEW_HEIGHT_WITH_DOCKED_LEGEND };
static const Rect g_chartWithoutDockedLegend = { 0, 0, VIEW_WIDTH_WITH_DRAWER, MAX_VIEW_HEIGHT };
static const Rect g_rightDrawerOpened = { VIEW_WIDTH_WITH_DRAWER, 0, RIGHT_DRAWER_WIDTH, VIEW_PAGE_HEIGHT };
static const Rect g_rightDrawerClosed = { VIEW_PAGE_WIDTH, 0, RIGHT_DRAWER_WIDTH, VIEW_PAGE_HEIGHT };
static Rect g_overlayRect;

// the rect of the legend overlay shown now
static void setOverlayRect(Recording &recording) {
	const Overlay &overlay = isMultipleValuesOverlay(recording) ? g_multipleValuesOverlay : g_singleValueOverlay;
	g_overlayRect.x = overlay.x;
	g_overlayRect.y = overlay.y;
	g_overlayRect.w = overlay.width;
	g_overlayRect.h = overlay.height;
}

static void animateRightDrawerOpen() {
	int i = 0;

    auto &recording = dlog_view::getRecording();

	if (persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN) {
	} else if (persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK) {
		g_animRects[i++] = { BUFFER_SOLID_COLOR, g_workingAreaRect, g_workingAreaRect, 0, OPACITY_SOLID, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_OLD, g_dockedLegend, g_dockedLegend, 0, OPACITY_FADE_OUT, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_OLD, g_chartWithDockedLegend, g_chartWithDockedLegend, 0, OPACITY_FADE_OUT, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_NEW, g_chartWithoutDockedLegend, g_chartWithoutDockedLegend, 0, OPACITY_FADE_IN, POSITION_TOP_LEFT };
	} else if (isMultipleValuesOverlay(recording) || isSingleValueOverlay(recording)) {
		setOverlayRect(recording);
		g_animRects[i++] = { BUFFER_NEW, g_overlayRect, g_overlayRect, 0, OPACITY_SOLID, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_OLD, g_overlayRect, g_overlayRect, 0, OPACITY_FADE_OUT, POSITION_TOP_LEFT };
	}

	g_animRects[i++] = { BUFFER_NEW, g_rightDrawerClosed, g_rightDrawerOpened, 0, OPACITY_SOLID, POSITION_TOP_LEFT };

	animateRects(&g_deviceAppContext, BUFFER_OLD, i);
	g_animationState.easingRects = remapOutCubic;
	g_animationState.easingOpacity = remapCubic;
}

static void animateRightDrawerClose() {
	int i = 0;

	auto &recording = dlog_view::getRecording();

	if (persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN) {
	} else if (persist_conf::devConf.dlogViewLegendViewOption == persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK) {
		g_animRects[i++] = { BUFFER_SOLID_COLOR, g_workingAreaRect, g_workingAreaRect, 0, OPACITY_SOLID, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_OLD, g_chartWithoutDockedLegend, g_chartWithoutDockedLegend, 0, OPACITY_FADE_OUT, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_NEW, g_dockedLegend, g_dockedLegend, 0, OPACITY_FADE_IN, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_NEW, g_chartWithDockedLegend, g_chartWithDockedLegend, 0, OPACITY_FADE_IN, POSITION_TOP_LEFT };
	} else if (isMultipleValuesOverlay(recording) || isSingleValueOverlay(recording)) {
		setOverlayRect(recording);
		g_animRects[i++] = { BUFFER_OLD, g_overlayRect, g_overlayRect, 0, OPACITY_SOLID, POSITION_TOP_LEFT };
		g_animRects[i++] = { BUFFER_NEW, g_overlayRect, g_overlayRect, 0, OPACITY_FADE_IN, POSITION_TOP_LEFT };
	}
	g_animRects[i++] = { BUFFER_OLD, g_rightDrawerOpened, g_rightDrawerClosed, 0, OPACITY_SOLID, POSITION_TOP_LEFT };

	animateRects(&g_deviceAppContext, BUFFER_NEW, i);
	g_animationState.easingRects = remapCubic;
	g_animationState.easingOpacity = remapOutCubic;
}

void action_dlog_view_toggle_drawer() {
	if (persist_conf::devConf.dlogViewDrawerIsOpen) {
		persist_conf::setDlogViewDrawerIsOpen(false);
		animateRightDrawerClose();
	} else {
		persist_conf::setDlogViewDrawerIsOpen(true);
		animateRightDrawerOpen();
	}
}

EnumItem g_enumDefinition_DLOG_VIEW_LEGEND_VIEW_OPTION[] = {
    { persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN, "Hidden" },
    { persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_FLOAT, "Float" },
    { persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK, "Dock" },
    { 0, 0 }
};

static void onSelectDlogViewLegendViewOption(uint16_t value) {
    popPage();
    persist_conf::setDlogViewLegendViewOption((persist_conf::DlogViewLegendViewOption)value);
}

void action_dlog_view_select_legend_view_option() {
	pushSelectFromEnumPage(ENUM_DEFINITION_DLOG_VIEW_LEGEND_VIEW_OPTION, persist_conf::devConf.dlogViewLegendViewOption, nullptr, onSelectDlogViewLegendViewOption);
}

void action_dlog_view_toggle_labels() {
    persist_conf::setDlogViewShowLabels(!persist_conf::devConf.dlogViewShowLabels);
}

void action_dlog_view_toggle_channel_colors() {
    persist_conf::setDlogViewChannelColors(!persist_conf::devConf.dlogViewChannelColors);
}

void action_dlog_view_select_visible_value() {
    dlog_view::Recording &recording = dlog_view::getRecording();
    for (int i = 0; i < recording.parameters.numYAxes; i++) {
        int valueIndex = (recording.selectedValueIndex + 1 + i) % recording.parameters.numYAxes;
        if (recording.dlogValues[valueIndex].isVisible) {
            recording.selectedValueIndex = valueIndex;
            return;
        }
    }
}

void action_dlog_auto_scale() {
    dlog_view::autoScale(dlog_view::getRecording());
}

void action_dlog_scale_to_fit() {
    dlog_view::scaleToFit(dlog_view::getRecording());
}

void action_dlog_upload() {
    dlog_view::uploadFile();
}

void data_recording(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto &recording = dlog_view::getRecording();

    if (operation == DATA_OPERATION_YT_DATA_GET_REFRESH_COUNTER) {
        value = Value(g_refreshCounter, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_GET_VALUE_FUNC) {
        value = recording.getValue;
    } else if (operation == DATA_OPERATION_YT_DATA_VALUE_IS_VISIBLE) {
        value = Value(recording.dlogValues[value.getUInt8()].isVisible);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SHOW_LABELS) {
        value = persist_conf::devConf.dlogViewShowLabels ? 1 : 0;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SELECTED_VALUE_INDEX) {
        value = persist_conf::devConf.dlogViewLegendViewOption != persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN ? recording.selectedValueIndex : -1;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_LABEL) {
        YtDataGetLabelParams *params = (YtDataGetLabelParams *)value.getVoidPointer();
        dlog_view::getLabel(dlog_view::getRecording(), params->valueIndex, params->text, params->count);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(recording.viewSize, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(dlog_view::getPosition(recording), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
        int32_t newPosition = value.getUInt32();
        if (newPosition < 0) {
            newPosition = 0;
        } else {
            if (newPosition + (uint32_t)g_viewWidth > recording.viewSize) {
                newPosition = recording.viewSize - g_viewWidth;
            }
        }
        dlog_view::changeXAxisOffset(recording, newPosition * recording.viewPeriod);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = Value(g_viewWidth, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_STYLE) {
        // the styles of the traces when several values overlay
        static const uint16_t YT_GRAPH_STYLES[] = {
            STYLE_ID_YT_GRAPH_Y1,
            STYLE_ID_YT_GRAPH_Y2,
            STYLE_ID_YT_GRAPH_Y3,
            STYLE_ID_YT_GRAPH_Y4
        };
        static const uint8_t NUM_YT_GRAPH_STYLES = sizeof(YT_GRAPH_STYLES) / sizeof(YT_GRAPH_STYLES[0]);

        uint8_t dlogValueIndex = value.getUInt8();
        if (dlog_view::isMultipleValuesOverlayHeuristic(recording)) {
            value = Value(YT_GRAPH_STYLES[dlogValueIndex % NUM_YT_GRAPH_STYLES], VALUE_TYPE_UINT16);
        } else {
            if (
                persist_conf::devConf.dlogViewLegendViewOption != persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN &&
                dlogValueIndex == recording.selectedValueIndex
            ) {
                value = Value(STYLE_ID_YT_GRAPH_Y1, VALUE_TYPE_UINT16);
            } else {
                value = Value(STYLE_ID_YT_GRAPH_Y5, VALUE_TYPE_UINT16);
            }
        }
    } else if (operation == DATA_OPERATION_YT_DATA_GET_COLOR) {
        // the color of the column instead of the color of the style, but not
        // for the dimmed traces (the values that are not selected, when they
        // don't overlay)
        uint8_t dlogValueIndex = value.getUInt8();
        bool dimmed = !dlog_view::isMultipleValuesOverlayHeuristic(recording) &&
            !(persist_conf::devConf.dlogViewLegendViewOption != persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN &&
              dlogValueIndex == recording.selectedValueIndex);
        uint16_t color = dimmed ? TRANSPARENT_COLOR_INDEX : dlog_view::getTraceColor(recording, dlogValueIndex);
        if (color != TRANSPARENT_COLOR_INDEX) {
            value = Value(color, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_YT_DATA_GET_HORZ_DIVISIONS) {
        value = dlog_view::g_numHorzDivisions;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_VERT_DIVISIONS) {
        value = dlog_view::NUM_VERT_DIVISIONS;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_DIV) {
        value = Value((float)recording.dlogValues[value.getUInt8()].div, recording.parameters.yAxes[value.getUInt8()].unit);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_OFFSET) {
        value = Value((float)recording.dlogValues[value.getUInt8()].offset, recording.parameters.yAxes[value.getUInt8()].unit);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_GRAPH_UPDATE_METHOD) {
        value = YT_GRAPH_UPDATE_METHOD_STATIC;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PERIOD) {
        value = Value((float)recording.viewPeriod, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_BOOKMARKS) {
        value = Value(&getRecording() == &g_dlogFile ? g_visibleBookmarks : getLiveVisibleBookmarks(), VALUE_TYPE_POINTER);
	} else if (operation == DATA_OPERATION_YT_DATA_IS_CURSOR_VISIBLE) {
        value = &recording != &dlog_record::g_activeRecording;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_CURSOR_OFFSET) {
        value = Value(getCursorPosition(recording), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_TOUCH_DRAG) {
		enum DragObject {
            DRAG_NONE,
			DRAG_CURSOR,
			DRAG_VALUE
		};

        static struct {
			DragObject dragObject;
			float valueAtTouchDown;
			int positionAtTouchDown;
    	} g_dragState;

        TouchDrag *touchDrag = (TouchDrag *)value.getVoidPointer();

		dlog_view::DlogValueParams *dlogValueParams = recording.dlogValues + getSelectedDlogValueIndex(recording, g_focusCursor.cursor);

		WidgetCursor focusWidgetCursor = g_focusCursor;

		if (touchDrag->type == EVENT_TYPE_TOUCH_DOWN) {
			auto cursorPosition = getCursorPosition(recording);
			if (cursorPosition < CURSOR_DRAG_REGION_WIDTH / 2) {
				cursorPosition = CURSOR_DRAG_REGION_WIDTH / 2;
			} else if (cursorPosition >= (uint32_t)g_viewWidth - CURSOR_DRAG_REGION_WIDTH / 2) {
				cursorPosition = g_viewWidth - CURSOR_DRAG_REGION_WIDTH / 2;
			}
			g_dragState.positionAtTouchDown = cursorPosition - touchDrag->x;
			bool dragCursor = (abs((long)g_dragState.positionAtTouchDown) < CURSOR_DRAG_REGION_WIDTH / 2) && (touchDrag->y > (touchDrag->widgetCursor.widget->height - CURSOR_DRAG_REGION_HEIGHT));
			if (dragCursor) {
				g_dragState.dragObject = DRAG_CURSOR;
				g_hooks.setFocusCursor(WidgetCursor(), DATA_ID_RECORDING);
			} else {
				if (g_focusDataId == DATA_ID_DLOG_VISIBLE_VALUE_OFFSET || g_focusDataId == DATA_ID_DLOG_Y_VALUE_OFFSET || g_focusDataId == DATA_ID_DLOG_VISIBLE_VALUE_DIV || g_focusDataId == DATA_ID_DLOG_Y_VALUE_DIV) {
                    if (dlogValueParams && dlogValueParams->isVisible) {
					    g_dragState.dragObject = DRAG_VALUE;
					    g_dragState.valueAtTouchDown = get(focusWidgetCursor, g_focusDataId).getFloat();
					    g_dragState.positionAtTouchDown = touchDrag->y;
                    } else {
                        g_dragState.dragObject = DRAG_NONE;
                    }
				} else {
					if (g_focusDataId != DATA_ID_DLOG_X_AXIS_DIV) {
						g_hooks.setFocusCursor(WidgetCursor(), DATA_ID_DLOG_X_AXIS_OFFSET);
					}

					g_dragState.dragObject = DRAG_VALUE;
					g_dragState.valueAtTouchDown = get(focusWidgetCursor, g_focusDataId).getFloat();
					g_dragState.positionAtTouchDown = touchDrag->x;
				}
			}
		} else {
			if (g_dragState.dragObject == DRAG_CURSOR) {
				recording.cursorOffset = MIN(dlog_view::g_viewWidth - 1, MAX(touchDrag->x + g_dragState.positionAtTouchDown, 0)) * recording.viewPeriod;
				findNearestBookmark();
			} else if (g_dragState.dragObject == DRAG_VALUE) {
				float scale;
				float value;
				Unit unit;
				if (g_focusDataId == DATA_ID_DLOG_VISIBLE_VALUE_OFFSET || g_focusDataId == DATA_ID_DLOG_Y_VALUE_OFFSET) {
					value = g_dragState.valueAtTouchDown + dlogValueParams->div * (g_dragState.positionAtTouchDown - touchDrag->y) * dlog_view::NUM_VERT_DIVISIONS / dlog_view::g_viewHeight;
					unit = getYAxisUnit(recording, g_focusCursor.cursor);
				} else if (g_focusDataId == DATA_ID_DLOG_VISIBLE_VALUE_DIV || g_focusDataId == DATA_ID_DLOG_Y_VALUE_DIV) {
					if (dlog_view::g_viewHeight - touchDrag->y <= 0) {
						return;
					}
					scale = 1.0f * (dlog_view::g_viewHeight - g_dragState.positionAtTouchDown) / (dlog_view::g_viewHeight - touchDrag->y);
					value = g_dragState.valueAtTouchDown * scale;
					unit = getYAxisUnit(recording, g_focusCursor.cursor);
				} else if (g_focusDataId == DATA_ID_DLOG_X_AXIS_DIV) {
					if (dlog_view::g_viewWidth - touchDrag->x <= 0) {
						return;
					}
					scale = 1.0f * (dlog_view::g_viewWidth - touchDrag->x) / (dlog_view::g_viewWidth - g_dragState.positionAtTouchDown);
					value = g_dragState.valueAtTouchDown * scale;
					unit = getXAxisUnit(recording);
				} else {
					// g_focusDataId == DATA_ID_DLOG_X_AXIS_OFFSET
					value = g_dragState.valueAtTouchDown + recording.xAxisDiv * (g_dragState.positionAtTouchDown - touchDrag->x) * dlog_view::g_numHorzDivisions / dlog_view::g_viewWidth;
					unit = getXAxisUnit(recording);
				}
				float min = getMin(focusWidgetCursor, g_focusDataId).getFloat();
				float max = getMax(focusWidgetCursor, g_focusDataId).getFloat();
				float value1 = clamp(value, min, max);
				set(focusWidgetCursor, g_focusDataId, Value(value1, unit));
			}
		}
    } else if (operation == DATA_OPERATION_YT_DATA_GET_CURSOR_X_VALUE) {
        float xValue = dlog_view::getPosition(recording) * recording.viewPeriod + recording.cursorOffset;
        if (recording.parameters.xAxis.scaleType == dlog_file::SCALE_LOGARITHMIC) {
            xValue = powf(10, recording.parameters.xAxis.range.min + xValue);
        }
        value = Value(roundValueOnXAxis(recording, xValue), recording.parameters.xAxis.unit);
    } else if (operation == DATA_OPERATION_GET) {
        value = Value((float)(dlog_view::getPosition(recording) * recording.viewPeriod + recording.cursorOffset), dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(0.0f, dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(recording.parameters.xAxis.range.max - recording.parameters.xAxis.range.min, dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_GET_DEF) {
        value = Value((recording.parameters.xAxis.range.max - recording.parameters.xAxis.range.min) / 2, dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_SET) {
        float cursorPosition = value.getFloat() / recording.viewPeriod - dlog_view::getPosition(recording);
        if (cursorPosition < 0.0f) {
            dlog_view::changeXAxisOffset(recording, recording.xAxisOffset + cursorPosition * recording.viewPeriod);
            recording.cursorOffset = 0;
        } else if (cursorPosition > dlog_view::g_viewWidth - 1) {
            dlog_view::changeXAxisOffset(recording, recording.xAxisOffset + (cursorPosition - (dlog_view::g_viewWidth - 1)) * recording.viewPeriod);
            recording.cursorOffset = (dlog_view::g_viewWidth - 1) * recording.viewPeriod;
        } else {
            recording.cursorOffset = cursorPosition * recording.viewPeriod;
        }
		findNearestBookmark();
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        static const int COUNT = 4;

        static float values[COUNT];

        values[0] = recording.parameters.xAxis.step;
        values[1] = recording.parameters.xAxis.step * 10;
        values[2] = recording.parameters.xAxis.step * 100;
        values[3] = recording.parameters.xAxis.step * 1000;

        StepValues *stepValues = getStepValues(value);

        stepValues->values = values;
        stepValues->count = COUNT;
        stepValues->unit = dlog_view::getXAxisUnit(recording);

        stepValues->encoderSettings.accelerationEnabled = true;
        stepValues->encoderSettings.range = 100.0f * values[0];
        stepValues->encoderSettings.step = values[0];

        stepValues->encoderSettings.mode = edit_mode_step::g_recordingEncoderMode;

        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
		edit_mode_step::g_recordingEncoderMode = (EncoderMode)value.getInt();
    }
}

static const int NUM_VISIBLE_DLOG_VALUES_IN_OVERLAY = 4;

void data_dlog_multiple_values_overlay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    static const int NUM_WIDGETS = 2;

    static const int LABELS_CONTAINER_WIDGET = 0;
    static const int DLOG_VALUES_LIST_WIDGET = 1;

    static WidgetOverride widgetOverrides[NUM_WIDGETS];
    Overlay &overlay = g_multipleValuesOverlay;

    if (operation == DATA_OPERATION_GET_OVERLAY_DATA) {
        value = Value(&overlay, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_UPDATE_OVERLAY_DATA) {
        auto &recording = dlog_view::getRecording();
        
        int state = 0;
        int numVisibleDlogValues = MIN(dlog_view::getNumVisibleDlogValues(recording), NUM_VISIBLE_DLOG_VALUES_IN_OVERLAY);
        
        if (!persist_conf::devConf.dlogViewDrawerIsOpen && isMultipleValuesOverlay(recording)) {
            state = numVisibleDlogValues;
        }

        if (overlay.state != state) {
            overlay.state = state;

            if (state != 0) {
                overlay.widgetOverrides = widgetOverrides;

                WidgetCursor &widgetCursor = *(WidgetCursor *)value.getVoidPointer();

                auto containerWidget = (ContainerWidget *)(widgetCursor.widget);

                Widget *labelsContainerWidget = containerWidget->widgets[LABELS_CONTAINER_WIDGET];
                Widget *dlogValuesListWidget = containerWidget->widgets[DLOG_VALUES_LIST_WIDGET];

                widgetOverrides[LABELS_CONTAINER_WIDGET].isVisible = true;
                widgetOverrides[LABELS_CONTAINER_WIDGET].x = labelsContainerWidget->x;
                widgetOverrides[LABELS_CONTAINER_WIDGET].y = labelsContainerWidget->y;
                widgetOverrides[LABELS_CONTAINER_WIDGET].w = labelsContainerWidget->width;
                widgetOverrides[LABELS_CONTAINER_WIDGET].h = labelsContainerWidget->height;

                widgetOverrides[DLOG_VALUES_LIST_WIDGET].isVisible = true;
                widgetOverrides[DLOG_VALUES_LIST_WIDGET].x = dlogValuesListWidget->x;
                widgetOverrides[DLOG_VALUES_LIST_WIDGET].y = dlogValuesListWidget->y;
                widgetOverrides[DLOG_VALUES_LIST_WIDGET].w = dlogValuesListWidget->width;
                widgetOverrides[DLOG_VALUES_LIST_WIDGET].h = numVisibleDlogValues * dlogValuesListWidget->height;

                overlay.width = widgetCursor.widget->width;
                overlay.height = widgetOverrides[LABELS_CONTAINER_WIDGET].h + widgetOverrides[DLOG_VALUES_LIST_WIDGET].h;

                overlay.x = LEGEND_OVERLAY_X;
                overlay.y = LEGEND_OVERLAY_Y;
            }
        }

        value = Value(&overlay, VALUE_TYPE_POINTER);
    }
}

void data_dlog_single_value_overlay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    Overlay &overlay = g_singleValueOverlay;

    if (operation == DATA_OPERATION_GET_OVERLAY_DATA) {
        value = Value(&overlay, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_UPDATE_OVERLAY_DATA) {
        auto &recording = dlog_view::getRecording();
        overlay.state = !persist_conf::devConf.dlogViewDrawerIsOpen && isSingleValueOverlay(recording);
        
        WidgetCursor &widgetCursor = *(WidgetCursor *)value.getVoidPointer();
        overlay.width = widgetCursor.widget->width;
        overlay.height = widgetCursor.widget->height;
        
        overlay.x = LEGEND_OVERLAY_X;
        overlay.y = LEGEND_OVERLAY_Y;

        value = Value(&overlay, VALUE_TYPE_POINTER);
    }
}

void data_dlog_visible_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        auto &recording = dlog_view::getRecording();
        value = MIN(getNumVisibleDlogValues(recording), NUM_VISIBLE_DLOG_VALUES_IN_OVERLAY);
    }
}

void data_dlog_visible_value_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto &recording = dlog_view::getRecording();
        int dlogValueIndex = getSelectedDlogValueIndex(recording, cursor);
        static char text[64];
        dlog_view::getLabel(recording, dlogValueIndex, text, sizeof(text));
        value = text;
    }
}

static void guessStepValues(StepValues *stepValues, Unit unit) {
    if (unit == UNIT_VOLT) {
        static float values[] = { 0.001f, 0.01f, 0.1f, 1.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
    } else if (unit == UNIT_AMPER) {
        static float values[] = { 0.0001f, 0.001f, 0.01f, 0.1f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
    } else if (unit == UNIT_WATT) {
        static float values[] = { 0.5f, 1.0f, 2.0f, 5.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
    } else if (unit == UNIT_SECOND) {
        static float values[] = { 1.0f, 5.0f, 10.0f, 20.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
    } else {
        static float values[] = { 0.001f, 0.01f, 0.1f, 1.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
    }

    stepValues->encoderSettings.accelerationEnabled = true;
    stepValues->encoderSettings.range = stepValues->values[0] * 10.0f;
    stepValues->encoderSettings.step = stepValues->values[0];

    stepValues->unit = unit;
}

// The range of the values of the column on the screen, at least 1/100 of the
// range of its Y axis.
static void getScreenValueRange(Recording &recording, int dlogValueIndex, float &minValue, float &maxValue) {
	getRangeOfScreenData(recording, dlogValueIndex, minValue, maxValue);
	float range = recording.parameters.yAxes[dlogValueIndex].range.max - recording.parameters.yAxes[dlogValueIndex].range.min;
	if (maxValue - minValue < range / 100.0f) {
		minValue -= range / 200.0f;
		maxValue += range / 200.0f;
	}
}

void data_dlog_value_div(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	auto &recording = dlog_view::getRecording();

	float minValue;
	float maxValue;
	getScreenValueRange(recording, cursor, minValue, maxValue);

	float minDiv = (maxValue - minValue) / 100;
	float maxDiv = (maxValue - minValue) * 3;

	if (operation == DATA_OPERATION_GET) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_DLOG_VISIBLE_VALUE_DIV, value)) {
            value = Value(dlog_view::roundValueOnYAxis(recording.dlogValues[cursor].div), getYAxisUnit(recording, cursor));
		}
	} else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_DLOG_VISIBLE_VALUE_DIV, value)) {
            value = Value((float)recording.dlogValues[cursor].div, getYAxisUnit(recording, cursor));
		}
	} else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(minDiv, getYAxisUnit(recording, cursor));
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = Value(maxDiv, getYAxisUnit(recording, cursor));
	} else if (operation == DATA_OPERATION_SET) {
		float mid = (minValue + maxValue) / 2;
		float oldDiv = recording.dlogValues[cursor].div;
		float newDiv = value.getFloat();
		float oldOffset = recording.dlogValues[cursor].offset;

		float newOffset = (mid + oldOffset) * newDiv / oldDiv - mid;

        recording.dlogValues[cursor].offset = newOffset;
        recording.dlogValues[cursor].div = value.getFloat();
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = "Div";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = getYAxisUnit(recording, cursor);
	} else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);

        stepValues->values = nullptr;
        stepValues->count = 0;

		stepValues->encoderSettings.range = 100 * minDiv;
        stepValues->encoderSettings.step = minDiv;

		stepValues->encoderSettings.mode = ENCODER_MODE_AUTO;
		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_visibleValueDivEncoderMode = (EncoderMode)value.getInt();
	}
}

void data_dlog_visible_value_div(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    auto &recording = dlog_view::getRecording();
	WidgetCursor dlogValueDivWidgetCursor = widgetCursor;
	dlogValueDivWidgetCursor.cursor = getSelectedDlogValueIndex(recording, cursor);
	data_dlog_value_div(operation, dlogValueDivWidgetCursor, value);
}

void data_dlog_value_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	auto &recording = dlog_view::getRecording();

	float minValue;
	float maxValue;
	getScreenValueRange(recording, cursor, minValue, maxValue);

	float minOffset = -recording.dlogValues[cursor].div * NUM_VERT_DIVISIONS / 2 - maxValue;
	float maxOffset = recording.dlogValues[cursor].div * NUM_VERT_DIVISIONS / 2 - minValue;

	if (recording.dlogValues[cursor].offset < minOffset) {
		minOffset = recording.dlogValues[cursor].offset;
	}

	if (recording.dlogValues[cursor].offset > maxOffset) {
		maxOffset = recording.dlogValues[cursor].offset;
	}

	if (operation == DATA_OPERATION_GET) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_DLOG_VISIBLE_VALUE_OFFSET, value)) {
            value = Value(dlog_view::roundValueOnYAxis(recording.dlogValues[cursor].offset), getYAxisUnit(recording, cursor));
		}
	} else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
		if (!getFocusedEditValue(widgetCursor, DATA_ID_DLOG_VISIBLE_VALUE_OFFSET, value)) {
            value = Value((float)recording.dlogValues[cursor].offset, getYAxisUnit(recording, cursor));
		}
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = Value(minOffset, getYAxisUnit(recording, cursor));
	} else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(maxOffset, getYAxisUnit(recording, cursor));
	} else if (operation == DATA_OPERATION_SET) {
        recording.dlogValues[cursor].offset = value.getFloat();
	} else if (operation == DATA_OPERATION_GET_NAME) {
		value = "Offset";
	} else if (operation == DATA_OPERATION_GET_UNIT) {
		value = getYAxisUnit(recording, cursor);
	} else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
		value = 0;
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
		StepValues *stepValues = getStepValues(value);
		
        stepValues->values = nullptr;
        stepValues->count = 0;

		stepValues->encoderSettings.range = maxOffset - minOffset;
		stepValues->encoderSettings.step = (maxOffset - minOffset) / g_viewHeight;

		stepValues->encoderSettings.mode = ENCODER_MODE_AUTO;
		value = 1;
	}
}

void data_dlog_visible_value_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    auto &recording = dlog_view::getRecording();
	WidgetCursor dlogValueOffsetWidgetCursor = widgetCursor;
	dlogValueOffsetWidgetCursor.cursor = getSelectedDlogValueIndex(recording, cursor);
	data_dlog_value_offset(operation, dlogValueOffsetWidgetCursor, value);
}

void data_dlog_x_axis_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto &recording = dlog_view::getRecording();

    if (operation == DATA_OPERATION_GET) {
        bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_DLOG_X_AXIS_OFFSET;
        if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            value = g_focusEditValue;
        } else {
            value = Value((float)recording.xAxisOffset, dlog_view::getXAxisUnit(recording));
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(recording.parameters.xAxis.range.min, dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(getDuration(recording) - g_viewWidth * recording.viewPeriod, dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_SET) {
        dlog_view::changeXAxisOffset(recording, value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Offset";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = dlog_view::getXAxisUnit(recording);
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 0;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        StepValues *stepValues = getStepValues(value);
        guessStepValues(stepValues, dlog_view::getXAxisUnit(recording));
        stepValues->encoderSettings.mode = edit_mode_step::g_xAxisOffsetEncoderMode;
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_xAxisOffsetEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_dlog_x_axis_div(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto &recording = dlog_view::getRecording();

    if (operation == DATA_OPERATION_GET) {
        bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_DLOG_X_AXIS_DIV;
        if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            value = g_focusEditValue;
        } else {
            value = Value((float)recording.xAxisDiv, dlog_view::getXAxisUnit(recording));
        }
    } else if (operation == DATA_OPERATION_GET_MIN || operation == DATA_OPERATION_GET_DEF) {
        value = Value((float)recording.xAxisDivMin, dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value((float)recording.xAxisDivMax, dlog_view::getXAxisUnit(recording));
    } else if (operation == DATA_OPERATION_SET) {
        dlog_view::changeXAxisDiv(recording, roundPrec(value.getFloat(), 0.001f));
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Div";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = dlog_view::getXAxisUnit(recording);
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 0;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        StepValues *stepValues = getStepValues(value);
		
        stepValues->values = nullptr;
        stepValues->count = 0;

		stepValues->encoderSettings.range = recording.xAxisDivMax - recording.xAxisDivMin;
		stepValues->encoderSettings.step = (recording.xAxisDivMax - recording.xAxisDivMin) / 100;

		stepValues->encoderSettings.mode = ENCODER_MODE_AUTO;
		value = 1;
    }
}

void data_dlog_x_axis_max_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto &recording = dlog_view::getRecording();

        float maxValue = dlog_view::getDuration(recording);

        if (recording.parameters.xAxis.scaleType == dlog_file::SCALE_LOGARITHMIC) {
            maxValue = powf(10, recording.parameters.xAxis.range.min + maxValue);
        }

        value = Value(maxValue, recording.parameters.xAxis.unit);
    }
}

void data_dlog_x_axis_max_value_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto &recording = dlog_view::getRecording();
        if (recording.parameters.xAxis.unit == UNIT_SECOND) {
            value = "Total duration";
        } else {
            value = "Max.";
        }
    }
}

void data_dlog_x_axis_is_time(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto &recording = dlog_view::getRecording();
        value = recording.parameters.xAxis.unit == UNIT_SECOND;
    }
}

void data_dlog_value_cursor(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		auto &recording = dlog_view::getRecording();
		auto ytDataGetValue = ytDataGetGetValueFunc(widgetCursor, DATA_ID_RECORDING);
		float max;
		float min = ytDataGetValue(ytDataGetPosition(widgetCursor, DATA_ID_RECORDING) + recording.cursorOffset / recording.viewPeriod, widgetCursor.cursor, &max);
		float cursorValue = (min + max) / 2;
		if (recording.parameters.yAxisScaleType == dlog_file::SCALE_LOGARITHMIC) {
			float logOffset = 1 - recording.parameters.yAxes[widgetCursor.cursor].range.min;
			cursorValue = powf(10, cursorValue) - logOffset;
		}
		value = Value(cursorValue, recording.parameters.yAxes[widgetCursor.cursor].unit);

	}
}

void data_dlog_visible_value_cursor(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    auto &recording = dlog_view::getRecording();
	WidgetCursor dlogValueCursorWidgetCursor = widgetCursor;
	dlogValueCursorWidgetCursor.cursor = getSelectedDlogValueIndex(recording, cursor);
	data_dlog_value_cursor(operation, dlogValueCursorWidgetCursor, value);
}

// the time of the recording: "1d 2h", "1h 2m", "1m 2s" or "1.234s"
static void printTime(double time, char *text, int count) {
    unsigned int d = (unsigned int)floor(time / (24 * 3600));
    time -= d * (24 * 3600);

    unsigned int h = (unsigned int)floor(time / 3600);
    time -= h * 3600;

    unsigned int m = (unsigned int)floor(time / 60);
    time -= m * 60;

    float s = (float)(floor(time * 1000) / 1000);

    if (d > 0) {
        if (h > 0) {
            snprintf(text, count, "%ud %uh", d, h);
        } else if (m > 0) {
            snprintf(text, count, "%ud %um", d, m);
        } else {
            snprintf(text, count, "%ud %ds", d, (unsigned int)floor(s));
        }
    } else if (h > 0) {
        if (m > 0) {
            snprintf(text, count, "%uh %um", h, m);
        } else {
            snprintf(text, count, "%uh %ds", h, (unsigned int)floor(s));
        }
    } else if (m > 0) {
        snprintf(text, count, "%um %us", m, (unsigned int)floor(s));
    } else {
        snprintf(text, count, "%gs", s);
    }
}

void data_dlog_current_time(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[32];
        printTime(dlog_record::getCurrentTime(), text, sizeof(text));
        value = text;
    }
}

void data_dlog_file_length(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[32];
        formatBytes(dlog_record::getFileLength(), text, sizeof(text));
        value = text;
    }
}

void data_dlog_view_legend_view_option(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.dlogViewLegendViewOption;
    }
}

void data_dlog_view_show_labels(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.dlogViewShowLabels;
    }
}

void data_dlog_view_channel_colors(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.dlogViewChannelColors;
    }
}

void data_dlog_view_selected_tab(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_selectedTab;
	}
}

void action_dlog_view_select_y_values_tab() {
	g_selectedTab = TAB_Y_VALUES;

	g_hooks.setFocusCursor(WidgetCursor(), DATA_ID_DLOG_Y_VALUE_OFFSET);
}

void action_dlog_view_select_bookmarks_tab() {
	g_selectedTab = TAB_BOOKMARKS;

	if (getRecording().parameters.bookmarksSize > BOOKMARKS_PER_PAGE) {
		g_hooks.setFocusCursor(WidgetCursor(), DATA_ID_DLOG_BOOKMARKS);
	}
}

void action_dlog_view_select_options_tab() {
	g_selectedTab = TAB_OPTIONS;
}

void data_dlog_has_bookmark(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
        value = getRecording().parameters.bookmarksSize > 0;
    }
}

void data_dlog_bookmarks(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	auto bookmarksSize = getRecording().parameters.bookmarksSize;
    if (&getRecording() != &g_dlogFile) {
        bookmarksSize = MIN(bookmarksSize, BOOKMARKS_PER_PAGE);
    }

	if (operation == DATA_OPERATION_COUNT) {
		value = (int)(bookmarksSize);
	} else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(bookmarksSize, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(g_bookmarksScrollPosition, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
		setBookmarksScrollPosition(value.getUInt32());
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = Value(BOOKMARKS_PER_PAGE, VALUE_TYPE_UINT32);
	} else if (operation == DATA_OPERATION_GET) {
		value = Value(1.0f * g_bookmarksScrollPosition, UNIT_NONE);
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = Value(0, UNIT_NONE);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = Value(1.0f * (bookmarksSize - BOOKMARKS_PER_PAGE), UNIT_NONE);
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
 		auto stepValues = getStepValues(value);

		static float values[] = { 1.0f, 1.0f * BOOKMARKS_PER_PAGE, 2.0f * BOOKMARKS_PER_PAGE, 5.0f * BOOKMARKS_PER_PAGE, 10.0f * BOOKMARKS_PER_PAGE };

		stepValues->values = values;
		stepValues->count = sizeof(values) / sizeof(float);
		stepValues->unit = UNIT_NONE;

		stepValues->encoderSettings.accelerationEnabled = true;
		stepValues->encoderSettings.range = 10.0f * BOOKMARKS_PER_PAGE;
		stepValues->encoderSettings.step = 1.0f;
		stepValues->encoderSettings.mode = edit_mode_step::g_scrollBarEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        gui::edit_mode_step::g_scrollBarEncoderMode = (EncoderMode)value.getInt();
    } else if (operation == DATA_OPERATION_SET) {
		setBookmarksScrollPosition((uint32_t)value.getFloat());
	}
}

void data_dlog_bookmark_x_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		auto i = cursor - g_bookmarksScrollPosition;
		if (i >= 0 && i < BOOKMARKS_PER_PAGE) {
			auto &recording = getRecording();
			value = Value(g_bookmarks[i].position * recording.parameters.xAxis.step, dlog_view::getXAxisUnit(recording));
		}
	}
}

void data_dlog_bookmark_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		auto i = cursor - g_bookmarksScrollPosition;
		if (i >= 0 && i < BOOKMARKS_PER_PAGE) {
			value = g_bookmarks[i].text;
		}
	}
}

void data_dlog_bookmark_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		value = (uint32_t)cursor == g_selectedBookmarkIndex;
	}
}

void action_dlog_view_select_bookmark() {
	g_selectedBookmarkIndex = getFoundWidgetAtDown().cursor;

	if (g_bookmarksScrollPosition == g_loadedBookmarksScrollPosition && g_selectedBookmarkIndex >= g_bookmarksScrollPosition && g_selectedBookmarkIndex < g_bookmarksScrollPosition + BOOKMARKS_PER_PAGE) {
		// position cursor at the bookmark position
		auto bookmarkIndex = g_selectedBookmarkIndex - g_bookmarksScrollPosition;

		auto cursorPosition = g_bookmarks[bookmarkIndex].position * g_dlogFile.parameters.xAxis.step / g_dlogFile.viewPeriod - getPosition(g_dlogFile);
		if (cursorPosition < 0 || cursorPosition >= (uint32_t)g_viewWidth) {
			cursorPosition = g_viewWidth / 2.0f;

            g_dlogFile.xAxisOffset = g_bookmarks[bookmarkIndex].position * g_dlogFile.parameters.xAxis.step - cursorPosition * g_dlogFile.viewPeriod;
            adjustXAxisOffset(g_dlogFile);
        }

        g_dlogFile.cursorOffset = cursorPosition * g_dlogFile.viewPeriod;
	}

	g_hooks.setFocusCursor(WidgetCursor(), DATA_ID_DLOG_BOOKMARKS);
}

void data_dlog_view_is_zoom_in_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		if (&getRecording() == &g_dlogFile) {
			value = g_dlogFile.xAxisDiv > g_dlogFile.xAxisDivMin;
		} else {
			value = 0;
		}
	}
}

void action_dlog_view_zoom_in() {
	if (&getRecording() == &g_dlogFile) {
		changeXAxisDiv(g_dlogFile, MAX(g_dlogFile.xAxisDiv / 2, g_dlogFile.xAxisDivMin));
	}
}

void data_dlog_view_is_zoom_out_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		if (&getRecording() == &g_dlogFile) {
			value = g_dlogFile.xAxisDiv < g_dlogFile.xAxisDivMax;
		} else {
			value = 0;
		}
	}
}

void action_dlog_view_zoom_out() {
	if (&getRecording() == &g_dlogFile) {
		changeXAxisDiv(g_dlogFile, MIN(g_dlogFile.xAxisDiv * 2, g_dlogFile.xAxisDivMax));
	}
}

static void setYValuesScrollPosition(uint32_t scrollPosition) {
	auto &recording = getRecording();

	if (scrollPosition + Y_VALUES_PER_PAGE > recording.parameters.numYAxes) {
		scrollPosition = recording.parameters.numYAxes - Y_VALUES_PER_PAGE;
	}

    g_yValuesScrollPosition = scrollPosition;
}

void data_dlog_y_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	auto &recording = getRecording();
	if (operation == DATA_OPERATION_COUNT) {
		value = (int)(recording.parameters.numYAxes);
	} else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value((uint32_t)recording.parameters.numYAxes, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(g_yValuesScrollPosition, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
		setYValuesScrollPosition(value.getUInt32());
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = Value(Y_VALUES_PER_PAGE, VALUE_TYPE_UINT32);
	} else if (operation == DATA_OPERATION_GET) {
		value = Value(1.0f * g_yValuesScrollPosition, UNIT_NONE);
	} else if (operation == DATA_OPERATION_GET_MIN) {
		value = Value(0, UNIT_NONE);
	} else if (operation == DATA_OPERATION_GET_MAX) {
		value = Value(1.0f * (recording.parameters.numYAxes - Y_VALUES_PER_PAGE), UNIT_NONE);
	} else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
 		auto stepValues = getStepValues(value);

		static float values[] = { 1.0f, 1.0f * Y_VALUES_PER_PAGE, 2.0f * Y_VALUES_PER_PAGE, 5.0f * Y_VALUES_PER_PAGE, 10.0f * Y_VALUES_PER_PAGE };

		stepValues->values = values;
		stepValues->count = sizeof(values) / sizeof(float);
		stepValues->unit = UNIT_NONE;

		stepValues->encoderSettings.accelerationEnabled = true;
		stepValues->encoderSettings.range = 10.0f * Y_VALUES_PER_PAGE;
		stepValues->encoderSettings.step = 1.0f;
		stepValues->encoderSettings.mode = edit_mode_step::g_scrollBarEncoderMode;

		value = 1;
	} else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        gui::edit_mode_step::g_scrollBarEncoderMode = (EncoderMode)value.getInt();
    } else if (operation == DATA_OPERATION_SET) {
		setYValuesScrollPosition((uint32_t)value.getFloat());
	}
}

void data_dlog_y_value_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        dlog_view::getLabel(dlog_view::getRecording(), cursor, text, sizeof(text));
        value = text;
    }
}

void data_dlog_y_value_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
	    value = getRecording().dlogValues[cursor].isVisible;
    }
}

void data_dlog_y_value_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
	    value = getRecording().selectedValueIndex == cursor;
    }
}

void data_dlog_y_value_offset(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	WidgetCursor dlogValueOffsetWidgetCursor = widgetCursor;
	dlogValueOffsetWidgetCursor.cursor = getRecording().selectedValueIndex;
	data_dlog_value_offset(operation, dlogValueOffsetWidgetCursor, value);
}

void data_dlog_y_value_div(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	WidgetCursor dlogValueDivWidgetCursor = widgetCursor;
	dlogValueDivWidgetCursor.cursor = getRecording().selectedValueIndex;
	data_dlog_value_div(operation, dlogValueDivWidgetCursor, value);
}

void data_dlog_y_value_cursor(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	WidgetCursor dlogValueCursorWidgetCursor = widgetCursor;
	dlogValueCursorWidgetCursor.cursor = getRecording().selectedValueIndex;
	data_dlog_value_cursor(operation, dlogValueCursorWidgetCursor, value);
}

void action_dlog_view_select_y_value() {
    auto &recording = getRecording();
    auto valueIndex = getFoundWidgetAtDown().cursor;
    if (recording.dlogValues[valueIndex].isVisible) {
        getRecording().selectedValueIndex = getFoundWidgetAtDown().cursor;
    }
	g_hooks.setFocusCursor(WidgetCursor(), DATA_ID_DLOG_Y_VALUES);
}

void data_dlog_y_value_is_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
        auto &recording = getRecording();
        value = getNumVisibleDlogValues(recording) < MAX_NUM_OF_Y_VALUES || recording.dlogValues[cursor].isVisible;
    }
}

void action_dlog_view_toggle_y_value_visible() {
    auto &recording = getRecording();
	auto valueIndex = getFoundWidgetAtDown().cursor;
	if (recording.dlogValues[valueIndex].isVisible) {
        recording.dlogValues[valueIndex].isVisible = false;
	} else {
		recording.dlogValues[valueIndex].isVisible = true;
	}
}

// the dlog view shows the recording in progress
void data_is_show_live_recording(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto &recording = dlog_view::getRecording();
        value = &recording == &dlog_record::g_activeRecording;
    }
}

} // namespace gui

} // namespace eez
