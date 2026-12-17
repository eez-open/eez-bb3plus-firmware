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

#include <vector>

#include <eez/flow/flow_defs_v3.h>

#include <bb3/module/module.h>
#include <bb3/hmi.h>
#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/labels-and-colors/labels-and-colors-gui.h>

using namespace eez::labels_and_colors;

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

static_assert(CHANNEL_LABEL_MAX_LENGTH <= POWER_CHANNEL_LABEL_MAX_LENGTH, "the channel label doesn't fit");

struct ChannelLabelAndColor {
    int channelIndex;
    char label[POWER_CHANNEL_LABEL_MAX_LENGTH + 1];
    uint8_t color;
    char labelOrig[POWER_CHANNEL_LABEL_MAX_LENGTH + 1];
    uint8_t colorOrig;
    ChannelLabelAndColor *next;
};

struct SlotLabelAndColor {
    char label[SLOT_LABEL_MAX_LENGTH + 1];
    uint8_t color;
    char labelOrig[SLOT_LABEL_MAX_LENGTH + 1];
    uint8_t colorOrig;
    ChannelLabelAndColor* first;
};

// the labels and the colors edited on the page (see readSettings)
static SlotLabelAndColor g_slotLabelsAndColors[NUM_SLOTS];
static std::vector<ChannelLabelAndColor> g_channelLabelsAndColors;

SlotLabelAndColor *getSlotLabelAndColor(int slotIndex) {
    return g_slotLabelsAndColors + slotIndex;
}

