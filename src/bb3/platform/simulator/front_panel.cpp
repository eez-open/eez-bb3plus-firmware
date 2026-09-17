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

#if defined(EEZ_PLATFORM_SIMULATOR)

#include <bb3/platform/simulator/front_panel.h>

#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/hmi.h>
#include <bb3/slot_types.h>
#include <bb3/module/module.h>
#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

FrontPanelAppContext g_frontPanelAppContext;

////////////////////////////////////////////////////////////////////////////////

FrontPanelAppContext::FrontPanelAppContext() {
    app_context_id = APP_CONTEXT_ID_SIMULATOR_FRONT_PANEL;
}

void FrontPanelAppContext::stateManagment() {
    AppContext::stateManagment();
    if (!isPageOnStack(PAGE_ID_FRONT_PANEL)) {
        showPage(PAGE_ID_FRONT_PANEL);
    }
}

int FrontPanelAppContext::getMainPageId() {
    return PAGE_ID_FRONT_PANEL;
}

int FrontPanelAppContext::getLongTouchActionHook(const WidgetCursor &widgetCursor) {
    auto action = getWidgetAction(widgetCursor);        
    if (action == ACTION_ID_USER_SWITCH4_CLICKED) {
        return ACTION_ID_SELECT_USER_SWITCH_ACTION;
    }
    return AppContext::getLongTouchActionHook(widgetCursor);
}

////////////////////////////////////////////////////////////////////////////////

void data_main_app_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(&gui::g_deviceAppContext);
    }
}

int getSlotView(int slotIndex, Cursor cursor) {
    return PAGE_ID_FRONT_PANEL_EMPTY_SLOT;
}

void data_front_panel_slot1_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = getSlotView(0, cursor);
    }
}

void data_front_panel_slot2_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = getSlotView(1, cursor);
    }
}

void data_front_panel_slot3_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = getSlotView(2, cursor);
    }
}

void data_front_panel_slot4_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = getSlotView(3, cursor);
    }
}

void data_front_panel_slot5_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = getSlotView(4, cursor);
    }
}

void data_front_panel_slot1_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    value = 1;
}

void data_front_panel_slot2_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    value = 1;
}

void data_front_panel_slot4_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    value = 0;
}

////////////////////////////////////////////////////////////////////////////////
// The module type of a slot, selected on the front panel (applied after a
// restart)

static void onSetModuleType(uint16_t moduleType) {
    g_frontPanelAppContext.popPage();

    writeSlotModuleType(hmi::g_selectedSlotIndex, moduleType);

#ifdef __EMSCRIPTEN__
    g_deviceAppContext.infoMessage("Reload page to apply change!");
#else
	g_deviceAppContext.infoMessage("Restart program to apply change!");
#endif
}

static void selectSlotModuleType(int slotIndex) {
    hmi::selectSlot(slotIndex);
    uint16_t moduleType = MODULE_TYPE_NONE;
    readSlotModuleType(slotIndex, moduleType);
	pushSelectFromEnumPage(&g_frontPanelAppContext, ENUM_DEFINITION_MODULE_TYPE, moduleType, NULL, onSetModuleType);
}

void action_front_panel_select_slot1() {
    selectSlotModuleType(0);
}

void action_front_panel_select_slot2() {
    selectSlotModuleType(1);
}

void action_front_panel_select_slot3() {
    selectSlotModuleType(2);
}

void action_front_panel_select_slot4() {
    selectSlotModuleType(3);
}

void action_front_panel_select_slot5() {
    selectSlotModuleType(4);
}

} // namespace gui
} // namespace eez

#endif
