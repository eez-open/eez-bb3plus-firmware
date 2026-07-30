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

#include <eez/conf-internal.h>

#include <float.h>
#include <assert.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/dib-generic/dib-generic.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/gui/psu.h>
#include <bb3/scpi/regs.h>
#include <bb3/psu/temperature.h>
#include <bb3/psu/trigger.h>
#include <bb3/index.h>
#include <bb3/system.h>
#include <bb3/function_generator.h>
#include <bb3/bp3c/io_exp.h>

#include <bb3/gui/document.h>

namespace eez {
namespace psu {
namespace channel_dispatcher {

uint8_t getChannelColor(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelColor(subchannelIndex);
}

eez_err_t setChannelColor(ChannelAddress channelAddress, uint8_t color) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setChannelColor(subchannelIndex, color);
}

////////////////////////////////////////////////////////////////////////////////
// Implemented only by MIO168.
////////////////////////////////////////////////////////////////////////////////

bool getDigitalInputData(ChannelAddress channelAddress, uint8_t &data, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDigitalInputData(subchannelIndex, data, err);
}

#ifdef EEZ_PLATFORM_SIMULATOR
bool setDigitalInputData(ChannelAddress channelAddress, uint8_t data, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setDigitalInputData(subchannelIndex, data, err);
}
#endif

bool getSourceMode(ChannelAddress channelAddress, SourceMode &mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getSourceMode(subchannelIndex, mode, err);
}

bool setSourceMode(ChannelAddress channelAddress, SourceMode mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setSourceMode(subchannelIndex, mode, err);
}

bool getMeasureMode(ChannelAddress channelAddress, MeasureMode &mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureMode(subchannelIndex, mode, err);
}

bool setMeasureMode(ChannelAddress channelAddress, MeasureMode mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureMode(subchannelIndex, mode, err);
}

bool getMeasureCurrentRange(ChannelAddress channelAddress, uint8_t &range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureCurrentRange(subchannelIndex, range, err);
}

bool setMeasureCurrentRange(ChannelAddress channelAddress, uint8_t range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureCurrentRange(subchannelIndex, range, err);
}

bool getMeasureVoltageRange(ChannelAddress channelAddress, uint8_t &range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureVoltageRange(subchannelIndex, range, err);
}

bool setMeasureVoltageRange(ChannelAddress channelAddress, uint8_t range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureVoltageRange(subchannelIndex, range, err);
}

bool getCurrent(ChannelAddress channelAddress, float &value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrent(subchannelIndex, value, err);
}

bool setCurrent(ChannelAddress channelAddress, float value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setCurrent(subchannelIndex, value, err);
}

void getCurrentStepValues(ChannelAddress channelAddress, StepValues *stepValues, bool calibrationMode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getCurrentStepValues(subchannelIndex, stepValues, calibrationMode);
}

void setCurrentEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setCurrentEncoderMode(subchannelIndex, encoderMode);
}

float getCurrentResolution(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentResolution(subchannelIndex);
}

float getCurrentMinValue(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentMinValue(subchannelIndex);
}

float getCurrentMaxValue(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentMaxValue(subchannelIndex);
}

bool getMeasuredVoltage(ChannelAddress channelAddress, float &value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasuredVoltage(subchannelIndex, value, err);
}

bool getMeasuredCurrent(ChannelAddress channelAddress, float &value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasuredCurrent(subchannelIndex, value, err);
}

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
// Implemented in multiple modules. The specific modules are noted at the end of each function signature.
////////////////////////////////////////////////////////////////////////////////

bool outputEnable(ChannelAddress channelAddress, bool enable, int *err) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->outputEnable(subchannelIndex, enable, err);
}

int getNumFunctionGeneratorResources(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getNumFunctionGeneratorResources(subchannelIndex);
}

bool getTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode &mode, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, mode, err);
}

bool setTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode mode, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, mode, err);
}

