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

#include <stdio.h>
#include <string.h>

#include <eez/core/util.h>
#include <eez/flow/private.h>
#include <eez/flow/flow_defs_v3.h>

#include <bb3/firmware.h>
#include <bb3/coupling/coupling.h>
#include <bb3/hmi.h>
#include <bb3/io_pins.h>
#include <bb3/ontime.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/tasks.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/module/module.h>
#include <bb3/module/module-gui.h>
#include <bb3/platform/platform.h>

#include <bb3/gui/app_context.h>
#include <eez/gui/scrolling.h>
#include <eez/gui/widgets/containers/user_widget.h>

#include <bb3/gui/document.h>

// The GUI of the modules in the slots: the slot views of the main page, the
// slot settings and info pages, the slot lists of the welcome and system info
// pages, the slot view configuration and the data the module flows use.

namespace eez {
namespace gui {

////////////////////////////////////////////////////////////////////////////////
// The slots of the main page

// slot is in error when it has a module that is disabled or failed the test,
// for such slot PAGE_ID_SLOT_ERROR is displayed
static bool isErrorSlot(int slotIndex) {
    if (g_slots[slotIndex]->moduleType == MODULE_TYPE_NONE) {
        return false;
    }
    auto testResult = g_slots[slotIndex]->getTestResult();
    return !(g_slots[slotIndex]->enabled && (testResult == TEST_OK || testResult == TEST_SKIPPED || testResult == TEST_CONNECTING));
}

static bool isSlotHiddenInSlotView(int slotIndex) {
    return persist_conf::getSlotViewHideErrorSlots() && (isErrorSlot(slotIndex) || !g_slots[slotIndex]->isStarted() || g_slots[slotIndex]->moduleType == MODULE_TYPE_NONE);
}

static int getNumVisibleSlots() {
    int numVisibleSlots = 0;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (!isSlotHiddenInSlotView(slotIndex)) {
            numVisibleSlots++;
        }
    }
    return numVisibleSlots;
}

// maps index of the item in the slots list to slot index, -1 if there is no such item
static int getVisibleSlotIndex(int visibleIndex) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (!isSlotHiddenInSlotView(slotIndex)) {
            if (visibleIndex-- == 0) {
                return slotIndex;
            }
        }
    }
    return -1;
}

////////////////////////////////////////////////////////////////////////////////
// No module to show: the message in the place of the slots on the main page and
// of the module settings (the user widget no_modules)

static bool isAnyModuleInstalled() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
            return true;
        }
    }
    return false;
}

bool isAnyModuleToShow() {
    return isAnyModuleInstalled() && getNumVisibleSlots() > 0;
}

// also the empty slots are slots to show, unless they are hidden
void data_main_page_has_slots(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getNumVisibleSlots() > 0;
    }
}

void data_no_modules_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isAnyModuleInstalled() ? "No working modules" : "No modules installed";
    }
}

void data_no_modules_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isAnyModuleInstalled() ?
            "Slots without a working module are hidden. To see them, turn off \"Show only working slots\" in the slot view configuration." :
            "Switch BB3+ off before you install a module.";
    }
}

////////////////////////////////////////////////////////////////////////////////
// The slot context: the widgets in it show the slot (hmi::g_selectedSlotIndex)

static void slotContextOperation(int slotIndex, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_SET_CONTEXT) {
        // save currently selected slot index
        value.pairOfInt16Value.first = -1;
        value.pairOfInt16Value.second = hmi::g_selectedSlotIndex;
        value.type = VALUE_TYPE_UINT32;

        hmi::g_selectedSlotIndex = slotIndex;
    } else if (operation == DATA_OPERATION_GET_CONTEXT) {
    } else if (operation == DATA_OPERATION_GET_CONTEXT_CURSOR) {
        value = slotIndex;
    } else if (operation == DATA_OPERATION_RESTORE_CONTEXT) {
        // restore slot index
        hmi::selectSlot(value.pairOfInt16Value.second);
    }
}

// the slot of the item of the slot lists of the main page
void data_slot_list_context(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto slotIndex = getVisibleSlotIndex(widgetCursor.iterators[0]);
    // no slot for an item after the visible slots (it crashed without this
    // check when going back from the max view to the normal view)
    if (slotIndex == -1) {
        return;
    }
    slotContextOperation(slotIndex, operation, widgetCursor, value);
}

// the slot of the list item (the labels and colors page and the simulator
// front panel: all the slots)
void data_slot_context(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotContextOperation(widgetCursor.iterators[0], operation, widgetCursor, value);
}

