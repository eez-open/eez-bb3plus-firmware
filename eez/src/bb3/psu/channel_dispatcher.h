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

uint8_t getChannelColor(ChannelAddress channelAddress);
eez_err_t setChannelColor(ChannelAddress channelAddress, uint8_t color);

////////////////////////////////////////////////////////////////////////////////
// Implemented only by MIO168.
////////////////////////////////////////////////////////////////////////////////

bool getDigitalInputData(ChannelAddress channelAddress, uint8_t &data, int *err);
#ifdef EEZ_PLATFORM_SIMULATOR
bool setDigitalInputData(ChannelAddress channelAddress, uint8_t data, int *err);
#endif
bool getSourceMode(ChannelAddress channelAddress, SourceMode &mode, int *err);
bool setSourceMode(ChannelAddress channelAddress, SourceMode mode, int *err);
bool getMeasureMode(ChannelAddress channelAddress, MeasureMode &mode, int *err);
bool setMeasureMode(ChannelAddress channelAddress, MeasureMode mode, int *err);
bool getMeasureCurrentRange(ChannelAddress channelAddress, uint8_t &range, int *err);
bool setMeasureCurrentRange(ChannelAddress channelAddress, uint8_t range, int *err);
bool getMeasureVoltageRange(ChannelAddress channelAddress, uint8_t &range, int *err);
bool setMeasureVoltageRange(ChannelAddress channelAddress, uint8_t range, int *err);
bool getCurrent(ChannelAddress channelAddress, float &value, int *err);
bool setCurrent(ChannelAddress channelAddress, float value, int *err);
void getCurrentStepValues(ChannelAddress channelAddress, StepValues *stepValues, bool calibrationMode);
void setCurrentEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode);
float getCurrentResolution(ChannelAddress channelAddress);
float getCurrentMinValue(ChannelAddress channelAddress);
float getCurrentMaxValue(ChannelAddress channelAddress);
bool getMeasuredVoltage(ChannelAddress channelAddress, float &value, int *err);
bool getMeasuredCurrent(ChannelAddress channelAddress, float &value, int *err);

////////////////////////////////////////////////////////////////////////////////
// Implemented only by MUX14D.
////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
// Implemented only by PREL6.
////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
// Implemented only by SMX46.
////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
// Implemented in multiple modules. The specific modules are noted at the end of each declaration.
////////////////////////////////////////////////////////////////////////////////