bool routeOpen(ChannelList channelList, int *err) {  // MUX14D, PREL6 and SMX46
    int slotIndex = channelList.channels[0].slotIndex;

    for (int i = 1; i < channelList.numChannels; i++) {
        if (channelList.channels[i].slotIndex != channelList.channels[0].slotIndex) {
            if (err) {
                *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
            return false;
        }
    }

    return g_slots[slotIndex]->routeOpen(channelList, err);
}

bool routeClose(ChannelList channelList, int *err) {  // MUX14D, PREL6 and SMX46
    int slotIndex = channelList.channels[0].slotIndex;

    for (int i = 1; i < channelList.numChannels; i++) {
        if (channelList.channels[i].slotIndex != slotIndex) {
            if (err) {
                *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
            return false;
        }
    }

    return g_slots[slotIndex]->routeClose(channelList, err);
}

bool routeCloseExclusive(ChannelList channelList, int *err) {  // MUX14D and PREL6
    int slotIndex = channelList.channels[0].slotIndex;

    for (int i = 1; i < channelList.numChannels; i++) {
        if (channelList.channels[i].slotIndex != slotIndex) {
            if (err) {
                *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
            return false;
        }
    }

    return g_slots[slotIndex]->routeCloseExclusive(channelList, err);
}

bool getVoltage(ChannelAddress channelAddress, float &value, int *err) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltage(subchannelIndex, value, err);
}

bool setVoltage(ChannelAddress channelAddress, float value, int *err) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setVoltage(subchannelIndex, value, err);
}

void getVoltageStepValues(ChannelAddress channelAddress, StepValues *stepValues, bool calibrationMode) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getVoltageStepValues(subchannelIndex, stepValues, calibrationMode);
}

void setVoltageEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setVoltageEncoderMode(subchannelIndex, encoderMode);
}

float getVoltageResolution(ChannelAddress channelAddress) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageResolution(subchannelIndex);
}

float getVoltageMinValue(ChannelAddress channelAddress) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageMinValue(subchannelIndex);
}

float getVoltageMaxValue(ChannelAddress channelAddress) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageMaxValue(subchannelIndex);
}

bool isOutputEnabled(ChannelAddress channelAddress, bool &enabled, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isOutputEnabled(subchannelIndex, enabled, err);
}

const char *getChannelLabel(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabel(subchannelIndex);
}

const char *getDefaultChannelLabel(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDefaultChannelLabel(subchannelIndex);
}

const char *getChannelLabelOrDefault(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    const char *label = g_slots[slotIndex]->getChannelLabel(subchannelIndex);
    return (label && *label) ? label : g_slots[slotIndex]->getDefaultChannelLabel(subchannelIndex);
}

eez_err_t setChannelLabel(ChannelAddress channelAddress, const char *label, int length) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setChannelLabel(subchannelIndex, label, length);
}

bool isRouteOpen(ChannelAddress channelAddress, bool &isRouteOpen, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isRouteOpen(subchannelIndex, isRouteOpen, err);
}

////////////////////////////////////////////////////////////////////////////////
// Function generator resource info.
////////////////////////////////////////////////////////////////////////////////

void getFunctionGeneratorAmplitudeInfo(ChannelAddress channelAddress, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getFunctionGeneratorAmplitudeInfo(subchannelIndex, resourceIndex, resourceType, min, max, stepValues);
}

void getFunctionGeneratorFrequencyInfo(ChannelAddress channelAddress, int resourceIndex, float &min, float &max, StepValues *stepValues) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getFunctionGeneratorFrequencyInfo(subchannelIndex, resourceIndex, min, max, stepValues);
}

const char *getFunctionGeneratorResourceLabel(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceLabel(subchannelIndex, resourceIndex);
}

FunctionGeneratorResourceType getFunctionGeneratorResourceType(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceType(subchannelIndex, resourceIndex);
}

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
// Dlog resources (per subchannel) and dlog start/stop (per slot).
////////////////////////////////////////////////////////////////////////////////