////////////////////////////////////////////////////////////////////////////////
// The slot view

static int getSlotViewPageId(int slotIndex) {
    return isErrorSlot(slotIndex) ? PAGE_ID_SLOT_ERROR : g_slots[slotIndex]->getSlotView();
}

void data_slot_default_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSlotViewPageId(hmi::g_selectedSlotIndex);
    }
}

// The slot view is a page of the module: it shows the slot number and the
// slot name itself, so slot_column_view, slot_row_view and slot_max_view show
// them only around the BB3+ pages of a slot without a running module.
void data_slot_module_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int pageId = getSlotViewPageId(hmi::g_selectedSlotIndex);
        value = pageId != PAGE_ID_SLOT_ERROR && pageId != PAGE_ID_SLOT_NOT_INSTALLED && pageId != PAGE_ID_SLOT_NO_FIRMWARE;
    }
}

void data_slot_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = labels_and_colors::getSlotLabelOrDefault(hmi::g_selectedSlotIndex);
    }
}

// the slot index of the power channel, the page shows "#<slot number>"
void data_slot_title_short(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto channelAddress = power_channels::getChannelAddress(widgetCursor.cursor);
        value = channelAddress.slotIndex;
    }
}

// A power channel of the module is tripped: the Select widget of slot_row_view
// (its children in this order).
enum ProtectionStatus {
    PROTECTION_STATUS_NOT_TRIPPED,
    PROTECTION_STATUS_TRIPPED
};

void data_channel_protection_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = power_channels::isModuleTripped(hmi::g_selectedSlotIndex) ? PROTECTION_STATUS_TRIPPED : PROTECTION_STATUS_NOT_TRIPPED;
    }
}

// the slot views show the button of the history of the module
void data_channel_was_on(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = power_channels::wasModuleOutputOn(hmi::g_selectedSlotIndex);
    }
}

// the label of a power channel that is off (the slot view of the DCP405+ module)
void data_channel_off_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = io_pins::isInhibited() ? "INH" : "OFF";
    }
}

void data_slot_error_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int slotIndex = hmi::g_selectedSlotIndex;
        if (g_slots[slotIndex]->enabled) {
            if (g_slots[slotIndex]->isStarted()) {
                value = "Error";
            } else if (g_slots[slotIndex]->startFailed) {
                value = "Start failed";
            } else if (g_slots[slotIndex]->firmwareUpdateNeeded) {
                value = "Update needed";
            } else if (platform::isSafeMode()) {
                value = "Safe mode";
            } else {
                value = "No firmware";
            }
        } else {
            value = "Disabled";
        }
    }
}

// the follower of a coupling in the slot, e.g. "Parallel with Ch1"
static void getCoupledText(int slotIndex, Value &value) {
    int leaderSlotIndex = coupling::getPartnerSlot(slotIndex);
    int leaderPowerChannelIndex = leaderSlotIndex >= 0 ? power_channels::getFirstPowerChannelIndex(leaderSlotIndex) : -1;
    if (leaderPowerChannelIndex < 0) {
        value = "Coupled";
        return;
    }
    char text[64];
    snprintf(text, sizeof(text), "%s with %s",
        g_slots[slotIndex]->couplingType == BB3_COUPLING_TYPE_SERIES ? "Series" : "Parallel",
        labels_and_colors::getChannelLabelOrDefault(power_channels::getChannelAddress(leaderPowerChannelIndex)));
    value = Value::makeStringRef(text, -1, 0x5c71e2a3);
}

// the slot view of the follower of a coupling (PAGE_ID_SLOT_COUPLED)
void data_slot_coupled_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        getCoupledText(hmi::g_selectedSlotIndex, value);
    }
}

// the follower in a list of the power channels (cursor), e.g. the ramp and
// delay page
void data_channel_coupled_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int slotIndex, channelIndex;
    if (operation == DATA_OPERATION_GET && power_channels::getChannelAddress(widgetCursor.cursor, slotIndex, channelIndex)) {
        getCoupledText(slotIndex, value);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The slot settings and info pages

void data_slot_info_brand(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_slots[hmi::g_selectedSlotIndex]->moduleBrand;
    }
}

void data_slot_serial_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_slots[hmi::g_selectedSlotIndex]->getSerialNumber();
    }
}

void data_slot_on_time_total(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        ontime::counterToString(text, sizeof(text), ontime::g_moduleCounters[hmi::g_selectedSlotIndex].getTotalTime());
        value = text;
    }
}

void data_slot_on_time_last(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        ontime::counterToString(text, sizeof(text), ontime::g_moduleCounters[hmi::g_selectedSlotIndex].getLastTime());
        value = text;
    }
}

