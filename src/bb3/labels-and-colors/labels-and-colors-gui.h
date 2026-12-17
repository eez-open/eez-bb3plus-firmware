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


#pragma once

#include <bb3/gui/settings_page.h>
#include <bb3/module/module.h>

namespace eez {
namespace gui {

/// The labels and colors page: the user edits copies of the labels and colors
/// (labels-and-colors.h), Set applies them. The Edited methods work on the
/// copies, the labels_and_colors functions on the labels and colors in use.
class LabelsAndColorsPage : public SettingsPage {
public:
    static int g_colorIndex;
	static uint16_t g_colorDataId;

    static const char *getEditedSlotLabelOrDefault(int slotIndex);
    static void setEditedSlotLabel(int slotIndex, const char *label);
    static bool isEditedSlotLabelModified(int slotIndex);
    
    static uint8_t getEditedSlotColor(int slotIndex);
    static void setEditedSlotColor(int slotIndex, uint8_t color);
    static bool isEditedSlotColorModified(int slotIndex);
    // the color offset of the edited slot color (labels_and_colors::getSlotColorOffset)
    static int getEditedSlotColorOffset(int slotIndex);

    // a channel the page has no copy of has the label "" (or the default
    // label) and the color 0, the set methods do nothing for it
    static const char *getEditedChannelLabel(ChannelAddress channelAddress);
    static const char *getEditedChannelLabelOrDefault(ChannelAddress channelAddress);
    static void setEditedChannelLabel(ChannelAddress channelAddress, const char *label);
    
    static uint8_t getEditedChannelColor(ChannelAddress channelAddress);
    static void setEditedChannelColor(ChannelAddress channelAddress, uint8_t color);

    void readSettings() override;

    int getDirty() override;
    void set() override;
};

} // namespace gui
} // namespace eez
