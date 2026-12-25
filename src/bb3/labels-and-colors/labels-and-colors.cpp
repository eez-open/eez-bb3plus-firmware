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

#include <stdio.h>
#include <string.h>

#include <atomic>

#include <eez/conf-internal.h>
#include <eez/core/assets.h>
#include <eez/core/util.h>
#include <eez/gui/display.h>
#include <eez/gui/gui.h>

#include <scpi/scpi.h>

#include <bb3/conf.h>
#include <bb3/firmware.h>
#include <bb3/profile.h>
#include <bb3/power_channels.h>
#include <bb3/labels-and-colors/labels-and-colors.h>

#include <bb3/module/module.h>
#include <bb3/module/module-channel.h>

#include <bb3/gui/document.h>

namespace eez {
namespace labels_and_colors {

using modules::ModuleChannel;

// the labels and colors, in the layout of the profile
static SlotParameters g_slotParameters[NUM_SLOTS];
static PowerChannelParameters g_powerChannelParameters[CH_MAX];

// see getChangeCount
static std::atomic<uint32_t> g_changeCounts[NUM_SLOTS];

static void onChanged(int slotIndex) {
    if (slotIndex >= 0 && slotIndex < NUM_SLOTS) {
        g_changeCounts[slotIndex]++;
    }
}

// a change that can be seen in every slot: the default labels and colors of
// the power channels and of the slots come from the power channel indexes
static void onChangedAll() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        g_changeCounts[slotIndex]++;
    }
}

// the default labels of the module channels (by the module channel index) and
// of the pins, made in onModuleChannelsCreated
static char g_defaultChannelLabels[NUM_SLOTS][MAX_CHANNEL_LABELS][POWER_CHANNEL_LABEL_MAX_LENGTH + 1];
static char g_defaultPinLabels[NUM_SLOTS][MAX_PIN_LABELS][CHANNEL_LABEL_MAX_LENGTH + 1];

// the default labels of the slots: the module name and the slot number, e.g.
// "DCP405+ #1"
static char g_defaultSlotLabels[NUM_SLOTS][32];

static bool isValidSlotIndex(int slotIndex) {
    return slotIndex >= 0 && slotIndex < NUM_SLOTS;
}

// the module channel, nullptr if there is no such channel
static ModuleChannel *findChannel(ChannelAddress channelAddress) {
    Module *module = modules::getModule(channelAddress.slotIndex);
    return module ? module->getChannel(channelAddress.channelIndex) : nullptr;
}

// the label and the label length to store
static void copyLabel(char *dst, size_t maxLength, const char *label, int length) {
    if (length == -1) {
        length = (int)strlen(label);
    }
    if (length > (int)maxLength) {
        length = (int)maxLength;
    }
    memcpy(dst, label, length);
    dst[length] = 0;
}

////////////////////////////////////////////////////////////////////////////////
// Slots

const char *getSlotLabel(int slotIndex) {
    return isValidSlotIndex(slotIndex) ? g_slotParameters[slotIndex].label : "";
}

const char *getSlotDefaultLabel(int slotIndex) {
    if (!isValidSlotIndex(slotIndex)) {
        return "";
    }
    return g_defaultSlotLabels[slotIndex];
}

const char *getSlotLabelOrDefault(int slotIndex) {
    const char *label = getSlotLabel(slotIndex);
    return *label ? label : getSlotDefaultLabel(slotIndex);
}

void setSlotLabel(int slotIndex, const char *label, int length) {
    if (isValidSlotIndex(slotIndex)) {
        copyLabel(g_slotParameters[slotIndex].label, SLOT_LABEL_MAX_LENGTH, label, length);
        onChanged(slotIndex);
    }
}

uint8_t getSlotColor(int slotIndex) {
    return isValidSlotIndex(slotIndex) ? g_slotParameters[slotIndex].color : 0;
}