void data_slot_has_firmware_update(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = 1;
    }
}

void data_slot_firmware_version(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[16];
        auto slot = g_slots[hmi::g_selectedSlotIndex];
        snprintf(text, sizeof(text), "%d.%d", (int)slot->firmwareMajorVersion, (int)slot->firmwareMinorVersion);
        value = text;
    }
}

void data_module_is_resync_supported(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = true;
    }
}

// as SYSTem:SLOT:STATe
void data_slot_is_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_slots[hmi::g_selectedSlotIndex]->enabled;
    } else if (operation == DATA_OPERATION_SET) {
        sendMessageToControlThread(CONTROL_MESSAGE_SLOT_SET_ENABLED, (hmi::g_selectedSlotIndex << 8) | (value.toBool() ? 1 : 0));
    }
}

int getSlotSettingsPageId(int slotIndex) {
    if (g_slots[slotIndex]->getTestResult() == TEST_OK) {
        int pageId = g_slots[slotIndex]->getSlotSettingsPageId();
        if (pageId != EEZ_PAGE_ID_NONE) {
            return pageId;
        }
    }
    return PAGE_ID_SLOT_SETTINGS;
}

void action_show_slot_settings() {
    showSlotSettings(getFoundWidgetAtDown().cursor);
}

// The firmware update of a module from the GUI is not implemented yet (the
// action stays: the page has the button).
void action_channel_update_firmware() {
    g_deviceAppContext.infoMessage("Module firmware update is not supported yet.");
}

void action_module_resync() {
    if (hmi::g_selectedSlotIndex != -1) {
        g_slots[hmi::g_selectedSlotIndex]->resync(true);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The slot list of the welcome and system info pages

void data_slots(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = NUM_SLOTS;
    }
}

// the slot index, the page shows "Slot #<slot number>:"
void data_slot_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = cursor;
    }
}

// "<module name> R<revision>B<build>", "Not installed" for an empty slot
void data_slot_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        auto slot = g_slots[cursor != -1 ? cursor : hmi::g_selectedSlotIndex];
        if (slot->moduleType != MODULE_TYPE_NONE) {
            snprintf(text, sizeof(text), "%s R%dB%d", slot->moduleName, (int)(slot->moduleRevision >> 8), (int)(slot->moduleRevision & 0xFF));
        } else {
            stringCopy(text, sizeof(text), "Not installed");
        }
        value = text;
    }
}

// the slot info with the firmware version of the module: "v<major>.<minor>",
// "---" when a started module has no version
void data_slot_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        auto slot = g_slots[cursor];
        if (slot->moduleType != MODULE_TYPE_NONE) {
            int revision = (int)(slot->moduleRevision >> 8);
            int build = (int)(slot->moduleRevision & 0xFF);
            if (slot->isStarted() && (slot->firmwareMajorVersion != 0 || slot->firmwareMinorVersion != 0)) {
                snprintf(text, sizeof(text), "%s R%dB%d v%d.%d", slot->moduleName, revision, build, (int)slot->firmwareMajorVersion, (int)slot->firmwareMinorVersion);
            } else if (slot->isStarted()) {
                snprintf(text, sizeof(text), "%s R%dB%d ---", slot->moduleName, revision, build);
            } else {
                snprintf(text, sizeof(text), "%s R%dB%d", slot->moduleName, revision, build);
            }
        } else {
            stringCopy(text, sizeof(text), "Not installed");
        }
        value = text;
    }
}

// the TestResult of the module, the Select widget shows a child for each
void data_slot_test_result(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = (int)g_slots[cursor]->getTestResult();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The slot view configuration and the scrolling of the slots

void showSlotViewConfiguration() {
    showMainPage();
    pushPage(PAGE_ID_SLOT_VIEW_CONFIGURATION);
}

void action_show_slot_view_configuration() {
    showSlotViewConfiguration();
}

void data_slot_view_configuration_layout(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::getSlotViewConfigurationLayout();
    }
}

void data_slot_view_configuration_display_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::getSlotViewConfigurationDisplayMode();
    }
}

void action_select_slot_view_layout() {
    auto layoutIndex = getFoundWidgetAtDown().cursor;
    persist_conf::setSlotViewConfigurationLayout(layoutIndex);
    popPage();
}

void action_select_slot_view_display_mode() {
    auto displayModeIndex = getFoundWidgetAtDown().cursor;
    persist_conf::setSlotViewConfigurationDisplayMode(displayModeIndex);
    popPage();
}

