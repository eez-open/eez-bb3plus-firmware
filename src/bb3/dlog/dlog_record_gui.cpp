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

// The page with the parameters of a recording (Start recording in the main menu and on the page
// Recordings), the recording itself is started in dlog_record.cpp.

#include <eez/conf-internal.h>

#include <string.h>
#include <stdio.h>

#include <string>

#include <bb3/bb3_fields.h>
#include <bb3/module/module.h>
#include <bb3/system.h>
#include <bb3/hmi.h>
#include <bb3/labels-and-colors/labels-and-colors.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/history/history_gui.h>
#include <bb3/persist_conf.h>
#include <bb3/scpi/scpi.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/settings_page.h>

#include <eez/gui/gui.h>

#include <bb3/storage/file.h>

#include <bb3/gui/document.h>

namespace eez {

using namespace scpi;

namespace dlog_record {

class DlogParamsPage : public gui::SettingsPage {
public:
    static Parameters g_parameters;
    // a DLOG file too
    static bool g_saveFile;
    static const int ITEMS_PER_PAGE = 6;
    static int g_scrollPosition;

    void readSettings() override {
        memcpy(&g_parameters, &dlog_record::g_recordingParameters, sizeof(Parameters));
        memcpy(&g_parametersOrig, &dlog_record::g_recordingParameters, sizeof(Parameters));
        g_saveFile = persist_conf::devConf.saveDlogFile;
    }

    int getDirty() override {
        return memcmp(&g_parameters, &g_parametersOrig, sizeof(Parameters)) != 0 || g_saveFile != persist_conf::devConf.saveDlogFile;
    }

    void set() override {
        gui::popPage();
        store();
    }

    void start() {
        if (!history::isOn()) {
            gui::g_deviceAppContext.errorMessage("The history is off,\na recording can't be made without it");
            return;
        }

        gui::popPage();

        g_parameters.comment[0] = 0;
        std::string filePath = g_saveFile ? gui::history_gui::getRecordingFilePath(*g_parameters.name ? g_parameters.name : getTimeName()) : "";
        stringCopy(g_parameters.filePath, sizeof(g_parameters.filePath), filePath.c_str());
        store();

        dlog_record::toggleStart();
    }

    static void setScrollPosition(int scrollPosition) {
        int numItems = getNumLoggableItems();
        if (numItems <= ITEMS_PER_PAGE) {
            return;
        }

        if (scrollPosition < 0) {
            scrollPosition = 0;
        } else if (scrollPosition > numItems - ITEMS_PER_PAGE) {
            scrollPosition = numItems - ITEMS_PER_PAGE;
        }
        
        if (scrollPosition != DlogParamsPage::g_scrollPosition) {
            DlogParamsPage::g_scrollPosition = scrollPosition;
            refreshScreen();
        }
	}

    // what can be logged on all the channels (the list of the page), BB3+
    // itself last, as in Add traces of the history
    static int getNumLoggableItems() {
        int count = 0;
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            int numChannels = (int)g_slots[slotIndex]->numChannels;
            for (int channelIndex = 0; channelIndex < numChannels; channelIndex++) {
                count += dlog_record::getNumLoggableItems(ChannelAddress{slotIndex, channelIndex});
            }
        }
        count += dlog_record::getNumLoggableItems(ChannelAddress{DlogItem::SLOT_BB3, 0});
        return count;
    }

    // the item of the list row, by slot and channel
    static bool findItem(int rowIndex, ChannelAddress &channelAddress, DlogItem &item) {
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            int numChannels = (int)g_slots[slotIndex]->numChannels;
            for (int channelIndex = 0; channelIndex < numChannels; channelIndex++) {
                channelAddress = ChannelAddress{slotIndex, channelIndex};
                int numItems = dlog_record::getNumLoggableItems(channelAddress);
                if (rowIndex < numItems) {
                    return getLoggableItem(channelAddress, rowIndex, item);
                }
                rowIndex -= numItems;
            }
        }

        channelAddress = ChannelAddress{DlogItem::SLOT_BB3, 0};
        return rowIndex < dlog_record::getNumLoggableItems(channelAddress) &&
            getLoggableItem(channelAddress, rowIndex, item);
    }

    static void editName() {
        gui::startTextKeypad("Name: ", g_parameters.name, 0, MAX_NAME_LENGTH, false, onSetName, gui::popPage);
    }

private:
    static Parameters g_parametersOrig;

    static void store() {
        memcpy(&dlog_record::g_recordingParameters, &g_parameters, sizeof(g_parameters));
        persist_conf::setSaveDlogFile(g_saveFile);
    }