int getNumDlogResources(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getNumDlogResources(subchannelIndex);
}

DlogResourceType getDlogResourceType(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceType(subchannelIndex, resourceIndex);
}

dlog_file::DataType getDlogResourceDataType(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceDataType(subchannelIndex, resourceIndex);
}

double getDlogResourceTransformOffset(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceTransformOffset(subchannelIndex, resourceIndex);
}

double getDlogResourceTransformScale(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceTransformScale(subchannelIndex, resourceIndex);
}

const char *getDlogResourceLabel(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceLabel(subchannelIndex, resourceIndex);
}

float getDlogResourceMinPeriod(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceMinPeriod(subchannelIndex, resourceIndex);
}

bool isDlogPeriodAllowed(ChannelAddress channelAddress, int resourceIndex, float period) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isDlogPeriodAllowed(subchannelIndex, resourceIndex, period);
}

void onStartDlog(int slotIndex) {
    g_slots[slotIndex]->onStartDlog();
}

void onStopDlog(int slotIndex) {
    g_slots[slotIndex]->onStopDlog();
}

////////////////////////////////////////////////////////////////////////////////
// Subchannel addressing/labels (per subchannel).
////////////////////////////////////////////////////////////////////////////////

size_t getChannelLabelMaxLength(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabelMaxLength(subchannelIndex);
}

bool isValidSubchannelIndex(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isValidSubchannelIndex(subchannelIndex);
}

eez_err_t getChannelLabel(ChannelAddress channelAddress, const char *&label) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabel(subchannelIndex, label);
}

eez_err_t getChannelColor(ChannelAddress channelAddress, uint8_t &color) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelColor(subchannelIndex, color);
}

bool getRelayCycles(ChannelAddress channelAddress, uint32_t &relayCycles, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getRelayCycles(subchannelIndex, relayCycles, err);
}

size_t getChannelPinLabelMaxLength(ChannelAddress channelAddress, int pin) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelPinLabelMaxLength(subchannelIndex, pin);
}

const char *getDefaultChannelPinLabel(ChannelAddress channelAddress, int pin) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDefaultChannelPinLabel(subchannelIndex, pin);
}

eez_err_t getChannelPinLabel(ChannelAddress channelAddress, int pin, const char *&label) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelPinLabel(subchannelIndex, pin, label);
}

eez_err_t setChannelPinLabel(ChannelAddress channelAddress, int pin, const char *label, int length) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setChannelPinLabel(subchannelIndex, pin, label, length);
}

////////////////////////////////////////////////////////////////////////////////
// Switch matrix (implemented only by SMX46; row/column index, not subchannel-addressed).
////////////////////////////////////////////////////////////////////////////////

bool getSwitchMatrixNumRows(int slotIndex, int &numRows, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixNumRows(numRows, err);
}

bool setSwitchMatrixRowLabel(int slotIndex, int rowIndex, const char *label, int *err) {
    return g_slots[slotIndex]->setSwitchMatrixRowLabel(rowIndex, label, err);
}

bool getSwitchMatrixRowLabel(int slotIndex, int rowIndex, char *label, size_t labelLength, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixRowLabel(rowIndex, label, labelLength, err);
}

bool getSwitchMatrixNumColumns(int slotIndex, int &numColumns, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixNumColumns(numColumns, err);
}

bool setSwitchMatrixColumnLabel(int slotIndex, int columnIndex, const char *label, int *err) {
    return g_slots[slotIndex]->setSwitchMatrixColumnLabel(columnIndex, label, err);
}

bool getSwitchMatrixColumnLabel(int slotIndex, int columnIndex, char *label, size_t labelLength, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixColumnLabel(columnIndex, label, labelLength, err);
}

////////////////////////////////////////////////////////////////////////////////
// Slot-level (module) operations - no subchannel involved.
////////////////////////////////////////////////////////////////////////////////

uint16_t getModuleType(int slotIndex) {
    return g_slots[slotIndex]->moduleType;
}