ChannelLabelAndColor *getChannelLabelAndColor(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int channelIndex = channelAddress.channelIndex;
    SlotLabelAndColor *slotLabelAndColors = getSlotLabelAndColor(slotIndex);
    for (ChannelLabelAndColor *p = slotLabelAndColors->first; p; p = p->next) {
        if (p->channelIndex == channelIndex) {
            return p;
        }
    }
    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////

int LabelsAndColorsPage::g_colorIndex;
uint16_t LabelsAndColorsPage::g_colorDataId;

const char *LabelsAndColorsPage::getEditedSlotLabelOrDefault(int slotIndex) {
    const char *label = getSlotLabelAndColor(slotIndex)->label;
    return *label ? label : getSlotDefaultLabel(slotIndex);
}

void LabelsAndColorsPage::setEditedSlotLabel(int slotIndex, const char *label) {
    stringCopy(getSlotLabelAndColor(slotIndex)->label, SLOT_LABEL_MAX_LENGTH + 1, label);
}

bool LabelsAndColorsPage::isEditedSlotLabelModified(int slotIndex) {
    return *getSlotLabelAndColor(slotIndex)->label;
}

uint8_t LabelsAndColorsPage::getEditedSlotColor(int slotIndex) {
    return getSlotLabelAndColor(slotIndex)->color;
}

void LabelsAndColorsPage::setEditedSlotColor(int slotIndex, uint8_t color) {
    getSlotLabelAndColor(slotIndex)->color = color;
}

bool LabelsAndColorsPage::isEditedSlotColorModified(int slotIndex) {
    return getSlotLabelAndColor(slotIndex)->color != 0;
}

int LabelsAndColorsPage::getEditedSlotColorOffset(int slotIndex) {
    return labels_and_colors::getSlotColorOffset(slotIndex, getEditedSlotColor(slotIndex));
}

const char *LabelsAndColorsPage::getEditedChannelLabel(ChannelAddress channelAddress) {
    ChannelLabelAndColor *channelLabelAndColor = getChannelLabelAndColor(channelAddress);
    return channelLabelAndColor ? channelLabelAndColor->label : "";
}

const char *LabelsAndColorsPage::getEditedChannelLabelOrDefault(ChannelAddress channelAddress) {
    const char *label = getEditedChannelLabel(channelAddress);
    return *label ? label : getChannelDefaultLabel(channelAddress);
}

void LabelsAndColorsPage::setEditedChannelLabel(ChannelAddress channelAddress, const char *label) {
    ChannelLabelAndColor *channelLabelAndColor = getChannelLabelAndColor(channelAddress);
    if (channelLabelAndColor) {
        auto labelMaxLength = getChannelLabelMaxLength(channelAddress);
        stringCopy(channelLabelAndColor->label, labelMaxLength + 1, label);
    }
}

uint8_t LabelsAndColorsPage::getEditedChannelColor(ChannelAddress channelAddress) {
    ChannelLabelAndColor *channelLabelAndColor = getChannelLabelAndColor(channelAddress);
    return channelLabelAndColor ? channelLabelAndColor->color : 0;
}

void LabelsAndColorsPage::setEditedChannelColor(ChannelAddress channelAddress, uint8_t color) {
    ChannelLabelAndColor *channelLabelAndColor = getChannelLabelAndColor(channelAddress);
    if (channelLabelAndColor) {
        channelLabelAndColor->color = color;
    }
}

void LabelsAndColorsPage::readSettings() {
    size_t numChannelsInAllSlots = 0;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        numChannelsInAllSlots += g_slots[slotIndex]->numChannels;
    }
    g_channelLabelsAndColors.resize(numChannelsInAllSlots);
    ChannelLabelAndColor *channelLabelAndColors = g_channelLabelsAndColors.data();

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        SlotLabelAndColor &slot = g_slotLabelsAndColors[slotIndex];
        stringCopy(slot.label, sizeof(slot.label), labels_and_colors::getSlotLabel(slotIndex));
        stringCopy(slot.labelOrig, sizeof(slot.labelOrig), slot.label);
        slot.color = slot.colorOrig = labels_and_colors::getSlotColor(slotIndex);

        auto numChannels = (int)g_slots[slotIndex]->numChannels;
        if (numChannels > 0) {
            g_slotLabelsAndColors[slotIndex].first = channelLabelAndColors;

            for (int channelIndex = 0; channelIndex < numChannels; channelIndex++) {
                channelLabelAndColors->channelIndex = channelIndex;

                ChannelAddress channelAddress(slotIndex, channelIndex);
                auto labelMaxLength = getChannelLabelMaxLength(channelAddress);

                stringCopy(channelLabelAndColors->label, labelMaxLength + 1, labels_and_colors::getChannelLabel(channelAddress));
                stringCopy(channelLabelAndColors->labelOrig, sizeof(channelLabelAndColors->labelOrig), channelLabelAndColors->label);
                channelLabelAndColors->color = channelLabelAndColors->colorOrig = labels_and_colors::getChannelColor(channelAddress);

                if (channelIndex < numChannels - 1) {
                    channelLabelAndColors->next = channelLabelAndColors + 1;
                } else {
                    channelLabelAndColors->next = nullptr;
                }

                channelLabelAndColors++;
            }
        } else {
            g_slotLabelsAndColors[slotIndex].first = 0;
        }
    }
}

int LabelsAndColorsPage::getDirty() {
    for (const SlotLabelAndColor &slot : g_slotLabelsAndColors) {
        if (strcmp(slot.label, slot.labelOrig) != 0 || slot.color != slot.colorOrig) {
            return 1;
        }

        for (ChannelLabelAndColor *p = slot.first; p; p = p->next) {
            if (strcmp(p->label, p->labelOrig) != 0 || p->color != p->colorOrig) {
                return 1;
            }
        }
    }

    return 0;
}

// only what the user changed is set
void LabelsAndColorsPage::set() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        const SlotLabelAndColor &slot = g_slotLabelsAndColors[slotIndex];

        if (strcmp(slot.label, slot.labelOrig) != 0) {
            labels_and_colors::setSlotLabel(slotIndex, slot.label);
        }

        if (slot.color != slot.colorOrig) {
            labels_and_colors::setSlotColor(slotIndex, slot.color);
        }

        for (ChannelLabelAndColor *p = slot.first; p; p = p->next) {
            ChannelAddress channelAddress(slotIndex, p->channelIndex);

            if (strcmp(p->label, p->labelOrig) != 0) {
                labels_and_colors::setChannelLabel(channelAddress, p->label);
            }

            if (p->color != p->colorOrig) {
                labels_and_colors::setChannelColor(channelAddress, p->color);
            }
        }
    }

    popPage();
}