static int getSlotsPerPage() {
    auto layout = persist_conf::getSlotViewConfigurationLayout();
    if (layout == SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS || layout == SLOT_VIEW_CONFIGURATION_LAYOUT_3ROWS) {
        return 3;
    }
    if (layout == SLOT_VIEW_CONFIGURATION_LAYOUT_2COLS || layout == SLOT_VIEW_CONFIGURATION_LAYOUT_2ROWS) {
        return 2;
    }
    return 1; // SLOT_VIEW_CONFIGURATION_LAYOUT_MAX
}

static int clampSlotsScrollPosition(int position) {
    int maxPosition = getNumVisibleSlots() - getSlotsPerPage();
    if (position > maxPosition) {
        position = maxPosition;
    }
    if (position < 0) {
        position = 0;
    }
    return position;
}

static int getSlotsScrollPosition() {
    return clampSlotsScrollPosition((int)persist_conf::getSlotViewScrollPosition());
}

static void setSlotsScrollPosition(int position) {
    persist_conf::setSlotViewScrollPosition(clampSlotsScrollPosition(position));
}

static Value getSlotsScrollbarStateElement(uint32_t field) {
    switch (field) {
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_NUM_ITEMS: return getNumVisibleSlots();
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_ITEMS_PER_PAGE: return getSlotsPerPage();
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION_INCREMENT: return 1;
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION: return getSlotsScrollPosition();
    }
    return Value();
}

static void setSlotsScrollbarStateElement(uint32_t field, const Value &value) {
    if (field == flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION) {
        setSlotsScrollPosition(value.toInt32());
    }
}

static const DynamicArrayValue g_slotsScrollbarState = {
    flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_NUM_FIELDS, flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE,
    getSlotsScrollbarStateElement, setSlotsScrollbarStateElement
};