const char *getModuleName(int slotIndex) {
    return g_slots[slotIndex]->moduleName;
}

const char *getModuleBrand(int slotIndex) {
    return g_slots[slotIndex]->moduleBrand;
}

uint8_t getNumPowerChannels(int slotIndex) {
    return g_slots[slotIndex]->numPowerChannels;
}

uint8_t getNumOtherChannels(int slotIndex) {
    return g_slots[slotIndex]->numOtherChannels;
}

bool isFirmwareInstalled(int slotIndex) {
    return g_slots[slotIndex]->firmwareInstalled;
}

void setFirmwareInstalled(int slotIndex, bool value) {
    g_slots[slotIndex]->firmwareInstalled = value;
}

uint16_t getModuleRevision(int slotIndex) {
    return g_slots[slotIndex]->moduleRevision;
}

void setModuleRevision(int slotIndex, uint16_t moduleRevision) {
    g_slots[slotIndex]->moduleRevision = moduleRevision;
}

bool isModuleEnabled(int slotIndex) {
    return g_slots[slotIndex]->enabled;
}

void setModuleEnabledField(int slotIndex, bool enabled) {
    g_slots[slotIndex]->enabled = enabled;
}

void setEnabled(int slotIndex, bool value) {
    g_slots[slotIndex]->setEnabled(value);
}

void setSlotIndexField(int slotIndex) {
    g_slots[slotIndex]->slotIndex = slotIndex;
}

void boot(int slotIndex) {
    g_slots[slotIndex]->boot();
}

void tick(int slotIndex) {
    g_slots[slotIndex]->tick();
}

void writeUnsavedData(int slotIndex) {
    g_slots[slotIndex]->writeUnsavedData();
}

void onPowerDown(int slotIndex) {
    g_slots[slotIndex]->onPowerDown();
}

void initChannels(int slotIndex) {
    g_slots[slotIndex]->initChannels();
}

void resetConfiguration(int slotIndex) {
    g_slots[slotIndex]->resetConfiguration();
}

void onLowPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param) {
    g_slots[slotIndex]->onLowPriorityThreadMessage(type, param);
}

void onHighPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param) {
    g_slots[slotIndex]->onHighPriorityThreadMessage(type, param);
}

eez::gui::Page *getPageFromId(int slotIndex, int pageId) {
    return g_slots[slotIndex]->getPageFromId(pageId);
}

void animatePageAppearance(int slotIndex, int previousPageId, int activePageId) {
    g_slots[slotIndex]->animatePageAppearance(previousPageId, activePageId);
}

int getSlotView(int slotIndex) {
    return g_slots[slotIndex]->getSlotView();
}

int getSlotSettingsPageId(int slotIndex) {
    return g_slots[slotIndex]->getSlotSettingsPageId();
}

int getLabelsAndColorsPageId(int slotIndex) {
    return g_slots[slotIndex]->getLabelsAndColorsPageId();
}

TestResult getTestResult(int slotIndex) {
    return g_slots[slotIndex]->getTestResult();
}

void setTestResult(int slotIndex, TestResult testResult) {
    g_slots[slotIndex]->setTestResult(testResult);
}

void setIdw(int slotIndex, uint32_t idw0, uint32_t idw1, uint32_t idw2) {
    g_slots[slotIndex]->idw0 = idw0;
    g_slots[slotIndex]->idw1 = idw1;
    g_slots[slotIndex]->idw2 = idw2;
}

uint32_t getIdw0(int slotIndex) {
    return g_slots[slotIndex]->idw0;
}

uint32_t getIdw1(int slotIndex) {
    return g_slots[slotIndex]->idw1;
}

uint32_t getIdw2(int slotIndex) {
    return g_slots[slotIndex]->idw2;
}

uint8_t getFirmwareMajorVersion(int slotIndex) {
    return g_slots[slotIndex]->firmwareMajorVersion;
}

uint8_t getFirmwareMinorVersion(int slotIndex) {
    return g_slots[slotIndex]->firmwareMinorVersion;
}

