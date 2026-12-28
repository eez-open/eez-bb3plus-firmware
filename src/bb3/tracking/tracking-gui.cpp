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

#include <bb3/hmi.h>
#include <bb3/firmware.h>
#include <bb3/power_channels.h>
#include <bb3/gui/app_context.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/tracking/tracking.h>
#include <bb3/coupling/coupling.h>
#include <bb3/coupling/coupling_picture.h>
#include <bb3/tracking/tracking-gui.h>

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

static SysSettingsTrackingPage *getTrackingPage() {
    return (SysSettingsTrackingPage *)getPage(PAGE_ID_SYS_SETTINGS_TRACKING);
}

void SysSettingsTrackingPage::readSettings() {
    for (int i = 0; i < CH_NUM; i++) {
        tracked[i] = trackedOrig[i] = tracking::isTracked(i);
    }
    couplingType = couplingTypeOrig = coupling::getType();
}

int SysSettingsTrackingPage::getDirty() {
    if (couplingType != couplingTypeOrig) {
        return 1;
    }
    for (int i = 0; i < CH_NUM; i++) {
        if (tracked[i] != trackedOrig[i]) {
            return 1;
        }
    }
    return 0;
}

void SysSettingsTrackingPage::set() {
    uint32_t group = 0;
    int numChannels = 0;
    for (int i = 0; i < CH_NUM; i++) {
        if (tracked[i]) {
            group |= 1u << i;
            numChannels++;
        }
    }

    if (numChannels == 1) {
        showErrorMessage("Select at least two channels.");
        return;
    }

    // The channels that leave the tracking group first (that changes no
    // settings), then the coupling, then the new group: so one Set can change
    // tracked channels into a series or parallel pair (a tracked channel
    // can't be coupled in a pair) and a pair into tracked channels (the
    // coupling is released before the group is set).
    int err;
    uint32_t kept = group & tracking::getGroup();
    int numKept = 0;
    for (int i = 0; i < CH_NUM; i++) {
        if (kept & (1u << i)) {
            numKept++;
        }
    }
    if (kept != tracking::getGroup()) {
        err = tracking::setGroup(numKept >= 2 ? kept : 0);
        if (err) {
            scpiErrorMessage(err);
            return;
        }
    }

    if (couplingType != couplingTypeOrig) {
        err = coupling::setType((coupling::Type)couplingType);
        if (err) {
            scpiErrorMessage(err);
            return;
        }
        couplingTypeOrig = couplingType;
    }

    err = tracking::setGroup(group);
    if (err) {
        scpiErrorMessage(err);
        return;
    }

    popPage();
}

////////////////////////////////////////////////////////////////////////////////

void action_show_sys_settings_tracking() {
    pushPage(PAGE_ID_SYS_SETTINGS_TRACKING);
}

// the power channels, the list of the page
void data_tracking_channels(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = CH_NUM;
    }
}

void data_tracking_channel_count(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = CH_NUM;
    }
}

// the switch of the power channel of the list item
void data_tracking_channel_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getTrackingPage();
    int powerChannelIndex = widgetCursor.cursor;
    if (!page || powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = page->tracked[powerChannelIndex];
    } else if (operation == DATA_OPERATION_SET) {
        page->tracked[powerChannelIndex] = value.toBool();
    }
}

// "CH1  DCP405+ (slot 1)" of the list item
void data_tracking_channel_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int powerChannelIndex = widgetCursor.cursor;
    if (operation != DATA_OPERATION_GET || powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
        return;
    }
    ChannelAddress channelAddress = power_channels::getChannelAddress(powerChannelIndex);
    char text[96];
    snprintf(text, sizeof(text), "%s  %s (slot %d)",
        labels_and_colors::getChannelLabelOrDefault(channelAddress),
        g_slots[channelAddress.slotIndex]->moduleName,
        channelAddress.slotIndex + 1);
    value = Value::makeStringRef(text, -1, 0x7a3c19e5);
}

// the coupling of the page (the options of the dropdown, the values of
// coupling::Type)
void data_coupling_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getTrackingPage();
    if (!page) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = page->couplingType;
    } else if (operation == DATA_OPERATION_SET) {
        page->couplingType = value.toInt32();
    }
}

static void drawCouplingPicture(const WidgetCursor &widgetCursor) {
    if (auto page = getTrackingPage()) {
        coupling::drawPicture(widgetCursor, (coupling::Type)page->couplingType);
    }
}

// the picture of the coupling of the page (canvas)
void data_coupling_picture(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((void *)drawCouplingPicture, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        if (auto page = getTrackingPage()) {
            value = Value(coupling::getPictureState((coupling::Type)page->couplingType), VALUE_TYPE_UINT32);
        }
    }
}

void data_coupling_description(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getTrackingPage();
    if (page && operation == DATA_OPERATION_GET) {
        value = coupling::getDescription((coupling::Type)page->couplingType);
    }
}

// the coupling of the page is a parallel one: the page shows the current limit
// of the rear panel terminals
void data_coupling_is_parallel(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getTrackingPage();
    if (page && operation == DATA_OPERATION_GET) {
        value = coupling::isParallel((coupling::Type)page->couplingType);
    }
}

// a power channel of the module of the slot (the slot context of the module
// pages) is tracked: the module pages show the tracking icon
void data_channel_tracked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = tracking::isSlotTracked(hmi::g_selectedSlotIndex);
    }
}

} // namespace gui
} // namespace eez