    // of the file of a recording without a name: the date and the time
    static std::string getTimeName() {
        uint8_t year, month, day, hour, minute, second;
        datetime::getDateTime(year, month, day, hour, minute, second);
        auto format = persist_conf::devConf.dateTimeFormat;
        bool dayFirst = format == datetime::FORMAT_DMY_24 || format == datetime::FORMAT_DMY_12;
        bool is24Hour = format == datetime::FORMAT_DMY_24 || format == datetime::FORMAT_MDY_24;
        bool am = false;
        if (!is24Hour) {
            datetime::convertTime24to12(hour, am);
        }
        char name[64];
        snprintf(name, sizeof(name), "%02d_%02d_%02d-%02d_%02d_%02d%s", (int)(dayFirst ? day : month), (int)(dayFirst ? month : day),
                 (int)year, (int)hour, (int)minute, (int)second, is24Hour ? "" : am ? "_AM" : "_PM");
        return name;
    }

    static void onSetName(char *value) {
        stringCopy(g_parameters.name, sizeof(g_parameters.name), value);
        gui::popPage();
    }
};

Parameters DlogParamsPage::g_parameters;
Parameters DlogParamsPage::g_parametersOrig;
bool DlogParamsPage::g_saveFile;
int DlogParamsPage::g_scrollPosition;

static DlogParamsPage g_dlogParamsPage;

SetPage *getParamsPage() {
    return &g_dlogParamsPage;
}

} // namespace dlog_record

namespace gui {

using namespace dlog_record;

// the Dlog_toggle_state enum of bb3-plus-firmware.eez-project, the same order
enum DlogToggleState {
    DLOG_TOGGLE_STATE_OFF,
    DLOG_TOGGLE_STATE_ON,
    DLOG_TOGGLE_STATE_MANUAL_TRIGGER,
    DLOG_TOGGLE_STATE_OTHER_TRIGGER,
    DLOG_TOGGLE_STATE_STATE_TRANSITION,
    DLOG_TOGGLE_STATE_DISABLED
};

void data_dlog_toggle_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
    	if (DlogParamsPage::getNumLoggableItems() == 0) {
            value = DLOG_TOGGLE_STATE_DISABLED;
        } else if (dlog_record::isStarting()) {
    		value = DLOG_TOGGLE_STATE_STATE_TRANSITION;
    	} else if (dlog_record::isIdle()) {
            value = DLOG_TOGGLE_STATE_OFF;
        } else if (dlog_record::isExecuting()) {
            value = DLOG_TOGGLE_STATE_ON;
        } else if (dlog_record::isInitiated() && dlog_record::g_recordingParameters.triggerSource == trigger::SOURCE_MANUAL) {
            value = DLOG_TOGGLE_STATE_MANUAL_TRIGGER;
        } else {
            value = DLOG_TOGGLE_STATE_OTHER_TRIGGER;
        }
    }
}

void data_dlog_period(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(DlogParamsPage::g_parameters.period, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(dlog_record::getMinPeriod(), UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(MIN(DlogParamsPage::g_parameters.duration, PERIOD_MAX), UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_parameters.period = value.getFloat();
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Period";
    }
}

void data_dlog_frequency(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(1.0f / DlogParamsPage::g_parameters.period, UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_HERTZ;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(1.0f / MIN(DlogParamsPage::g_parameters.duration, PERIOD_MAX), UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(1.0f / dlog_record::getMinPeriod(), UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_parameters.period = 1.0f / value.getFloat();
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Frequency";
    }
}

void data_dlog_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(DlogParamsPage::g_parameters.duration, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(MAX(DURATION_MIN, DlogParamsPage::g_parameters.period), UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(INFINITY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_parameters.duration = value.getFloat();
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Duration";
    }
}

void data_dlog_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = *DlogParamsPage::g_parameters.name ? DlogParamsPage::g_parameters.name : "Optional";
    }
}

// the time before the trigger
void data_dlog_before(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(DlogParamsPage::g_parameters.before, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(BEFORE_MIN, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(BEFORE_MAX, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_parameters.before = value.getFloat();
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Before trigger";
    }
}

// one that starts immediately has no time before it
void data_dlog_has_trigger(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = DlogParamsPage::g_parameters.triggerSource != trigger::SOURCE_IMMEDIATE ? 1 : 0;
    }
}

void data_dlog_save_file(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = DlogParamsPage::g_saveFile ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_saveFile = value.getInt() != 0;
    }
}

void data_dlog_start_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = checkDlogParameters(DlogParamsPage::g_parameters, true, false) == SCPI_ERROR_NO_ERROR ? 1 : 0;
    }
}

void data_dlog_items(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_COUNT) {
        value = DlogParamsPage::getNumLoggableItems();
    } else if (operation == DATA_OPERATION_SELECT) {
        ChannelAddress channelAddress;
        DlogItem item;
        if (DlogParamsPage::findItem(cursor, channelAddress, item)) {
            // the selected slot and channel for DATA_OPERATION_DESELECT
            value.type = VALUE_TYPE_UINT32;
            value.pairOfUint16Value.first = (uint16_t)hmi::g_selectedSlotIndex;
            value.pairOfUint16Value.second = (uint16_t)hmi::g_selectedChannelIndex;

            // DlogItem::SLOT_BB3 for a row of BB3+ itself, for its color
            // (transformColorHook in app_context.cpp)
            hmi::g_selectedSlotIndex = channelAddress.slotIndex;
            hmi::g_selectedChannelIndex = channelAddress.channelIndex;
        }
    } else if (operation == DATA_OPERATION_DESELECT) {
        if (value.getType() == VALUE_TYPE_UINT32) {
            // -1 if no slot or channel was selected
            hmi::g_selectedSlotIndex = (int16_t)value.pairOfUint16Value.first;
            hmi::g_selectedChannelIndex = (int16_t)value.pairOfUint16Value.second;
        }
    } else if (operation == DATA_OPERATION_SCROLL_GET_SIZE) {
        value = Value(DlogParamsPage::getNumLoggableItems(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_GET_POSITION) {
        value = Value(DlogParamsPage::g_scrollPosition, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_SET_POSITION) {
        DlogParamsPage::setScrollPosition((int)value.getUInt32());
    } else if (operation == DATA_OPERATION_SCROLL_GET_POSITION_INCREMENT) {
        value = 1;
    } else if (operation == DATA_OPERATION_SCROLL_GET_PAGE_SIZE) {
        value = DlogParamsPage::ITEMS_PER_PAGE;
    }
}

// the item can be checked: it is checked already or there is room for one more
// column
void data_dlog_item_is_available(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChannelAddress channelAddress;
        DlogItem item;
        if (DlogParamsPage::findItem(widgetCursor.cursor, channelAddress, item)) {
            auto &parameters = DlogParamsPage::g_parameters;
            value = parameters.findDlogItem(item) != -1 || parameters.numDlogItems < MAX_NUM_OF_Y_AXES;
        } else {
            value = 0;
        }
    }
}

void data_dlog_item_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChannelAddress channelAddress;
        DlogItem item;
        if (DlogParamsPage::findItem(widgetCursor.cursor, channelAddress, item)) {
            value = DlogParamsPage::g_parameters.findDlogItem(item) != -1;
        } else {
            value = 0;
        }
    }
}