bool isFirmwareVersionAcquired(int slotIndex) {
    return g_slots[slotIndex]->firmwareVersionAcquired;
}

bool isFirmwareBasedModule(int slotIndex) {
    return g_slots[slotIndex]->firmareBasedModule;
}

void resetProfileToDefaults(int slotIndex, uint8_t *buffer) {
    g_slots[slotIndex]->resetProfileToDefaults(buffer);
}

void getProfileParameters(int slotIndex, uint8_t *buffer) {
    g_slots[slotIndex]->getProfileParameters(buffer);
}

void setProfileParameters(int slotIndex, uint8_t *buffer, bool mismatch, int recallOptions) {
    g_slots[slotIndex]->setProfileParameters(buffer, mismatch, recallOptions);
}

float getMaxTemperature(int slotIndex) {
    return g_slots[slotIndex]->getMaxTemperature();
}

bool measureTemperature(ChannelAddress channelAddress, float &temperature, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->measureTemperature(subchannelIndex, temperature, err);
}

int diskDriveInitialize(int slotIndex) {
    return g_slots[slotIndex]->diskDriveInitialize();
}

int diskDriveStatus(int slotIndex) {
    return g_slots[slotIndex]->diskDriveStatus();
}

int diskDriveRead(int slotIndex, uint8_t *buff, uint32_t sector) {
    return g_slots[slotIndex]->diskDriveRead(buff, sector);
}

int diskDriveWrite(int slotIndex, uint8_t *buff, uint32_t sector) {
    return g_slots[slotIndex]->diskDriveWrite(buff, sector);
}

int diskDriveIoctl(int slotIndex, uint8_t cmd, void *buff) {
    return g_slots[slotIndex]->diskDriveIoctl(cmd, buff);
}

const char *getLabelOrDefault(int slotIndex) {
    return g_slots[slotIndex]->getLabelOrDefault();
}

const char *getDefaultLabel(int slotIndex) {
    return g_slots[slotIndex]->getDefaultLabel();
}

const char *getLabel(int slotIndex) {
    return g_slots[slotIndex]->getLabel();
}

eez_err_t getLabel(int slotIndex, const char *&label) {
    return g_slots[slotIndex]->getLabel(label);
}

uint8_t getColor(int slotIndex) {
    return g_slots[slotIndex]->getColor();
}

eez_err_t getColor(int slotIndex, uint8_t &color) {
    return g_slots[slotIndex]->getColor(color);
}

eez_err_t setLabel(int slotIndex, const char *label, int length) {
    return g_slots[slotIndex]->setLabel(label, length);
}

eez_err_t setColor(int slotIndex, uint8_t color) {
    return g_slots[slotIndex]->setColor(color);
}

int getNumSubchannels(int slotIndex) {
    return g_slots[slotIndex]->getNumSubchannels();
}

int getSubchannelIndexFromRelativeChannelIndex(int slotIndex, int relativeChannelIndex) {
    return g_slots[slotIndex]->getSubchannelIndexFromRelativeChannelIndex(relativeChannelIndex);
}

const char *getPinoutFile(int slotIndex) {
    return g_slots[slotIndex]->getPinoutFile();
}

void copyTo(int slotIndex, int destSlotIndex) {
    g_slots[slotIndex]->copyTo(destSlotIndex);
}

bool isCopyToAvailable(int slotIndex) {
    return g_slots[slotIndex]->isCopyToAvailable();
}

bool writeProfileProperties(int slotIndex, psu::profile::WriteContext &ctx, const uint8_t *buffer) {
    return g_slots[slotIndex]->writeProfileProperties(ctx, buffer);
}

bool readProfileProperties(int slotIndex, psu::profile::ReadContext &ctx, uint8_t *buffer) {
    return g_slots[slotIndex]->readProfileProperties(ctx, buffer);
}

} // namespace channel_dispatcher
} // namespace psu
} // namespace eez
