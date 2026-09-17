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

#include <bb3/module/module.h>
#include <bb3/hmi.h>
#include <bb3/memory.h>
#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/labels-and-colors/labels-and-colors-gui.h>

using namespace eez::labels_and_colors;

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

struct ChannelLabelAndColor {
    int subchannelIndex;
    char *label;
    uint8_t color;
    ChannelLabelAndColor *next;
};

struct SlotLabelAndColor {
    char label[SLOT_LABEL_MAX_LENGTH + 1];
    uint8_t color;
    ChannelLabelAndColor* first;
};

#define SLOT_LABEL_AND_COLORS_BUFFER ((SlotLabelAndColor *)FILE_VIEW_BUFFER)

SlotLabelAndColor *getSlotLabelAndColor(int slotIndex) {
    return SLOT_LABEL_AND_COLORS_BUFFER + slotIndex;
}

ChannelLabelAndColor *getChannelLabelAndColor(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    SlotLabelAndColor *slotLabelAndColors = getSlotLabelAndColor(slotIndex);
    for (ChannelLabelAndColor *p = slotLabelAndColors->first; p; p = p->next) {
        if (p->subchannelIndex == subchannelIndex) {
            return p;
        }
    }
    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////

int LabelsAndColorsPage::g_colorIndex;
uint16_t LabelsAndColorsPage::g_colorDataId;

const char *LabelsAndColorsPage::getSlotLabelOrDefault(int slotIndex) {
    const char *label = getSlotLabelAndColor(slotIndex)->label;
    return *label ? label : getSlotDefaultLabel(slotIndex);
}

void LabelsAndColorsPage::setSlotLabel(int slotIndex, const char *label) {
    stringCopy(getSlotLabelAndColor(slotIndex)->label, SLOT_LABEL_MAX_LENGTH + 1, label);
}

bool LabelsAndColorsPage::isSlotLabelModified(int slotIndex) {
    return *getSlotLabelAndColor(slotIndex)->label;
}

uint8_t LabelsAndColorsPage::getSlotColor(int slotIndex) {
    return getSlotLabelAndColor(slotIndex)->color;
}

void LabelsAndColorsPage::setSlotColor(int slotIndex, uint8_t color) {
    getSlotLabelAndColor(slotIndex)->color = color;
}

bool LabelsAndColorsPage::isSlotColorModified(int slotIndex) {
    return getSlotLabelAndColor(slotIndex)->color != 0;
}

int LabelsAndColorsPage::getSlotColorOffset(int slotIndex) {
    return labels_and_colors::getSlotColorOffset(slotIndex, getSlotColor(slotIndex));
}

const char *LabelsAndColorsPage::getChannelLabel(ChannelAddress channelAddress) {
    return getChannelLabelAndColor(channelAddress)->label;
}

const char *LabelsAndColorsPage::getChannelLabelOrDefault(ChannelAddress channelAddress) {
    const char *label = getChannelLabelAndColor(channelAddress)->label;
    return *label ? label : getChannelDefaultLabel(channelAddress);
}

void LabelsAndColorsPage::setChannelLabel(ChannelAddress channelAddress, const char *label) {
    auto labelMaxLength = getChannelLabelMaxLength(channelAddress);
    memcpy(getChannelLabelAndColor(channelAddress)->label, label, labelMaxLength + 1);
}

uint8_t LabelsAndColorsPage::getChannelColor(ChannelAddress channelAddress) {
    return getChannelLabelAndColor(channelAddress)->color;
}

void LabelsAndColorsPage::setChannelColor(ChannelAddress channelAddress, uint8_t color) {
    getChannelLabelAndColor(channelAddress)->color = color;
}

// The page methods of the same names (getSlotColor, setChannelLabel, ...) work
// on the copies, so the store functions are called as labels_and_colors::.
void LabelsAndColorsPage::pageAlloc() {
    ChannelLabelAndColor *channelLabelAndColors = (ChannelLabelAndColor *)(FILE_VIEW_BUFFER + NUM_SLOTS * sizeof(SlotLabelAndColor));

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        stringCopy(SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].label, SLOT_LABEL_MAX_LENGTH + 1, labels_and_colors::getSlotLabel(slotIndex));
        SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].color = labels_and_colors::getSlotColor(slotIndex);
        SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].first = channelLabelAndColors;

        auto numChannels = g_slots[slotIndex]->getNumSubchannels();
        if (numChannels > 0) {
            SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].first = channelLabelAndColors;

            for (int relativeChannelIndex = 0; relativeChannelIndex < numChannels; relativeChannelIndex++) {
                int subchannelIndex = g_slots[slotIndex]->getSubchannelIndexFromRelativeChannelIndex(relativeChannelIndex);
                channelLabelAndColors->subchannelIndex = subchannelIndex;

                ChannelAddress channelAddress(slotIndex, subchannelIndex);
                auto labelMaxLength = getChannelLabelMaxLength(channelAddress);

                channelLabelAndColors->label = (char *)(channelLabelAndColors + 1);
                memcpy(channelLabelAndColors->label, labels_and_colors::getChannelLabel(channelAddress), labelMaxLength + 1);
                channelLabelAndColors->color = labels_and_colors::getChannelColor(channelAddress);

                ChannelLabelAndColor *next = (ChannelLabelAndColor *)((uint8_t *)(channelLabelAndColors + 1) + (((labelMaxLength + 1) + 3) / 4) * 4);

                if (relativeChannelIndex < numChannels - 1) {
                    channelLabelAndColors->next = next;
                } else {
                    channelLabelAndColors->next = 0;
                }

                channelLabelAndColors = next;
            }
        } else {
            SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].first = 0;
        }
    }
}