void data_dlog_item_channel(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChannelAddress channelAddress;
        DlogItem item;
        if (DlogParamsPage::findItem(widgetCursor.cursor, channelAddress, item)) {
            // "<slot number><channel number, 2 digits>", e.g. 101, "BB3+" for
            // BB3+ itself
            static char text[16];
            if (channelAddress.slotIndex == DlogItem::SLOT_BB3) {
                stringCopy(text, sizeof(text), bb3_fields::getLabel());
            } else {
                snprintf(text, sizeof(text), "%d%02d", channelAddress.slotIndex + 1, channelAddress.channelIndex + 1);
            }
            value = text;
        }
    }
}

// The label of the item with the user's label of its channel before it,
// "CH1 U", unless the item label starts with it ("AIN1", "DIN3").
void data_dlog_item_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChannelAddress channelAddress;
        DlogItem item;
        if (DlogParamsPage::findItem(widgetCursor.cursor, channelAddress, item)) {
            char itemLabel[ITEM_LABEL_SIZE];
            getItemLabel(item, itemLabel, sizeof(itemLabel));
            const char *channelLabel = channelAddress.slotIndex == DlogItem::SLOT_BB3 ?
                bb3_fields::getChannelLabel(channelAddress.channelIndex) : labels_and_colors::getChannelLabelOrDefault(channelAddress);
            size_t channelLabelLength = strlen(channelLabel);
            static char text[64];
            if (channelLabelLength == 0 || strncicmp(itemLabel, channelLabel, (int)channelLabelLength) == 0) {
                stringCopy(text, sizeof(text), itemLabel);
            } else {
                snprintf(text, sizeof(text), "%s %s", channelLabel, itemLabel);
            }
            value = text;
        }
    }
}

// "<number of columns> / 32"
void data_dlog_items_count(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[16];
        snprintf(text, sizeof(text), "%d / %d", DlogParamsPage::g_parameters.numDlogItems, MAX_NUM_OF_Y_AXES);
        value = text;
    }
}

void action_dlog_item_toggle() {
    ChannelAddress channelAddress;
    DlogItem item;
    if (DlogParamsPage::findItem(getFoundWidgetAtDown().cursor, channelAddress, item)) {
        DlogParamsPage::g_parameters.toggleDlogItem(item);
    }
}

void action_dlog_toggle() {
    if (gui::getActivePageId() == PAGE_ID_DLOG_PARAMS) {
        g_dlogParamsPage.start();
    } else {
        dlog_record::abort();
    }
}

// the Trigger dropdown of the page; its options (TRIGGER_SOURCES of the
// project) are in the order of trigger::Source
void data_dlog_trigger_source(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)DlogParamsPage::g_parameters.triggerSource;
    } else if (operation == DATA_OPERATION_SET) {
        int source = value.getInt();
        if (source >= trigger::SOURCE_BUS && source <= trigger::SOURCE_PIN3) {
            DlogParamsPage::g_parameters.triggerSource = (trigger::Source)source;
        }
    }
}

void action_show_dlog_params() {
    pushPage(PAGE_ID_DLOG_PARAMS);
}

void action_dlog_edit_name() {
    DlogParamsPage::editName();
}

} // namespace gui
} // namespace eez