// The list of all the slots on the page scrolls by touch. Its position is
// kept here, in memory only, so the page shows the same slots again after a
// keypad or the color picker over it closed (the widget state of the list is
// made again then).

// the views of the slots that fit in the list
static const int SLOTS_PER_PAGE = 3;

static int g_slotsScrollPosition;

static int getSlotsScrollPosition() {
    int maxPosition = NUM_SLOTS - SLOTS_PER_PAGE;
    return g_slotsScrollPosition < 0 ? 0 : g_slotsScrollPosition > maxPosition ? maxPosition : g_slotsScrollPosition;
}

static Value getSlotsScrollbarStateElement(uint32_t field) {
    switch (field) {
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_NUM_ITEMS: return NUM_SLOTS;
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_ITEMS_PER_PAGE: return SLOTS_PER_PAGE;
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION_INCREMENT: return 1;
    case flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION: return getSlotsScrollPosition();
    }
    return Value();
}

static void setSlotsScrollbarStateElement(uint32_t field, const Value &value) {
    if (field == flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION) {
        g_slotsScrollPosition = value.toInt32();
    }
}

static const DynamicArrayValue g_slotsScrollbarState = {
    flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_NUM_FIELDS, flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE,
    getSlotsScrollbarStateElement, setSlotsScrollbarStateElement
};

// the data of the slot list (as slots_scrollbar_state of the main page)
void data_labels_and_colors_scrollbar_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value::makeDynamicArray(&g_slotsScrollbarState);
    } else if (operation == DATA_OPERATION_COUNT) {
        value = NUM_SLOTS;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(NUM_SLOTS, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = Value(SLOTS_PER_PAGE, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION_INCREMENT) {
        value = Value(1, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(getSlotsScrollPosition(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
        g_slotsScrollPosition = value.toInt32();
    }
}

// the view of the slot of the list item
void data_slot_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int slotIndex = widgetCursor.iterators[0];
        value = g_slots[slotIndex]->getLabelsAndColorsPageId();
    }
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
        value = LabelsAndColorsPage::isEditedSlotColorModified(hmi::g_selectedSlotIndex);
    }
}

void action_show_labels_and_colors() {
    pushPage(PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS);
}

void onSetSlotLabel(char *value) {
    LabelsAndColorsPage::setEditedSlotLabel(hmi::g_selectedSlotIndex, value);
    popPage();
}

void onSetSlotDefaultLabel() {
    LabelsAndColorsPage::setEditedSlotLabel(hmi::g_selectedSlotIndex, "");
    popPage();
}

void action_change_slot_label() {
    hmi::selectSlot(getFoundWidgetAtDown().cursor);
    startTextKeypad(0,
        LabelsAndColorsPage::getEditedSlotLabelOrDefault(hmi::g_selectedSlotIndex), 1, SLOT_LABEL_MAX_LENGTH, false,
        onSetSlotLabel, popPage,
        LabelsAndColorsPage::isEditedSlotLabelModified(hmi::g_selectedSlotIndex) ? onSetSlotDefaultLabel : nullptr);
}

void action_show_slot_color_picker() {
    hmi::selectSlot(getFoundWidgetAtDown().cursor);
	LabelsAndColorsPage::g_colorDataId = COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR;
    pushPage(PAGE_ID_COLOR_PICKER);
}

void action_pick_color() {
    LabelsAndColorsPage::setEditedSlotColor(hmi::g_selectedSlotIndex, 1 + getFoundWidgetAtDown().cursor);
    popPage();
}

void action_pick_default_color() {
    LabelsAndColorsPage::setEditedSlotColor(hmi::g_selectedSlotIndex, 0);
    popPage();
}

} // namespace gui
} // namespace eez
