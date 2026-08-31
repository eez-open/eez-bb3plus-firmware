/*
* EEZ PSU Firmware
* Copyright (C) 2018-present, Envox d.o.o.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.

* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.

* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// The page with the parameters of a recording (Start Rec. in the main menu), the
// recording itself is in dlog_record.cpp.

#include <eez/conf-internal.h>

#include <string.h>
#include <stdio.h>

#include <bb3/system.h>
#include <bb3/hmi.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/dlog_view.h>
#include <bb3/psu/dlog_record.h>
#include <bb3/psu/scpi/psu.h>
#include <bb3/psu/gui/psu.h>

#include <eez/gui/gui.h>

#include <eez/fs/fs.h>

#include <bb3/gui/document.h>

namespace eez {

using namespace scpi;

namespace psu {
namespace dlog_record {

using dlog_view::Parameters;

class DlogParamsPage : public SetPage {
public:
    static Parameters g_parameters;
    static const int ITEMS_PER_PAGE = 6;
    static int g_scrollPosition;

    void pageAlloc() {
        g_numDlogResources = countDlogResources();

        memcpy(&g_parameters, &dlog_record::g_recordingParameters, sizeof(Parameters));
        memcpy(&g_parametersOrig, &dlog_record::g_recordingParameters, sizeof(Parameters));
    }

    int getDirty() {
        return memcmp(&g_parameters, &g_parametersOrig, sizeof(Parameters)) != 0;
    }

    void set() {
        gui::popPage();

        memcpy(&dlog_record::g_recordingParameters, &DlogParamsPage::g_parameters, sizeof(DlogParamsPage::g_parameters));
    }

    void start() {
        char filePath[MAX_PATH_LENGTH + 1];

        int n;

        if (isStringEmpty(DlogParamsPage::g_parameters.filePath)) {
            uint8_t year, month, day, hour, minute, second;
            datetime::getDateTime(year, month, day, hour, minute, second);

            if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_24) {
                n = snprintf(filePath, sizeof(filePath), "%s/%s%02d_%02d_%02d-%02d_%02d_%02d.dlog",
                    RECORDINGS_DIR,
                    DlogParamsPage::g_parameters.filePath,
                    (int)day, (int)month, (int)year,
                    (int)hour, (int)minute, (int)second);
            } else if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_MDY_24) {
                n = snprintf(filePath, sizeof(filePath), "%s/%s%02d_%02d_%02d-%02d_%02d_%02d.dlog",
                    RECORDINGS_DIR,
                    DlogParamsPage::g_parameters.filePath,
                    (int)month, (int)day, (int)year,
                    (int)hour, (int)minute, (int)second);
            } else if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_12) {
                bool am;
                datetime::convertTime24to12(hour, am);
                n = snprintf(filePath, sizeof(filePath), "%s/%s%02d_%02d_%02d-%02d_%02d_%02d_%s.dlog",
                    RECORDINGS_DIR,
                    DlogParamsPage::g_parameters.filePath,
                    (int)day, (int)month, (int)year,
                    (int)hour, (int)minute, (int)second, am ? "AM" : "PM");
            } else {
				// persist_conf::devConf.dateTimeFormat == datetime::FORMAT_MDY_12
                bool am;
                datetime::convertTime24to12(hour, am);
                n = snprintf(filePath, sizeof(filePath), "%s/%s%02d_%02d_%02d-%02d_%02d_%02d_%s.dlog",
                    RECORDINGS_DIR,
                    DlogParamsPage::g_parameters.filePath,
                    (int)month, (int)day, (int)year,
                    (int)hour, (int)minute, (int)second, am ? "AM" : "PM");
            }
        } else {
            n = snprintf(filePath, sizeof(filePath), "%s/%s.dlog", RECORDINGS_DIR, DlogParamsPage::g_parameters.filePath);
        }

        if (n >= MAX_PATH_LENGTH + 1) {
            psu::gui::g_psuAppContext.errorMessage("File name too big!");
            return;
        }

        gui::popPage();

        DlogParamsPage::g_parameters.comment[0] = 0;
        DlogParamsPage::g_parameters.xAxis.label[0] = 0;
        for (int i = 0; i < DlogParamsPage::g_parameters.numYAxes; i++) {
            DlogParamsPage::g_parameters.yAxes[i].label[0] = 0;
        }

        memcpy(&dlog_record::g_recordingParameters, &DlogParamsPage::g_parameters, sizeof(DlogParamsPage::g_parameters));

        stringCopy(dlog_record::g_recordingParameters.filePath, sizeof(dlog_record::g_recordingParameters.filePath), filePath);

        dlog_record::toggleStart();
    }

    static void setScrollPosition(int scrollPosition) {
        if (g_numDlogResources <= ITEMS_PER_PAGE) {
            return;
        }

        if (scrollPosition < 0) {
            scrollPosition = 0;
        } else if (scrollPosition > g_numDlogResources - ITEMS_PER_PAGE) {
            scrollPosition = g_numDlogResources - ITEMS_PER_PAGE;
        }
        
        if (scrollPosition != DlogParamsPage::g_scrollPosition) {
            DlogParamsPage::g_scrollPosition = scrollPosition;
            refreshScreen();
        }
	}

    void onEncoder(int counter) {
#if defined(EEZ_PLATFORM_SIMULATOR)
        counter = -counter;
#endif
        setScrollPosition(g_scrollPosition + counter);
    }

    static int getNumDlogResources() {
        if (g_numDlogResources == -1) {
            g_numDlogResources = countDlogResources();
        }
        return g_numDlogResources;
    }

    static bool findResource(int absoluteResourceIndex, int &slotIndex, int &subchannelIndex, int &resourceIndex) {
        int index = 0;
        for (slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            int numSubchannels = channel_dispatcher::getNumSubchannels(slotIndex);
            for (subchannelIndex = 0; subchannelIndex < numSubchannels; subchannelIndex++) {
                int numResources = getNumResources(ChannelAddress{slotIndex, subchannelIndex});
                for (resourceIndex = 0; resourceIndex < numResources; resourceIndex++) {
                    if (index == absoluteResourceIndex) {
                        return true;
                    }
                    index++;
                }
            }
        }

        return false;
    }

    static void editFileName() {
        psu::gui::startTextKeypad(0, DlogParamsPage::g_parameters.filePath, 0, MAX_PATH_LENGTH, false, onSetFileName, 0);
    }

    static void selectTriggerSource() {
        psu::gui::pushSelectFromEnumPage(ENUM_DEFINITION_TRIGGER_SOURCE, g_parameters.triggerSource, 0, onSelectTriggerSource);
    }

private:
    static Parameters g_parametersOrig;
    static int g_numDlogResources;

    static int countDlogResources() {
        int count = 0;
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            int numSubchannels = channel_dispatcher::getNumSubchannels(slotIndex);
            for (int subchannelIndex = 0; subchannelIndex < numSubchannels; subchannelIndex++) {
                count += getNumResources(ChannelAddress{slotIndex, subchannelIndex});
            }
        }
        return count;
    }

    static void onSetFileName(char *value) {
        psu::gui::popPage();
        stringCopy(g_parameters.filePath, sizeof(g_parameters.filePath), value);
    }

    static void onSelectTriggerSource(uint16_t value) {
        psu::gui::popPage();
        g_parameters.triggerSource = (trigger::Source)value;
    }

};

Parameters DlogParamsPage::g_parameters;
Parameters DlogParamsPage::g_parametersOrig;
int DlogParamsPage::g_numDlogResources = -1;
int DlogParamsPage::g_scrollPosition;

static DlogParamsPage g_dlogParamsPage;

SetPage *getParamsPage() {
    return &g_dlogParamsPage;
}

} // namespace dlog_record
} // namespace psu

namespace gui {

using namespace psu;
using namespace psu::gui;
using namespace dlog_record;
using namespace dlog_view;

void data_dlog_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = dlog_record::getState();
    }
}

void data_dlog_toggle_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
    	if (DlogParamsPage::getNumDlogResources() == 0) {
            value = 5;
        } else if (dlog_record::isInStateTransition()) {
    		value = 4;
    	} else if (dlog_record::isIdle()) {
            value = 0;
        } else if (dlog_record::isExecuting()) {
            value = 1;
        } else if (dlog_record::isInitiated() && dlog_record::g_recordingParameters.triggerSource == trigger::SOURCE_MANUAL) {
            value = 2;
        } else {
            value = 3;
        }
    }
}

void data_dlog_period(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(DlogParamsPage::g_parameters.period, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(dlog_record::getMinPeriod(), UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(MIN(DlogParamsPage::g_parameters.duration, PERIOD_MAX), UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_parameters.period = value.getFloat();
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Period";
    }
}

void data_dlog_frequency(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(1.0f / DlogParamsPage::g_parameters.period, UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_HERTZ;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(1.0f / MIN(DlogParamsPage::g_parameters.duration, PERIOD_MAX), UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(128000.0f, UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_parameters.period = 1.0f / value.getFloat();
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Frequency";
    }
}

void data_dlog_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(DlogParamsPage::g_parameters.duration, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(MAX(DURATION_MIN, DlogParamsPage::g_parameters.period), UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(INFINITY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        DlogParamsPage::g_parameters.duration = value.getFloat();
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Duration";
    }
}

void data_dlog_file_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = *DlogParamsPage::g_parameters.filePath ? DlogParamsPage::g_parameters.filePath : "<time>";
    }
}

void data_dlog_start_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = checkDlogParameters(DlogParamsPage::g_parameters, true, false) == SCPI_RES_OK ? 1 : 0;
    }
}

void data_dlog_items(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_COUNT) {
        value = DlogParamsPage::getNumDlogResources();
    } else if (operation == DATA_OPERATION_SELECT) {
        int slotIndex;
        int subchannelIndex;
        int resourceIndex;
        if (DlogParamsPage::findResource(cursor, slotIndex, subchannelIndex, resourceIndex)) {
            value.type = VALUE_TYPE_CHANNEL_ID;
            value.pairOfUint16Value.first = slotIndex;
            value.pairOfUint16Value.second = subchannelIndex;
            
            hmi::g_selectedSlotIndex = slotIndex;
            hmi::g_selectedSubchannelIndex = subchannelIndex;
        }
    } else if (operation == DATA_OPERATION_DESELECT) {
        if (value.getType() == VALUE_TYPE_CHANNEL_ID) {
            hmi::g_selectedSlotIndex = value.pairOfUint16Value.first;
            hmi::g_selectedSubchannelIndex = value.pairOfUint16Value.second;
        }
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(DlogParamsPage::getNumDlogResources(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(DlogParamsPage::g_scrollPosition, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
        DlogParamsPage::setScrollPosition((int)value.getUInt32());
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION_INCREMENT) {
        value = 1;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = DlogParamsPage::ITEMS_PER_PAGE;
    }
}

void data_dlog_item_is_available(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int slotIndex;
        int subchannelIndex;
        int resourceIndex;
        if (DlogParamsPage::findResource(cursor, slotIndex, subchannelIndex, resourceIndex)) {
            value = DlogParamsPage::g_parameters.isDlogItemAvailable(ChannelAddress{(uint8_t)slotIndex, (uint8_t)subchannelIndex}, resourceIndex);
        } else {
            value = 0;
        }
    }
}

void data_dlog_item_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int slotIndex;
        int subchannelIndex;
        int resourceIndex;
        if (DlogParamsPage::findResource(cursor, slotIndex, subchannelIndex, resourceIndex)) {
            bool enabled = DlogParamsPage::g_parameters.isDlogItemEnabled(ChannelAddress{(uint8_t)slotIndex, (uint8_t)subchannelIndex}, resourceIndex);
            if (!enabled && DlogParamsPage::g_parameters.numDlogItems >= MAX_NUM_OF_Y_AXES) {
                value = 0;
            } else {
                value = enabled;
            }
        } else {
            value = 0;
        }
    }
}

void data_dlog_item_channel(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int slotIndex;
        int subchannelIndex;
        int resourceIndex;
        if (DlogParamsPage::findResource(cursor, slotIndex, subchannelIndex, resourceIndex)) {
            value.type = VALUE_TYPE_CHANNEL_ID;
            value.pairOfUint16Value.first = slotIndex;
            value.pairOfUint16Value.second = subchannelIndex;
        }
    }
}

void data_dlog_item_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int slotIndex;
        int subchannelIndex;
        int resourceIndex;
        if (DlogParamsPage::findResource(cursor, slotIndex, subchannelIndex, resourceIndex)) {
            value = getResourceLabel(ChannelAddress{slotIndex, subchannelIndex}, resourceIndex);
        }
    }
}

void action_dlog_item_toggle() {
    int slotIndex;
    int subchannelIndex;
    int resourceIndex;
    if (DlogParamsPage::findResource(getFoundWidgetAtDown().cursor, slotIndex, subchannelIndex, resourceIndex)) {
        DlogParamsPage::g_parameters.enableDlogItem(ChannelAddress{(uint8_t)slotIndex, (uint8_t)subchannelIndex}, resourceIndex,
            !DlogParamsPage::g_parameters.isDlogItemEnabled(ChannelAddress{(uint8_t)slotIndex, (uint8_t)subchannelIndex}, resourceIndex));
    }
}

void action_dlog_toggle() {
    if (psu::gui::isPageOnStack(PAGE_ID_DLOG_PARAMS)) {
        g_dlogParamsPage.start();
    } else {
        toggleStop();
    }
}

void data_dlog_trigger_source(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeEnumDefinitionValue(DlogParamsPage::g_parameters.triggerSource, ENUM_DEFINITION_TRIGGER_SOURCE);
    }
}

void action_dlog_trigger_select_source() {
    DlogParamsPage::selectTriggerSource();
}

void action_show_dlog_params() {
    pushPage(PAGE_ID_DLOG_PARAMS);
}

void action_dlog_edit_file_name() {
    DlogParamsPage::editFileName();
}

} // namespace gui
} // namespace eez