bool outputEnable(ChannelAddress channelAddress, bool enable, int *err);  // DCM220, DCM224, DCP405 and MIO168
int getNumFunctionGeneratorResources(ChannelAddress channelAddress); // DCM220, DCM224, DCP405, MIO168 and SMX46
bool getTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode &mode, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool setTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode mode, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool routeOpen(ChannelList channelList, int *err);  // MUX14D, PREL6 and SMX46
bool routeClose(ChannelList channelList, int *err);  // MUX14D, PREL6 and SMX46
bool routeCloseExclusive(ChannelList channelList, int *err);  // MUX14D and PREL6
bool getVoltage(ChannelAddress channelAddress, float &value, int *err);  // MIO168 and SMX46
bool setVoltage(ChannelAddress channelAddress, float value, int *err);  // MIO168 and SMX46
void getVoltageStepValues(ChannelAddress channelAddress, StepValues *stepValues, bool calibrationMode);  // MIO168 and SMX46
void setVoltageEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode);  // MIO168 and SMX46
float getVoltageResolution(ChannelAddress channelAddress);  // MIO168 and SMX46
float getVoltageMinValue(ChannelAddress channelAddress);  // MIO168 and SMX46
float getVoltageMaxValue(ChannelAddress channelAddress);  // MIO168 and SMX46
bool isOutputEnabled(ChannelAddress channelAddress, bool &enabled, int *err);
bool isRouteOpen(ChannelAddress channelAddress, bool &isRouteOpen, int *err);
const char *getChannelLabel(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
const char *getChannelLabelOrDefault(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
const char *getDefaultChannelLabel(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
eez_err_t setChannelLabel(ChannelAddress channelAddress, const char *label, int length = -1);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46

////////////////////////////////////////////////////////////////////////////////
// Function generator resource info (not per-resource trigger mode - see getTriggerMode/
// setTriggerMode above, which already forward to
// getFunctionGeneratorResourceTriggerMode/setFunctionGeneratorResourceTriggerMode).
////////////////////////////////////////////////////////////////////////////////

void getFunctionGeneratorAmplitudeInfo(ChannelAddress channelAddress, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues = nullptr);
void getFunctionGeneratorFrequencyInfo(ChannelAddress channelAddress, int resourceIndex, float &min, float &max, StepValues *stepValues = nullptr);
const char *getFunctionGeneratorResourceLabel(ChannelAddress channelAddress, int resourceIndex);
FunctionGeneratorResourceType getFunctionGeneratorResourceType(ChannelAddress channelAddress, int resourceIndex);

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
// Dlog resources (per subchannel) and dlog start/stop (per slot).
////////////////////////////////////////////////////////////////////////////////

int getNumDlogResources(ChannelAddress channelAddress);
DlogResourceType getDlogResourceType(ChannelAddress channelAddress, int resourceIndex);
dlog_file::DataType getDlogResourceDataType(ChannelAddress channelAddress, int resourceIndex);
double getDlogResourceTransformOffset(ChannelAddress channelAddress, int resourceIndex);
double getDlogResourceTransformScale(ChannelAddress channelAddress, int resourceIndex);
const char *getDlogResourceLabel(ChannelAddress channelAddress, int resourceIndex);
float getDlogResourceMinPeriod(ChannelAddress channelAddress, int resourceIndex);
bool isDlogPeriodAllowed(ChannelAddress channelAddress, int resourceIndex, float period);
void onStartDlog(int slotIndex);
void onStopDlog(int slotIndex);

////////////////////////////////////////////////////////////////////////////////
// Subchannel addressing/labels (per subchannel).
////////////////////////////////////////////////////////////////////////////////

size_t getChannelLabelMaxLength(ChannelAddress channelAddress);
bool isValidSubchannelIndex(ChannelAddress channelAddress);
eez_err_t getChannelLabel(ChannelAddress channelAddress, const char *&label);
eez_err_t getChannelColor(ChannelAddress channelAddress, uint8_t &color);
bool getRelayCycles(ChannelAddress channelAddress, uint32_t &relayCycles, int *err);
size_t getChannelPinLabelMaxLength(ChannelAddress channelAddress, int pin);
const char *getDefaultChannelPinLabel(ChannelAddress channelAddress, int pin);
eez_err_t getChannelPinLabel(ChannelAddress channelAddress, int pin, const char *&label);
eez_err_t setChannelPinLabel(ChannelAddress channelAddress, int pin, const char *label, int length = -1);

////////////////////////////////////////////////////////////////////////////////
// Switch matrix (implemented only by SMX46; row/column index, not subchannel-addressed).
////////////////////////////////////////////////////////////////////////////////

bool getSwitchMatrixNumRows(int slotIndex, int &numRows, int *err);
bool setSwitchMatrixRowLabel(int slotIndex, int rowIndex, const char *label, int *err);
bool getSwitchMatrixRowLabel(int slotIndex, int rowIndex, char *label, size_t labelLength, int *err);
bool getSwitchMatrixNumColumns(int slotIndex, int &numColumns, int *err);
bool setSwitchMatrixColumnLabel(int slotIndex, int columnIndex, const char *label, int *err);
bool getSwitchMatrixColumnLabel(int slotIndex, int columnIndex, char *label, size_t labelLength, int *err);

////////////////////////////////////////////////////////////////////////////////
// Slot-level (module) operations - no subchannel involved. These cover module
// identity/lifecycle, GUI, profile, disk driver glue, and bootloader/transport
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
void onLowPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param);
void onHighPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param);
eez::gui::Page *getPageFromId(int slotIndex, int pageId);
void animatePageAppearance(int slotIndex, int previousPageId, int activePageId);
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
bool measureTemperature(ChannelAddress channelAddress, float &temperature, int *err);
int diskDriveInitialize(int slotIndex);
int diskDriveStatus(int slotIndex);
int diskDriveRead(int slotIndex, uint8_t *buff, uint32_t sector);
int diskDriveWrite(int slotIndex, uint8_t *buff, uint32_t sector);
int diskDriveIoctl(int slotIndex, uint8_t cmd, void *buff);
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
void copyTo(int slotIndex, int destSlotIndex);
bool isCopyToAvailable(int slotIndex);

bool writeProfileProperties(int slotIndex, psu::profile::WriteContext &ctx, const uint8_t *buffer);
bool readProfileProperties(int slotIndex, psu::profile::ReadContext &ctx, uint8_t *buffer);

} // namespace channel_dispatcher
} // namespace psu
} // namespace eez
