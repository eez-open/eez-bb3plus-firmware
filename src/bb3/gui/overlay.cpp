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

#include <eez/gui/gui.h>
#include <eez/gui/widgets/containers/container.h>

#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/function-generator/function_generator.h>
#include <bb3/scripting/scripting.h>

#include <bb3/gui/animations.h>
#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

// The overlay (data item overlay) of the main page, the dlog view and the
// function generator page: the state of the running data logging, script and
// function generator. It can be minimized (only the icons), hidden and moved;
// persist_conf keeps its visibility and position.

namespace eez {
namespace gui {

void data_is_overlay_hidden(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (persist_conf::devConf.overlayVisibility & OVERLAY_HIDDEN) != 0;
    }
}

void data_overlay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    enum {
		TITLE_LIST_ICON_WIDGET,
		TITLE_RAMP_ICON_WIDGET,
		TITLE_DLOG_ICON_WIDGET,
		TITLE_MP_ICON_WIDGET,
		TITLE_FUNCGEN_ICON_WIDGET,
		TITLE_MIN_ICON_WIDGET,
		TITLE_MAX_ICON_WIDGET,
		TITLE_HIDE_ICON_WIDGET,
        DLOG_INFO_WIDGET,
        SCRIPT_INFO_WIDGET,
        FUNCGEN_WIDGET,
        NUM_WIDGETS
    };

    // The overlay is lower by a row of the function generator part for DC and
    // by a row for a waveform without the mode and the duty cycle. The rows
    // of the function generator part are 44 px apart.
    static const int FUNCGEN_ROW_HEIGHT = 44;

    static Overlay overlay;
    static WidgetOverride widgetOverrides[NUM_WIDGETS];

    if (operation == DATA_OPERATION_GET_OVERLAY_DATA) {
        value = Value(&overlay, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_UPDATE_OVERLAY_DATA) {
		overlay.visibility = persist_conf::devConf.overlayVisibility;

        if (!overlay.widgetOverrides) {
			overlay.moved = persist_conf::devConf.overlayMoved;
			overlay.xOffsetMinimized = persist_conf::devConf.overlayXOffsetMinimized;
            overlay.yOffsetMinimized = persist_conf::devConf.overlayYOffsetMinimized;
            overlay.xOffsetMaximized = persist_conf::devConf.overlayXOffsetMaximized;
            overlay.yOffsetMaximized = persist_conf::devConf.overlayYOffsetMaximized;
        }

        overlay.widgetOverrides = widgetOverrides;

        bool isDlogVisible = !dlog_record::isIdle();
        bool isScriptVisible = !scripting::isIdle();
        bool isFunctionGeneratorVisible = function_generator::isActive();

        bool isHidden = (overlay.visibility & OVERLAY_HIDDEN) != 0;
        bool isMinimized = (overlay.visibility & OVERLAY_MINIMIZED) != 0;

		auto isDC = get(widgetCursor, DATA_ID_FUNCTION_GENERATOR_IS_DC).getInt();
		auto hasModeSelect = get(widgetCursor, DATA_ID_FUNCTION_GENERATOR_HAS_MODE_SELECT).getInt();
		auto hasDutyCycle = get(widgetCursor, DATA_ID_FUNCTION_GENERATOR_HAS_DUTY_CYCLE).getInt();

        int state = 0;
        if (!isHidden && (isDlogVisible || isScriptVisible || isFunctionGeneratorVisible)) {
            state = 0;

            if (isDlogVisible) {
                state |= 1 << 8;
            }

            if (isScriptVisible) {
                state |= 1 << 9;
            }

            if (isFunctionGeneratorVisible) {
                state |= 1 << 10;
            }

			if (isMinimized) {
				state |= 1 << 11;
			}

			if (isDC) {
				state |= 1 << 12;
			}

			if (hasModeSelect) {
				state |= 1 << 13;
			}

			if (hasDutyCycle) {
				state |= 1 << 14;
			}
		}

        if (overlay.state != state) {
            overlay.state = state;
			if (state > 0) {
				WidgetCursor &widgetCursor = *(WidgetCursor *)value.getVoidPointer();

				auto containerWidget = (ContainerWidget *)widgetCursor.widget;

				const Widget *titleListIconWidget = containerWidget->widgets[TITLE_LIST_ICON_WIDGET];
				//const Widget *titleRampIconWidget = containerWidget->widgets[TITLE_RAMP_ICON_WIDGET];
				const Widget *titleDlogIconWidget = containerWidget->widgets[TITLE_DLOG_ICON_WIDGET];
				const Widget *titleMpIconWidget = containerWidget->widgets[TITLE_MP_ICON_WIDGET];
				const Widget *titleFuncgenIconWidget = containerWidget->widgets[TITLE_FUNCGEN_ICON_WIDGET];
				const Widget *titleMinIconWidget = containerWidget->widgets[TITLE_MIN_ICON_WIDGET];
				const Widget *titleMaxIconWidget = containerWidget->widgets[TITLE_MAX_ICON_WIDGET];
				const Widget *titleHideIconWidget = containerWidget->widgets[TITLE_HIDE_ICON_WIDGET];

				const Widget *dlogInfoWidget = containerWidget->widgets[DLOG_INFO_WIDGET];
				const Widget *scriptInfoWidget = containerWidget->widgets[SCRIPT_INFO_WIDGET];
				const Widget *funcgenWidget = containerWidget->widgets[FUNCGEN_WIDGET];

				if (overlay.visibility == OVERLAY_MINIMIZED) {
					auto x = titleListIconWidget->x;

					// the lists and ramps are executed by the modules
					widgetOverrides[TITLE_LIST_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_RAMP_ICON_WIDGET].isVisible = false;

					if (isDlogVisible) {
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].x = x;
						x += titleDlogIconWidget->width;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].y = titleDlogIconWidget->y;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].w = titleDlogIconWidget->width;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].h = titleDlogIconWidget->height;

						overlay.width += titleDlogIconWidget->width;
					} else {
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].isVisible = false;
					}

