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
#include <bb3/slot_types.h>
#include <bb3/module/module.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

FrontPanelAppContext g_frontPanelAppContext;

// The module types of the module type dropdowns of the slots: None and the
// types of the module libraries (initModuleTypes), with their names.
static uint16_t g_moduleTypes[1 + MAX_MODULE_LIBRARIES] = { MODULE_TYPE_NONE };
static const char *g_moduleTypeNames[1 + MAX_MODULE_LIBRARIES] = { "None" };
static int g_numModuleTypes = 1;

// the module type of each slot from the slot types file (None if it has
// none), what the dropdown of the slot shows
static uint16_t g_slotModuleTypes[NUM_SLOTS];

void initModuleTypes() {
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
            g_moduleTypes[g_numModuleTypes] = library->module_type;
            g_moduleTypeNames[g_numModuleTypes] = library->name;
            g_numModuleTypes++;
        }
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        g_slotModuleTypes[slotIndex] = MODULE_TYPE_NONE;
        readSlotModuleType(slotIndex, g_slotModuleTypes[slotIndex]);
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
    // a user switch: action_select_user_switch_action selects the action of
    // the touched one
    auto action = getWidgetAction(widgetCursor);
    if (
        action == ACTION_ID_USER_SWITCH1_CLICKED ||
        action == ACTION_ID_USER_SWITCH2_CLICKED ||
        action == ACTION_ID_USER_SWITCH3_CLICKED ||
        action == ACTION_ID_USER_SWITCH4_CLICKED
    ) {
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
// The module type of a slot, selected with the dropdown of the slot on the
// front panel (applied after a restart): the index of the module type in
// front_panel_module_types

static void slotModuleType(int slotIndex, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = -1;
        for (int i = 0; i < g_numModuleTypes; i++) {
            if (g_moduleTypes[i] == g_slotModuleTypes[slotIndex]) {
                value = i;
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        if (index < 0 || index >= g_numModuleTypes || g_moduleTypes[index] == g_slotModuleTypes[slotIndex]) {
            return;
        }

        g_slotModuleTypes[slotIndex] = g_moduleTypes[index];
        writeSlotModuleType(slotIndex, g_moduleTypes[index]);

#ifdef __EMSCRIPTEN__
        g_deviceAppContext.infoMessage("Reload page to apply change!");
#else
        g_deviceAppContext.infoMessage("Restart program to apply change!");
#endif
    }
}

void data_front_panel_slot1_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(0, operation, value);
}

void data_front_panel_slot2_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(1, operation, value);
}

void data_front_panel_slot3_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(2, operation, value);
}

void data_front_panel_slot4_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(3, operation, value);
}

void data_front_panel_slot5_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(4, operation, value);
}

// the names of the module types, the options of the dropdowns of the slots
void data_front_panel_module_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        // the module types don't change: made once, in the GUI thread
        static Value g_options;
        if (!g_options.isArray()) {
            g_options = makeOptions(g_numModuleTypes, [](int i) { return Value(g_moduleTypeNames[i]); });
        }
        value = g_options;
    }
}

} // namespace gui
} // namespace eez

#endif