void setSlotColor(int slotIndex, uint8_t color) {
    if (isValidSlotIndex(slotIndex)) {
        g_slotParameters[slotIndex].color = color;
        onChanged(slotIndex);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Module channels

// the label storage of a channel that is not a power channel, nullptr if none
static char *getChannelLabelStorage(ChannelAddress channelAddress) {
    if (channelAddress.channelIndex >= MAX_CHANNEL_LABELS) {
        return nullptr;
    }
    return g_slotParameters[channelAddress.slotIndex].channelLabels[channelAddress.channelIndex];
}

// index of the pin label (the pins of the digital channels of the module in
// order, pin 1 .. NUM_DIGITAL_PINS), -1 if the channel has no such pin
static int getPinLabelIndex(ChannelAddress channelAddress, int pin) {
    Module *module = modules::getModule(channelAddress.slotIndex);
    if (!module || pin < 1 || pin > modules::NUM_DIGITAL_PINS) {
        return -1;
    }
    int pinChannelIndex = 0;
    for (unsigned i = 0; i < module->numChannels; i++) {
        ModuleChannel *channel = module->channels[i];
        if (!channel->hasPins()) {
            continue;
        }
        if (channel->channelAddress.channelIndex == channelAddress.channelIndex) {
            int index = pinChannelIndex * modules::NUM_DIGITAL_PINS + pin - 1;
            return index < MAX_PIN_LABELS ? index : -1;
        }
        pinChannelIndex++;
    }
    return -1;
}

static char *getPinLabelStorage(ChannelAddress channelAddress, int pin) {
    int index = getPinLabelIndex(channelAddress, pin);
    return index != -1 ? g_slotParameters[channelAddress.slotIndex].pinLabels[index] : nullptr;
}

static const char *getTypeLabel(bb3_channel_type_t channelType) {
    switch (channelType) {
    case BB3_CHANNEL_TYPE_DIGITAL_INPUT: return "DIN";
    case BB3_CHANNEL_TYPE_DIGITAL_OUTPUT: return "DOUT";
    case BB3_CHANNEL_TYPE_ANALOG_INPUT: return "AIN";
    case BB3_CHANNEL_TYPE_ANALOG_OUTPUT: return "AOUT";
    case BB3_CHANNEL_TYPE_PWM_SOURCE: return "PWM";
    case BB3_CHANNEL_TYPE_RELAY: return "SW";
    case BB3_CHANNEL_TYPE_ROUTE: return "RT";
    case BB3_CHANNEL_TYPE_TEMPERATURE: return "TEMP";
    default: return "CH";
    }
}

void movePowerChannel(int fromPowerChannelIndex, int toPowerChannelIndex) {
    g_powerChannelParameters[toPowerChannelIndex] = g_powerChannelParameters[fromPowerChannelIndex];
}

void clearPowerChannel(int powerChannelIndex) {
    memset(&g_powerChannelParameters[powerChannelIndex], 0, sizeof(g_powerChannelParameters[powerChannelIndex]));
}

void onModuleRemoved(int slotIndex) {
    memset(&g_slotParameters[slotIndex], 0, sizeof(g_slotParameters[slotIndex]));
    memset(g_defaultChannelLabels[slotIndex], 0, sizeof(g_defaultChannelLabels[slotIndex]));
    memset(g_defaultPinLabels[slotIndex], 0, sizeof(g_defaultPinLabels[slotIndex]));
    onPowerChannelsRenumbered();
}

void onPowerChannelsRenumbered() {
    for (int i = 0; i < CH_NUM; i++) {
        ChannelAddress channelAddress = power_channels::getChannelAddress(i);
        if (channelAddress.channelIndex < MAX_CHANNEL_LABELS) {
            char *label = g_defaultChannelLabels[channelAddress.slotIndex][channelAddress.channelIndex];
            snprintf(label, POWER_CHANNEL_LABEL_MAX_LENGTH + 1, "Ch%d", i + 1);
        }
    }
    onChangedAll();
}

void onModuleNameChanged(int slotIndex) {
    if (isValidSlotIndex(slotIndex)) {
        snprintf(g_defaultSlotLabels[slotIndex], sizeof(g_defaultSlotLabels[slotIndex]), "%s #%d", g_slots[slotIndex]->moduleName, slotIndex + 1);
        onChanged(slotIndex);
    }
}

void onModuleChannelsCreated(int slotIndex) {
    Module *module = modules::getModule(slotIndex);
    if (!isValidSlotIndex(slotIndex) || !module) {
        return;
    }

    snprintf(g_defaultSlotLabels[slotIndex], sizeof(g_defaultSlotLabels[slotIndex]), "%s #%d", module->moduleName, slotIndex + 1);

    memset(g_defaultChannelLabels[slotIndex], 0, sizeof(g_defaultChannelLabels[slotIndex]));
    memset(g_defaultPinLabels[slotIndex], 0, sizeof(g_defaultPinLabels[slotIndex]));

    int pinChannelIndex = 0;
    for (unsigned i = 0; i < module->numChannels; i++) {
        ModuleChannel *channel = module->channels[i];
        int channelIndex = channel->channelAddress.channelIndex;

        char channelLabel[POWER_CHANNEL_LABEL_MAX_LENGTH + 1];
        int powerChannelIndex = power_channels::getPowerChannelIndex(channel->channelAddress);
        if (powerChannelIndex != -1) {
            snprintf(channelLabel, sizeof(channelLabel), "Ch%d", powerChannelIndex + 1);
        } else if (channel->typeCount > 1) {
            // e.g. "AIN1"
            snprintf(channelLabel, sizeof(channelLabel), "%s%d", getTypeLabel(channel->channelType), channel->typeIndex + 1);
        } else {
            // e.g. "DIN" (the only digital input channel)
            snprintf(channelLabel, sizeof(channelLabel), "%s", getTypeLabel(channel->channelType));
        }
        if (channelIndex < MAX_CHANNEL_LABELS) {
            memcpy(g_defaultChannelLabels[slotIndex][channelIndex], channelLabel, sizeof(channelLabel));
        }

        if (channel->hasPins()) {
            for (int pin = 1; pin <= modules::NUM_DIGITAL_PINS; pin++) {
                int index = pinChannelIndex * modules::NUM_DIGITAL_PINS + pin - 1;
                if (index < MAX_PIN_LABELS) {
                    // e.g. "DIN1" for the pin 1 of DIN
                    snprintf(g_defaultPinLabels[slotIndex][index], sizeof(g_defaultPinLabels[slotIndex][index]), "%s%d", channelLabel, pin);
                }
            }
            pinChannelIndex++;
        }
    }

    onChangedAll();
}

size_t getChannelLabelMaxLength(ChannelAddress channelAddress) {
    if (!findChannel(channelAddress)) {
        return 0;
    }
    if (power_channels::isPowerChannel(channelAddress)) {
        return POWER_CHANNEL_LABEL_MAX_LENGTH;
    }
    return getChannelLabelStorage(channelAddress) ? CHANNEL_LABEL_MAX_LENGTH : 0;
}

const char *getChannelLabel(ChannelAddress channelAddress) {
    if (!findChannel(channelAddress)) {
        return "";
    }
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex != -1) {
        return g_powerChannelParameters[powerChannelIndex].label;
    }
    const char *label = getChannelLabelStorage(channelAddress);
    return label ? label : "";
}

const char *getChannelDefaultLabel(ChannelAddress channelAddress) {
    if (!findChannel(channelAddress)) {
        return "";
    }
    if (channelAddress.channelIndex >= MAX_CHANNEL_LABELS) {
        return "CH";
    }
    return g_defaultChannelLabels[channelAddress.slotIndex][channelAddress.channelIndex];
}

const char *getChannelLabelOrDefault(ChannelAddress channelAddress) {
    const char *label = getChannelLabel(channelAddress);
    return *label ? label : getChannelDefaultLabel(channelAddress);
}

int setChannelLabel(ChannelAddress channelAddress, const char *label, int length) {
    if (!findChannel(channelAddress)) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex != -1) {
        copyLabel(g_powerChannelParameters[powerChannelIndex].label, POWER_CHANNEL_LABEL_MAX_LENGTH, label, length);
        onChanged(channelAddress.slotIndex);
        return SCPI_ERROR_NO_ERROR;
    }
    char *storage = getChannelLabelStorage(channelAddress);
    if (!storage) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    copyLabel(storage, CHANNEL_LABEL_MAX_LENGTH, label, length);
    onChanged(channelAddress.slotIndex);
    return SCPI_ERROR_NO_ERROR;
}

