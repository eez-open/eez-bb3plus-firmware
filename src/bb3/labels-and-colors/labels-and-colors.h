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

#include <stddef.h>
#include <stdint.h>

#include <string>

#include <bb3/module/module.h>

namespace eez {

struct Assets;

namespace profile {
class WriteContext;
class ReadContext;
}

/// Labels and colors of the slots and of the module channels, kept by BB3+
/// (in the profile), edited on the labels and colors page
/// (labels-and-colors-gui.cpp) and over SCPI (SYSTem:SLOT:LABel, :COLor,
/// SYSTem:CHANnel:LABel, :COLor, :PIN:LABel). The modules know nothing about
/// them. An empty label means the default one: the module name for a slot,
/// "Ch1" for a power channel (CHn), "AIN1", "DIN", ... for the other module
/// channels (from the channel type) and "DIN1" for a pin of a digital channel.
/// Only the power channels have a color of their own (the slot color for the
/// other channels); 0 is the default color (of CHn, of the slot).
namespace labels_and_colors {

// the colors are 1 .. NUM_COLORS (COLOR_ID_CHANNEL1 .. COLOR_ID_CHANNEL24),
// 0 is the default color
static const uint8_t NUM_COLORS = 24;

static const size_t SLOT_LABEL_MAX_LENGTH = 10;
static const size_t POWER_CHANNEL_LABEL_MAX_LENGTH = 10;
// the other module channels and the pins
static const size_t CHANNEL_LABEL_MAX_LENGTH = 5;

// per slot: the labels of this many module channels (by the module channel
// index) and this many pin labels (the pins of the digital channels in order)
static const int MAX_CHANNEL_LABELS = 32;
static const int MAX_PIN_LABELS = 16;

////////////////////////////////////////////////////////////////////////////////
// Slots

const char *getSlotLabel(int slotIndex);
/// The module name and the slot number, e.g. "DCP405+ #1".
const char *getSlotDefaultLabel(int slotIndex);
const char *getSlotLabelOrDefault(int slotIndex);
void setSlotLabel(int slotIndex, const char *label, int length = -1);
uint8_t getSlotColor(int slotIndex);
void setSlotColor(int slotIndex, uint8_t color);

////////////////////////////////////////////////////////////////////////////////
// Module channels. The functions that return an int return
// SCPI_ERROR_NO_ERROR (0) or the SCPI error (SCPI_ERROR_HARDWARE_MISSING: no
// such channel, no color, no such pin).

/// The default labels are made here, not on demand, because they are read from
/// several threads. The default label of the slot from the module name
/// ("None #1", "Unknown #2", "DCP405+ #3"): at boot, when the module of the
/// slot is created, and when the module sent the description of its firmware
/// (Module::setIdentity), also if it is not started.
void onModuleNameChanged(int slotIndex);
/// The channels of the module were created and the power channels registered
/// (Module::start): the default labels of the slot (with the module name), of
/// its channels and of its pins.
void onModuleChannelsCreated(int slotIndex);

// The power channels get other indexes (power_channels.cpp): the label and the
// color go with the channel, then the default labels ("Ch2") are made again
void movePowerChannel(int fromPowerChannelIndex, int toPowerChannelIndex);
void clearPowerChannel(int powerChannelIndex);
void onPowerChannelsRenumbered();
/// The module is taken out of the slot (module-slot-change.h): the labels and
/// colors of the slot and of its channels are cleared.
void onModuleRemoved(int slotIndex);

// 0 if there is no such channel
size_t getChannelLabelMaxLength(ChannelAddress channelAddress);
const char *getChannelLabel(ChannelAddress channelAddress);
const char *getChannelDefaultLabel(ChannelAddress channelAddress);
const char *getChannelLabelOrDefault(ChannelAddress channelAddress);
int setChannelLabel(ChannelAddress channelAddress, const char *label, int length = -1);

// only the power channels have a color
bool hasChannelColor(ChannelAddress channelAddress);
// 0 if the channel has no color
uint8_t getChannelColor(ChannelAddress channelAddress);
int getChannelColor(ChannelAddress channelAddress, uint8_t &color);
int setChannelColor(ChannelAddress channelAddress, uint8_t color);

////////////////////////////////////////////////////////////////////////////////
// Color offsets. The GUI draws a slot or a channel with the color
// COLOR_ID_CHANNEL1 + offset and its text with COLOR_ID_CHANNEL1_TEXT +
// offset. The color c (1 ..) has the offset c - 1. The default color (0) of a
// power channel is the one of its CHn (the offset is the power channel index),
// the default color of a slot comes after the ones of the power channels (the
// offset is CH_NUM + slotIndex).

/// The offset of the slot color color (0 is the default color).
int getSlotColorOffset(int slotIndex, uint8_t color);
/// The offset of the color of the slot.
int getSlotColorOffset(int slotIndex);
/// The offset of the color of the channel: the channel color of a power
/// channel, the slot color for the other channels.
int getChannelColorOffset(ChannelAddress channelAddress);

// the pins (1 .. NUM_DIGITAL_PINS) of the digital channels, 0 if the channel
// has no such pin
size_t getChannelPinLabelMaxLength(ChannelAddress channelAddress, int pin);
const char *getChannelPinDefaultLabel(ChannelAddress channelAddress, int pin);
int getChannelPinLabel(ChannelAddress channelAddress, int pin, const char *&label);
int setChannelPinLabel(ChannelAddress channelAddress, int pin, const char *label, int length = -1);

////////////////////////////////////////////////////////////////////////////////
// Changes, for the views outside BB3+ that show the labels and colors (the push
// port catalog)

/// Counts the changes of the labels and colors of the slot, of its channels
/// and of its pins (also of their defaults, when a module starts). Any thread.
uint32_t getChangeCount(int slotIndex);

////////////////////////////////////////////////////////////////////////////////
// Colors for the views outside BB3+ (the push port catalog, the dlog file):
// the value of the color in each theme of BB3+, in their order, e.g.
// "Dark=#F8B440;Light=#A05C00;Legacy=#F8C858" (#RRGGBBAA for a color with
// alpha); empty if there is no such color.

/// A color index as the widgets of the assets have it (a module color is one
/// of the module assets).
std::string getColorPerTheme(Assets *assets, uint16_t colorIndex);
/// The color of the theme used now in such a text or of a text with only one
/// color ("#RRGGBB"), false if it has none.
bool getThemeColor(const char *text, uint8_t &r, uint8_t &g, uint8_t &b);
/// The color 1 ... NUM_COLORS of the palette of the channels.
std::string getPaletteColorText(int color);
/// The color the GUI draws the slot with.
std::string getSlotColorPerTheme(int slotIndex);
/// The color the GUI draws the channel with (getChannelColorOffset).
std::string getChannelColorPerTheme(ChannelAddress channelAddress);

////////////////////////////////////////////////////////////////////////////////

/// *RST: the slot labels and colors and the channel and pin labels are
/// cleared, the power channel labels and colors stay (as in BB3).
void resetConfiguration();

////////////////////////////////////////////////////////////////////////////////
// Profile (profile.cpp): the slot with its channel and pin labels is in the
// slot group of the profile file (label, color, channelLabelN, pinLabelN), the
// power channel in its ch group (label, color).

struct SlotParameters {
    char label[SLOT_LABEL_MAX_LENGTH + 1];
    uint8_t color;
    char channelLabels[MAX_CHANNEL_LABELS][CHANNEL_LABEL_MAX_LENGTH + 1];
    char pinLabels[MAX_PIN_LABELS][CHANNEL_LABEL_MAX_LENGTH + 1];
};

struct PowerChannelParameters {
    char label[POWER_CHANNEL_LABEL_MAX_LENGTH + 1];
    uint8_t color;
};

void getSlotProfileParameters(int slotIndex, SlotParameters &parameters);
void setSlotProfileParameters(int slotIndex, const SlotParameters &parameters);
bool writeSlotProfileProperties(profile::WriteContext &ctx, const SlotParameters &parameters);
// true if the property was one of the slot labels and colors
bool readSlotProfileProperties(profile::ReadContext &ctx, SlotParameters &parameters);

void getPowerChannelProfileParameters(int powerChannelIndex, PowerChannelParameters &parameters);
void setPowerChannelProfileParameters(int powerChannelIndex, const PowerChannelParameters &parameters);
bool writePowerChannelProfileProperties(profile::WriteContext &ctx, const PowerChannelParameters &parameters);
bool readPowerChannelProfileProperties(profile::ReadContext &ctx, PowerChannelParameters &parameters);

} // namespace labels_and_colors
} // namespace eez
