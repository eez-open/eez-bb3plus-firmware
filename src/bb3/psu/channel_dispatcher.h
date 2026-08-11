/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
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

#pragma once

#include <bb3/psu/psu.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/temp_sensor.h>
#include <bb3/index.h>

namespace eez {

namespace psu {
// Dispatches the channel operations to the module in the slot (see struct
// Module in bb3/index.h). The power channels are run by the modules, see
// psu::power_channels.
namespace channel_dispatcher {

////////////////////////////////////////////////////////////////////////////////
// Channel values, output, source mode
////////////////////////////////////////////////////////////////////////////////

bool getDigitalInputData(ChannelAddress channelAddress, uint8_t &data, int *err);
bool getSourceMode(ChannelAddress channelAddress, SourceMode &mode, int *err);
bool setSourceMode(ChannelAddress channelAddress, SourceMode mode, int *err);
bool getMeasuredVoltage(ChannelAddress channelAddress, float &value, int *err);
bool getMeasuredCurrent(ChannelAddress channelAddress, float &value, int *err);
float getVoltageMinValue(ChannelAddress channelAddress);
float getVoltageMaxValue(ChannelAddress channelAddress);
float getCurrentMinValue(ChannelAddress channelAddress);
float getCurrentMaxValue(ChannelAddress channelAddress);
bool outputEnable(ChannelAddress channelAddress, bool enable, int *err);
bool isOutputEnabled(ChannelAddress channelAddress, bool &enabled, int *err);

////////////////////////////////////////////////////////////////////////////////
// Function generator resources
////////////////////////////////////////////////////////////////////////////////

int getNumFunctionGeneratorResources(ChannelAddress channelAddress);
bool getTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode &mode, int *err);
bool setTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode mode, int *err);
void getFunctionGeneratorAmplitudeInfo(ChannelAddress channelAddress, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues = nullptr);
void getFunctionGeneratorFrequencyInfo(ChannelAddress channelAddress, int resourceIndex, float &min, float &max, StepValues *stepValues = nullptr);
const char *getFunctionGeneratorResourceLabel(ChannelAddress channelAddress, int resourceIndex);
FunctionGeneratorResourceType getFunctionGeneratorResourceType(ChannelAddress channelAddress, int resourceIndex);

////////////////////////////////////////////////////////////////////////////////
// Dlog resources
////////////////////////////////////////////////////////////////////////////////

int getNumDlogResources(ChannelAddress channelAddress);
DlogResourceType getDlogResourceType(ChannelAddress channelAddress, int resourceIndex);
const char *getDlogResourceLabel(ChannelAddress channelAddress, int resourceIndex);

////////////////////////////////////////////////////////////////////////////////
// Subchannel addressing, labels and colors
////////////////////////////////////////////////////////////////////////////////

bool isValidSubchannelIndex(ChannelAddress channelAddress);
size_t getChannelLabelMaxLength(ChannelAddress channelAddress);
const char *getChannelLabel(ChannelAddress channelAddress);
const char *getChannelLabelOrDefault(ChannelAddress channelAddress);
const char *getDefaultChannelLabel(ChannelAddress channelAddress);
eez_err_t getChannelLabel(ChannelAddress channelAddress, const char *&label);
eez_err_t setChannelLabel(ChannelAddress channelAddress, const char *label, int length = -1);
size_t getChannelPinLabelMaxLength(ChannelAddress channelAddress, int pin);
const char *getDefaultChannelPinLabel(ChannelAddress channelAddress, int pin);
eez_err_t getChannelPinLabel(ChannelAddress channelAddress, int pin, const char *&label);
eez_err_t setChannelPinLabel(ChannelAddress channelAddress, int pin, const char *label, int length = -1);
uint8_t getChannelColor(ChannelAddress channelAddress);
eez_err_t getChannelColor(ChannelAddress channelAddress, uint8_t &color);
eez_err_t setChannelColor(ChannelAddress channelAddress, uint8_t color);

////////////////////////////////////////////////////////////////////////////////
// Slot-level (module) operations - no subchannel involved. These cover module
// identity/lifecycle, GUI, profile, and bootloader/transport
// plumbing that used to reach directly into g_slots[slotIndex] from outside
// channel_dispatcher.
////////////////////////////////////////////////////////////////////////////////

uint16_t getModuleType(int slotIndex);
const char *getModuleName(int slotIndex);
const char *getModuleBrand(int slotIndex);
uint8_t getNumPowerChannels(int slotIndex);
uint8_t getNumOtherChannels(int slotIndex);
bool isFirmwareInstalled(int slotIndex);
void setFirmwareInstalled(int slotIndex, bool value);
uint16_t getModuleRevision(int slotIndex);
void setModuleRevision(int slotIndex, uint16_t moduleRevision);
bool isModuleEnabled(int slotIndex);
void setModuleEnabledField(int slotIndex, bool enabled);
void setEnabled(int slotIndex, bool value);
void setSlotIndexField(int slotIndex);
void boot(int slotIndex);
void tick(int slotIndex);
void writeUnsavedData(int slotIndex);
void onPowerDown(int slotIndex);
void initChannels(int slotIndex);
void resetConfiguration(int slotIndex);
int getSlotView(int slotIndex);
int getSlotSettingsPageId(int slotIndex);
int getLabelsAndColorsPageId(int slotIndex);
TestResult getTestResult(int slotIndex);
void setTestResult(int slotIndex, TestResult testResult);
void setIdw(int slotIndex, uint32_t idw0, uint32_t idw1, uint32_t idw2);
uint32_t getIdw0(int slotIndex);
uint32_t getIdw1(int slotIndex);
uint32_t getIdw2(int slotIndex);
uint8_t getFirmwareMajorVersion(int slotIndex);
uint8_t getFirmwareMinorVersion(int slotIndex);
bool isFirmwareVersionAcquired(int slotIndex);
bool isFirmwareBasedModule(int slotIndex);
void resetProfileToDefaults(int slotIndex, uint8_t *buffer);
void getProfileParameters(int slotIndex, uint8_t *buffer);
void setProfileParameters(int slotIndex, uint8_t *buffer, bool mismatch, int recallOptions);
float getMaxTemperature(int slotIndex);
const char *getLabelOrDefault(int slotIndex);
const char *getDefaultLabel(int slotIndex);
const char *getLabel(int slotIndex);
eez_err_t getLabel(int slotIndex, const char *&label);
uint8_t getColor(int slotIndex);
eez_err_t getColor(int slotIndex, uint8_t &color);
eez_err_t setLabel(int slotIndex, const char *label, int length = -1);
eez_err_t setColor(int slotIndex, uint8_t color);
int getNumSubchannels(int slotIndex);
int getSubchannelIndexFromRelativeChannelIndex(int slotIndex, int relativeChannelIndex);
const char *getPinoutFile(int slotIndex);

bool writeProfileProperties(int slotIndex, psu::profile::WriteContext &ctx, const uint8_t *buffer);
bool readProfileProperties(int slotIndex, psu::profile::ReadContext &ctx, uint8_t *buffer);

} // namespace channel_dispatcher
} // namespace psu
} // namespace eez