bool hasChannelColor(ChannelAddress channelAddress) {
    return power_channels::isPowerChannel(channelAddress);
}

uint8_t getChannelColor(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    return powerChannelIndex != -1 ? g_powerChannelParameters[powerChannelIndex].color : 0;
}

int getChannelColor(ChannelAddress channelAddress, uint8_t &color) {
    if (!hasChannelColor(channelAddress)) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    color = getChannelColor(channelAddress);
    return SCPI_ERROR_NO_ERROR;
}

int setChannelColor(ChannelAddress channelAddress, uint8_t color) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex == -1) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    g_powerChannelParameters[powerChannelIndex].color = color;
    onChanged(channelAddress.slotIndex);
    return SCPI_ERROR_NO_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// Color offsets

int getSlotColorOffset(int slotIndex, uint8_t color) {
    return color ? color - 1 : CH_NUM + slotIndex;
}

int getSlotColorOffset(int slotIndex) {
    return getSlotColorOffset(slotIndex, getSlotColor(slotIndex));
}

int getChannelColorOffset(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex == -1) {
        return getSlotColorOffset(channelAddress.slotIndex);
    }
    uint8_t color = g_powerChannelParameters[powerChannelIndex].color;
    return color ? color - 1 : powerChannelIndex;
}

size_t getChannelPinLabelMaxLength(ChannelAddress channelAddress, int pin) {
    return getPinLabelStorage(channelAddress, pin) ? CHANNEL_LABEL_MAX_LENGTH : 0;
}

