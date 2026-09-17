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
#include <bb3/module/module-bridge-local.h>
#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

FrontPanelAppContext g_frontPanelAppContext;

// The module types of the slot module choice (selectSlotModuleType): None,
// the types of the module libraries (initModuleTypeEnum) and the terminating
// item.
EnumItem g_enumDefinition_MODULE_TYPE[1 + MAX_MODULE_LIBRARIES + 1] = {
    { MODULE_TYPE_NONE, "None" }
};

void initModuleTypeEnum() {
    int numItems = 1;
    for (int i = 0; i < getNumModuleLibraries(); i++) {
        const bb3_module_library_t *library = getModuleLibrary(i);
        // a copy of a library is the same module type (see module_bridge_local_init)
        bool copy = false;
        for (int j = 0; j < i; j++) {
            if (getModuleLibrary(j)->module_type == library->module_type) {
                copy = true;
            }
        }
        if (!copy) {
            g_enumDefinition_MODULE_TYPE[numItems].value = library->module_type;
            g_enumDefinition_MODULE_TYPE[numItems].menuLabel = library->name;
            numItems++;
        }
    }
}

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

static int getSlotView(int slotIndex) {
    return PAGE_ID_FRONT_PANEL_EMPTY_SLOT;
}

void data_front_panel_slot_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    value = getSlotView(widgetCursor.iterators[0]);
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

#else

#include <eez/gui/gui.h>

namespace eez {
namespace gui {

// the slot module choice is only on the simulator front panel
EnumItem g_enumDefinition_MODULE_TYPE[] = {
    { 0, 0 }
};

} // namespace gui
} // namespace eez

#endif