// The scroll state of the slot lists of the main page: they share the scroll
// position, the size is the number of the visible slots.
void data_slots_scrollbar_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value::makeDynamicArray(&g_slotsScrollbarState);
    } else if (operation == DATA_OPERATION_COUNT) {
        value = getNumVisibleSlots();
    } else if (operation == DATA_OPERATION_SCROLL_GET_SIZE) {
        value = Value(getNumVisibleSlots(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_GET_PAGE_SIZE) {
        value = Value(getSlotsPerPage(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_GET_POSITION_INCREMENT) {
        value = Value(1, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_GET_POSITION) {
        value = Value(getSlotsScrollPosition(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_SET_POSITION) {
        setSlotsScrollPosition(value.toInt32());
    }
}

int getNextShownModuleSlot(int slotIndex) {
    int position = getSlotsScrollPosition();
    for (int visibleIndex = position; visibleIndex < position + getSlotsPerPage(); visibleIndex++) {
        int shownSlotIndex = getVisibleSlotIndex(visibleIndex);
        if (shownSlotIndex > slotIndex && g_slots[shownSlotIndex]->moduleType != MODULE_TYPE_NONE) {
            return shownSlotIndex;
        }
    }
    return -1;
}

static int g_findSlotAtX;
static int g_findSlotAtY;
static int g_foundSlotIndex;

static void findMainPageSlotStep() {
    const WidgetCursor &widgetCursor = g_widgetCursor;

    // the items of the slot lists of the main page
    const Widget *widget = widgetCursor.widget;
    if (
        widgetCursor.appContext != &g_deviceAppContext ||
        widget->type != WIDGET_TYPE_USER_WIDGET ||
        ((const UserWidgetWidget *)widget)->context != DATA_ID_SLOT_LIST_CONTEXT
    ) {
        return;
    }

    if (
        g_findSlotAtX < widgetCursor.x || g_findSlotAtX >= widgetCursor.x + widgetCursor.w ||
        g_findSlotAtY < widgetCursor.y || g_findSlotAtY >= widgetCursor.y + widgetCursor.h
    ) {
        return;
    }

    // not the part of an item that is scrolled out of its list
    if (g_findClipRect.w > 0 && (
        g_findSlotAtX < g_findClipRect.x || g_findSlotAtX >= g_findClipRect.x + g_findClipRect.w ||
        g_findSlotAtY < g_findClipRect.y || g_findSlotAtY >= g_findClipRect.y + g_findClipRect.h
    )) {
        return;
    }

    g_foundSlotIndex = getVisibleSlotIndex(widgetCursor.iterators[0]);
}

int getMainPageSlotAt(int x, int y) {
    g_findSlotAtX = x;
    g_findSlotAtY = y;
    g_foundSlotIndex = -1;
    g_findEnclosingScrollLists.count = 0;
    g_findClipRect = Rect();
    forEachWidget(findMainPageSlotStep);
    return g_foundSlotIndex;
}

void data_slot_view_hide_error_slots(DataOperationEnum operation, const WidgetCursor &cursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::getSlotViewHideErrorSlots();
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::setSlotViewHideErrorSlots(value.toBool());

        if (getNumVisibleSlots() < 3) {
            if (persist_conf::getSlotViewConfigurationLayout() == SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS) {
                persist_conf::setSlotViewConfigurationLayout(SLOT_VIEW_CONFIGURATION_LAYOUT_2COLS);
            }
        } else {
            if (persist_conf::getSlotViewConfigurationLayout() == SLOT_VIEW_CONFIGURATION_LAYOUT_3ROWS) {
                persist_conf::setSlotViewConfigurationLayout(SLOT_VIEW_CONFIGURATION_LAYOUT_2ROWS);
            }
        }

        if (getActivePageId() == PAGE_ID_SLOT_VIEW_CONFIGURATION) {
            popPage();
        }
    }
}

void data_slot_view_hide_notifications_bar(DataOperationEnum operation, const WidgetCursor &cursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::getSlotViewHideNotificationsBar();
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::setSlotViewHideNotificationsBar(value.toBool());
        if (getActivePageId() == PAGE_ID_SLOT_VIEW_CONFIGURATION) {
            popPage();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Selected slot number and the labels of its channels, e.g. for the GUI flows
// of a module (the labels are changed with SYST:CHAN:LAB, SYST:CHAN:PIN:LAB)

// the slot of the module whose flow uses the variable (Module::boot sets
// reserved of the module assets to the slot index), otherwise the selected
// slot
static int getModuleSlotIndex(const WidgetCursor &widgetCursor) {
    Assets *assets = widgetCursor.flowState ? widgetCursor.flowState->assets : widgetCursor.assets;
    if (assets && assets->external && assets->reserved < NUM_SLOTS) {
        return assets->reserved;
    }
    return hmi::g_selectedSlotIndex;
}

void data_slot_number(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getModuleSlotIndex(widgetCursor) + 1;
    }
}

// the name next to the slot number in the slot title bar: the label of the
// slot (Labels & Colors) or the module name
void data_slot_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int slotIndex = getModuleSlotIndex(widgetCursor);
        if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
            value = "";
            return;
        }
        const char *label = labels_and_colors::getSlotLabel(slotIndex);
        if (*label) {
            value = label;
        } else if (g_slots[slotIndex]->moduleType == MODULE_TYPE_NONE) {
            value = "Empty";
        } else {
            value = g_slots[slotIndex]->moduleName;
        }
    }
}

void data_slot_channel_labels(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int slotIndex = getModuleSlotIndex(widgetCursor);
        int numChannels = (int)g_slots[slotIndex]->numChannels;
        value = Value::makeArrayRef(numChannels, flow::defs_v3::ARRAY_TYPE_STRING, 0x6e1c0a5d);
        auto array = value.getArray();
        if (!array) {
            // out of memory, the value is null
            return;
        }
        for (int i = 0; i < numChannels; i++) {
            ChannelAddress channelAddress{ (uint8_t)slotIndex, (uint8_t)i };
            const char *label = labels_and_colors::getChannelLabelOrDefault(channelAddress);
            array->values[i] = Value::makeStringRef(label, -1, 0x2f7b91c4);
        }
    }
}

void data_slot_pin_labels(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static const int NUM_PINS = 8;
        int slotIndex = getModuleSlotIndex(widgetCursor);
        int numChannels = (int)g_slots[slotIndex]->numChannels;
        value = Value::makeArrayRef(numChannels * NUM_PINS, flow::defs_v3::ARRAY_TYPE_STRING, 0x51d8e3a7);
        auto array = value.getArray();
        if (!array) {
            // out of memory, the value is null
            return;
        }
        for (int i = 0; i < numChannels; i++) {
            ChannelAddress channelAddress{ (uint8_t)slotIndex, (uint8_t)i };
            for (int pin = 1; pin <= NUM_PINS; pin++) {
                const char *label = "";
                if (labels_and_colors::getChannelPinLabel(channelAddress, pin, label) == SCPI_ERROR_NO_ERROR && !*label) {
                    label = labels_and_colors::getChannelPinDefaultLabel(channelAddress, pin);
                }
                array->values[i * NUM_PINS + pin - 1] = Value::makeStringRef(label, -1, 0x7c3a5e19);
            }
        }
    }
}

} // namespace gui
} // namespace eez