const char *getChannelPinDefaultLabel(ChannelAddress channelAddress, int pin) {
    int index = getPinLabelIndex(channelAddress, pin);
    return index != -1 ? g_defaultPinLabels[channelAddress.slotIndex][index] : "";
}

int getChannelPinLabel(ChannelAddress channelAddress, int pin, const char *&label) {
    const char *storage = getPinLabelStorage(channelAddress, pin);
    if (!storage) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    label = storage;
    return SCPI_ERROR_NO_ERROR;
}

int setChannelPinLabel(ChannelAddress channelAddress, int pin, const char *label, int length) {
    char *storage = getPinLabelStorage(channelAddress, pin);
    if (!storage) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    copyLabel(storage, CHANNEL_LABEL_MAX_LENGTH, label, length);
    onChanged(channelAddress.slotIndex);
    return SCPI_ERROR_NO_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// Changes

uint32_t getChangeCount(int slotIndex) {
    return isValidSlotIndex(slotIndex) ? g_changeCounts[slotIndex].load() : 0;
}

////////////////////////////////////////////////////////////////////////////////
// Colors for the views outside BB3+

std::string getColorPerTheme(Assets *assets, uint16_t colorIndex) {
    std::string text;
    int numThemes = getThemesCount();
    for (int themeIndex = 0; themeIndex < numThemes; themeIndex++) {
        gui::display::ColorRGBA rgba;
        if (!gui::display::getThemeColorRGBA(assets, colorIndex, themeIndex, &rgba)) {
            return "";
        }
        char value[16];
        if (rgba.a == 255) {
            snprintf(value, sizeof(value), "#%02X%02X%02X", rgba.r, rgba.g, rgba.b);
        } else {
            snprintf(value, sizeof(value), "#%02X%02X%02X%02X", rgba.r, rgba.g, rgba.b, rgba.a);
        }
        if (!text.empty()) {
            text += ';';
        }
        text += getThemeName(themeIndex);
        text += '=';
        text += value;
    }
    return text;
}

static int hexDigit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// "#RRGGBB" or "#RRGGBBAA" (the alpha is not used) at text
static bool parseColor(const char *text, uint8_t &r, uint8_t &g, uint8_t &b) {
    if (*text != '#') {
        return false;
    }
    uint8_t rgb[3];
    for (int i = 0; i < 3; i++) {
        int high = hexDigit(text[1 + 2 * i]);
        int low = high == -1 ? -1 : hexDigit(text[2 + 2 * i]);
        if (low == -1) {
            return false;
        }
        rgb[i] = (uint8_t)(high * 16 + low);
    }
    r = rgb[0];
    g = rgb[1];
    b = rgb[2];
    return true;
}

// The color of the theme in a color per theme:
// the entry with the theme name, else the first entry. Or one color for all of them.
static bool getThemeColor(const char *text, const char *themeName, uint8_t &r, uint8_t &g, uint8_t &b) {
    if (*text == '#') {
        return parseColor(text, r, g, b);
    }
    const char *first = nullptr;
    size_t nameLength = themeName ? strlen(themeName) : 0;
    for (const char *entry = text; *entry;) {
        const char *end = strchr(entry, ';');
        const char *equal = strchr(entry, '=');
        if (equal && (!end || equal < end)) {
            if (!first) {
                first = equal + 1;
            }
            if (nameLength > 0 && (size_t)(equal - entry) == nameLength && strncmp(entry, themeName, nameLength) == 0) {
                return parseColor(equal + 1, r, g, b);
            }
        }
        if (!end) {
            break;
        }
        entry = end + 1;
    }
    return first && parseColor(first, r, g, b);
}

bool getThemeColor(const char *text, uint8_t &r, uint8_t &g, uint8_t &b) {
    return getThemeColor(text, getThemeName(gui::g_hooks.getSelectedThemeIndex()), r, g, b);
}

std::string getPaletteColorText(int color) {
    return getColorPerTheme(nullptr, (uint16_t)(gui::COLOR_ID_CHANNEL1 + color - 1));
}

std::string getSlotColorPerTheme(int slotIndex) {
    return getColorPerTheme(nullptr, (uint16_t)(gui::COLOR_ID_CHANNEL1 + getSlotColorOffset(slotIndex)));
}

std::string getChannelColorPerTheme(ChannelAddress channelAddress) {
    return getColorPerTheme(nullptr, (uint16_t)(gui::COLOR_ID_CHANNEL1 + getChannelColorOffset(channelAddress)));
}

////////////////////////////////////////////////////////////////////////////////

void resetConfiguration() {
    memset(g_slotParameters, 0, sizeof(g_slotParameters));
    onChangedAll();
}

////////////////////////////////////////////////////////////////////////////////
// Profile

void getSlotProfileParameters(int slotIndex, SlotParameters &parameters) {
    memcpy(&parameters, &g_slotParameters[slotIndex], sizeof(SlotParameters));
}

void setSlotProfileParameters(int slotIndex, const SlotParameters &parameters) {
    memcpy(&g_slotParameters[slotIndex], &parameters, sizeof(SlotParameters));
    // the labels from the file are NUL terminated at their max. length
    g_slotParameters[slotIndex].label[SLOT_LABEL_MAX_LENGTH] = 0;
    for (int i = 0; i < MAX_CHANNEL_LABELS; i++) {
        g_slotParameters[slotIndex].channelLabels[i][CHANNEL_LABEL_MAX_LENGTH] = 0;
    }
    for (int i = 0; i < MAX_PIN_LABELS; i++) {
        g_slotParameters[slotIndex].pinLabels[i][CHANNEL_LABEL_MAX_LENGTH] = 0;
    }
    onChanged(slotIndex);
}

bool writeSlotProfileProperties(profile::WriteContext &ctx, const SlotParameters &parameters) {
    WRITE_PROPERTY("label", parameters.label);
    WRITE_PROPERTY("color", (unsigned int)parameters.color);

    char name[32];
    for (int i = 0; i < MAX_CHANNEL_LABELS; i++) {
        if (parameters.channelLabels[i][0]) {
            snprintf(name, sizeof(name), "channelLabel%d", i + 1);
            WRITE_PROPERTY(name, parameters.channelLabels[i]);
        }
    }
    for (int i = 0; i < MAX_PIN_LABELS; i++) {
        if (parameters.pinLabels[i][0]) {
            snprintf(name, sizeof(name), "pinLabel%d", i + 1);
            WRITE_PROPERTY(name, parameters.pinLabels[i]);
        }
    }

    return true;
}

bool readSlotProfileProperties(profile::ReadContext &ctx, SlotParameters &parameters) {
    READ_STRING_PROPERTY("label", parameters.label, SLOT_LABEL_MAX_LENGTH);
    READ_PROPERTY("color", parameters.color);

    char name[32];
    for (int i = 0; i < MAX_CHANNEL_LABELS; i++) {
        snprintf(name, sizeof(name), "channelLabel%d", i + 1);
        READ_STRING_PROPERTY(name, parameters.channelLabels[i], CHANNEL_LABEL_MAX_LENGTH);
    }
    for (int i = 0; i < MAX_PIN_LABELS; i++) {
        snprintf(name, sizeof(name), "pinLabel%d", i + 1);
        READ_STRING_PROPERTY(name, parameters.pinLabels[i], CHANNEL_LABEL_MAX_LENGTH);
    }

    return false;
}

void getPowerChannelProfileParameters(int powerChannelIndex, PowerChannelParameters &parameters) {
    memcpy(&parameters, &g_powerChannelParameters[powerChannelIndex], sizeof(PowerChannelParameters));
}

void setPowerChannelProfileParameters(int powerChannelIndex, const PowerChannelParameters &parameters) {
    memcpy(&g_powerChannelParameters[powerChannelIndex], &parameters, sizeof(PowerChannelParameters));
    g_powerChannelParameters[powerChannelIndex].label[POWER_CHANNEL_LABEL_MAX_LENGTH] = 0;
    onChanged(power_channels::getChannelAddress(powerChannelIndex).slotIndex);
}

bool writePowerChannelProfileProperties(profile::WriteContext &ctx, const PowerChannelParameters &parameters) {
    WRITE_PROPERTY("label", parameters.label);
    WRITE_PROPERTY("color", (unsigned int)parameters.color);
    return true;
}

bool readPowerChannelProfileProperties(profile::ReadContext &ctx, PowerChannelParameters &parameters) {
    READ_STRING_PROPERTY("label", parameters.label, POWER_CHANNEL_LABEL_MAX_LENGTH);
    READ_PROPERTY("color", parameters.color);
    return false;
}

} // namespace labels_and_colors
} // namespace eez