int LabelsAndColorsPage::getDirty() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (strcmp(SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].label, labels_and_colors::getSlotLabel(slotIndex)) != 0) {
            return 1;
        }

        if (SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].color != labels_and_colors::getSlotColor(slotIndex)) {
            return 1;
        }

        for (ChannelLabelAndColor *p = SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].first; p; p = p->next) {
            ChannelLabelAndColor &channelLabelAndColors = *p;
            ChannelAddress channelAddress(slotIndex, channelLabelAndColors.subchannelIndex);

            auto labelMaxLength = getChannelLabelMaxLength(channelAddress);

            if (memcmp(channelLabelAndColors.label, labels_and_colors::getChannelLabel(channelAddress), labelMaxLength) != 0) {
                return 1;
            }

            if (channelLabelAndColors.color != labels_and_colors::getChannelColor(channelAddress)) {
                return 1;
            }
         }
    }

    return 0;
}

void LabelsAndColorsPage::set() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (strcmp(SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].label, labels_and_colors::getSlotLabel(slotIndex)) != 0) {
            labels_and_colors::setSlotLabel(slotIndex, SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].label);
        }

        if (SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].color != labels_and_colors::getSlotColor(slotIndex)) {
            labels_and_colors::setSlotColor(slotIndex, SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].color);
        }

        for (ChannelLabelAndColor *p = SLOT_LABEL_AND_COLORS_BUFFER[slotIndex].first; p; p = p->next) {
            ChannelLabelAndColor &channelLabelAndColors = *p;
            ChannelAddress channelAddress(slotIndex, channelLabelAndColors.subchannelIndex);

            auto labelMaxLength = getChannelLabelMaxLength(channelAddress);

            if (memcmp(channelLabelAndColors.label, labels_and_colors::getChannelLabel(channelAddress), labelMaxLength) != 0) {
                labels_and_colors::setChannelLabel(channelAddress, channelLabelAndColors.label);
            }

            if (channelLabelAndColors.color != labels_and_colors::getChannelColor(channelAddress)) {
                labels_and_colors::setChannelColor(channelAddress, channelLabelAndColors.color);
            }
        }
    }

    popPage();
}

void data_slot_labels_and_colors_view(int slotIndex, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_slots[slotIndex]->getLabelsAndColorsPageId();
    }
}

void data_slot1_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    data_slot_labels_and_colors_view(0, operation, widgetCursor, value);
}

void data_slot2_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    data_slot_labels_and_colors_view(1, operation, widgetCursor, value);
}

void data_slot3_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    data_slot_labels_and_colors_view(2, operation, widgetCursor, value);
}

void data_colors(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)labels_and_colors::NUM_COLORS;
    } else if (operation == DATA_OPERATION_SELECT) {
        value = LabelsAndColorsPage::g_colorIndex;
        LabelsAndColorsPage::g_colorIndex = cursor;
    } else if (operation == DATA_OPERATION_DESELECT) {
        LabelsAndColorsPage::g_colorIndex = value.getInt();
    }
}

void data_color_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = (eez::gui::g_hooks.transformColor(LabelsAndColorsPage::g_colorDataId) - COLOR_ID_CHANNEL1) == cursor;
    }
}

void data_labels_and_colors_is_color_modified(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = LabelsAndColorsPage::isSlotColorModified(hmi::g_selectedSlotIndex);
    }
}

void action_show_labels_and_colors() {
    pushPage(PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS);
}

void onSetSlotLabel(char *value) {
    LabelsAndColorsPage::setSlotLabel(hmi::g_selectedSlotIndex, value);
    popPage();
}

void onSetSlotDefaultLabel() {
    LabelsAndColorsPage::setSlotLabel(hmi::g_selectedSlotIndex, "");
    popPage();
}

void action_change_slot_label() {
    hmi::selectSlot(getFoundWidgetAtDown().cursor);
    startTextKeypad(0,
        LabelsAndColorsPage::getSlotLabelOrDefault(hmi::g_selectedSlotIndex), 1, SLOT_LABEL_MAX_LENGTH, false,
        onSetSlotLabel, popPage,
        LabelsAndColorsPage::isSlotLabelModified(hmi::g_selectedSlotIndex) ? onSetSlotDefaultLabel : nullptr);
}

void action_show_slot_color_picker() {
    hmi::selectSlot(getFoundWidgetAtDown().cursor);
	LabelsAndColorsPage::g_colorDataId = COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR;
    pushPage(PAGE_ID_COLOR_PICKER);
}

void action_pick_color() {
    LabelsAndColorsPage::setSlotColor(hmi::g_selectedSlotIndex, 1 + getFoundWidgetAtDown().cursor);
    popPage();
}

void action_pick_default_color() {
    LabelsAndColorsPage::setSlotColor(hmi::g_selectedSlotIndex, 0);
    popPage();
}

} // namespace gui
} // namespace eez