					if (isScriptVisible) {
						widgetOverrides[TITLE_MP_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_MP_ICON_WIDGET].x = x;
						x += titleMpIconWidget->width;
						widgetOverrides[TITLE_MP_ICON_WIDGET].y = titleMpIconWidget->y;
						widgetOverrides[TITLE_MP_ICON_WIDGET].w = titleMpIconWidget->width;
						widgetOverrides[TITLE_MP_ICON_WIDGET].h = titleMpIconWidget->height;

						overlay.width += titleMpIconWidget->width;
					} else {
						widgetOverrides[TITLE_MP_ICON_WIDGET].isVisible = false;
					}

					if (isFunctionGeneratorVisible) {
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].x = x;
						x += titleFuncgenIconWidget->width;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].y = titleFuncgenIconWidget->y;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].w = titleFuncgenIconWidget->width;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].h = titleFuncgenIconWidget->height;

						overlay.width += titleFuncgenIconWidget->width;
					} else {
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].isVisible = false;
					}

					widgetOverrides[TITLE_MIN_ICON_WIDGET].isVisible = false;

					x += 5;

					widgetOverrides[TITLE_MAX_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].x = x;
					x += titleMaxIconWidget->width;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].y = titleMaxIconWidget->y;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].w = titleMaxIconWidget->width;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].h = titleMaxIconWidget->height;

					widgetOverrides[TITLE_HIDE_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].x = x;
					x += titleHideIconWidget->width;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].y = titleHideIconWidget->y;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].w = titleHideIconWidget->width;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].h = titleHideIconWidget->height;

					overlay.width = x + widgetCursor.widget->width - (titleHideIconWidget->x + titleHideIconWidget->width);
					overlay.height = widgetCursor.widget->height - (widgetCursor.widget->height - (funcgenWidget->y + funcgenWidget->height));
				} else {
					widgetOverrides[TITLE_LIST_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_RAMP_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_DLOG_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_MP_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].isVisible = false;

					widgetOverrides[TITLE_MIN_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_MIN_ICON_WIDGET].y = titleMinIconWidget->y;
					widgetOverrides[TITLE_MIN_ICON_WIDGET].w = titleMinIconWidget->width;
					widgetOverrides[TITLE_MIN_ICON_WIDGET].h = titleMinIconWidget->height;

					widgetOverrides[TITLE_MAX_ICON_WIDGET].isVisible = false;

					widgetOverrides[TITLE_HIDE_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].y = titleHideIconWidget->y;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].w = titleHideIconWidget->width;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].h = titleHideIconWidget->height;

					overlay.width = widgetCursor.widget->width;
					overlay.height = widgetCursor.widget->height;
				}

				if (!isMinimized && isDlogVisible) {
					widgetOverrides[DLOG_INFO_WIDGET].isVisible = true;
					widgetOverrides[DLOG_INFO_WIDGET].x = dlogInfoWidget->x;
					widgetOverrides[DLOG_INFO_WIDGET].y = overlay.height - (widgetCursor.widget->height - dlogInfoWidget->y);
					widgetOverrides[DLOG_INFO_WIDGET].w = dlogInfoWidget->width;
					widgetOverrides[DLOG_INFO_WIDGET].h = dlogInfoWidget->height;
				} else {
					widgetOverrides[DLOG_INFO_WIDGET].isVisible = false;
					overlay.height -= dlogInfoWidget->height;
				}

				if (!isMinimized && isScriptVisible) {
					widgetOverrides[SCRIPT_INFO_WIDGET].isVisible = true;
					widgetOverrides[SCRIPT_INFO_WIDGET].x = scriptInfoWidget->x;
					widgetOverrides[SCRIPT_INFO_WIDGET].y = overlay.height - (widgetCursor.widget->height - scriptInfoWidget->y);
					widgetOverrides[SCRIPT_INFO_WIDGET].w = scriptInfoWidget->width;
					widgetOverrides[SCRIPT_INFO_WIDGET].h = scriptInfoWidget->height;
				} else {
					widgetOverrides[SCRIPT_INFO_WIDGET].isVisible = false;
					overlay.height -= scriptInfoWidget->height;
				}

				if (!isMinimized && isFunctionGeneratorVisible) {
					widgetOverrides[FUNCGEN_WIDGET].isVisible = true;
					widgetOverrides[FUNCGEN_WIDGET].x = funcgenWidget->x;
					widgetOverrides[FUNCGEN_WIDGET].y = overlay.height - (widgetCursor.widget->height - funcgenWidget->y);
					widgetOverrides[FUNCGEN_WIDGET].w = funcgenWidget->width;
					widgetOverrides[FUNCGEN_WIDGET].h = funcgenWidget->height;

					if (isDC) {
						overlay.height -= FUNCGEN_ROW_HEIGHT;
					}
					if (!hasModeSelect && !hasDutyCycle) {
						overlay.height -= FUNCGEN_ROW_HEIGHT;
					}
				} else {
					widgetOverrides[FUNCGEN_WIDGET].isVisible = false;
					overlay.height -= funcgenWidget->height;
				}

				// the position until the overlay is moved: the bottom right
				// corner, WORKING_AREA_HEIGHT from the top of the main page
				overlay.x = SCREEN_WIDTH - overlay.width;
				overlay.y = WORKING_AREA_HEIGHT - overlay.height;

				if (!isMinimized) {
					widgetOverrides[TITLE_MIN_ICON_WIDGET].x = overlay.width - (widgetCursor.widget->width - titleMaxIconWidget->x);
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].x = overlay.width - (widgetCursor.widget->width - titleHideIconWidget->x);
				}
			}

            persist_conf::setOverlayPositions(overlay.xOffsetMinimized, overlay.yOffsetMinimized, overlay.xOffsetMaximized, overlay.yOffsetMaximized);
        }

        value = Value(&overlay, VALUE_TYPE_POINTER);
    }
}

void action_toggle_overlay_minimized() {
	persist_conf::setOverlayVisibility(
        persist_conf::devConf.overlayVisibility & OVERLAY_MINIMIZED ? 
        persist_conf::devConf.overlayVisibility & ~OVERLAY_MINIMIZED : 
        persist_conf::devConf.overlayVisibility | OVERLAY_MINIMIZED);
}

void action_hide_overlay_long_touch() {
    if (g_isLongTouch) {
	    persist_conf::setOverlayVisibility(persist_conf::devConf.overlayVisibility | OVERLAY_HIDDEN);
    }
}

void action_toggle_overlay_visibility() {
	if (persist_conf::devConf.overlayVisibility & OVERLAY_HIDDEN) {
		persist_conf::setOverlayVisibility(persist_conf::devConf.overlayVisibility & ~OVERLAY_HIDDEN);
	} else {
		persist_conf::setOverlayVisibility(persist_conf::devConf.overlayVisibility | OVERLAY_HIDDEN);
	}
}

} // namespace gui
} // namespace eez
