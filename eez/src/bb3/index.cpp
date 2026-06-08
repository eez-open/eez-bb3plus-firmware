/*
* EEZ Generic Firmware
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

#include <eez/conf-internal.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
#include <ff_gen_drv.h>
#include <usbd_def.h>
#endif
#endif

#include <bb3/index.h>

#include <bb3/dib-dcp405/dib-dcp405.h>
#include <bb3/dib-dcm220/dib-dcm220.h>
#include <bb3/dib-dcm224/dib-dcm224.h>
#include <bb3/dib-mio168/dib-mio168.h>
#include <bb3/dib-prel6/dib-prel6.h>
#include <bb3/dib-smx46/dib-smx46.h>
#include <bb3/dib-mux14d/dib-mux14d.h>

#include <bb3/dib-generic/dib-generic.h>

#include <bb3/gui/document.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/persist_conf.h>

#include <scpi/scpi.h>

namespace eez {

bool g_isCol2Mode = false;
int g_slotIndexes[NUM_SLOTS] = { 0, 1, 2, 3, 4 };

using namespace gui;

////////////////////////////////////////////////////////////////////////////////

void Module::setEnabled(bool value) {
    enabled = value;
    psu::persist_conf::setSlotEnabled(slotIndex, value);
    updateSpiIrqPin(slotIndex);
}

TestResult Module::getTestResult() {
    return enabled ? testResult : TEST_SKIPPED;
}

void Module::setTestResult(TestResult testResult) {
    this->testResult = testResult;
    updateSpiIrqPin(slotIndex);
}

void Module::boot() {
    using namespace psu;

    if (numPowerChannels > 0) {
        for (int subchannelIndex = 0; subchannelIndex < numPowerChannels; subchannelIndex++) {
            PowerChannel::g_slotAndSubchannelIndexes[CH_NUM] = SlotAndSubchannelIndex{slotIndex, subchannelIndex};
            PowerChannel::g_channels[CH_NUM] = createPowerChannel(slotIndex, CH_NUM, subchannelIndex);
            PowerChannel::g_channels[CH_NUM]->initParams(moduleRevision);
            CH_NUM++;
        }
    }
}

psu::PowerChannel *Module::createPowerChannel(int slotIndex, int powerChannelIndex, int subchannelIndex) {
    return nullptr;
}

void Module::initChannels() {
}

void Module::tick() {
}

void Module::writeUnsavedData() {
}

void Module::onPowerDown() {
}

void Module::resync() {
}

void Module::onSpiIrq() {
}

void Module::onSpiDmaTransferCompleted(int status) {
}

gui::Page *Module::getPageFromId(int pageId) {
    return nullptr;
}

void Module::animatePageAppearance(int previousPageId, int activePageId) {
}

int Module::getSlotView(SlotViewType slotViewType, int slotIndex, int cursor) {
    if (slotViewType == SLOT_VIEW_TYPE_DEFAULT || slotViewType == SLOT_VIEW_TYPE_DEFAULT_2COL) {
        int isVert = psu::persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || psu::persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR;
        return isVert ? PAGE_ID_SLOT_NOT_INSTALLED : PAGE_ID_SLOT_NOT_INSTALLED;
    }

    assert (slotViewType == SLOT_VIEW_TYPE_MAX);
    return PAGE_ID_SLOT_NOT_INSTALLED;
}

int Module::getSlotSettingsPageId() {
    return PAGE_ID_NONE;
}

int Module::getLabelsAndColorsPageId() {
    return moduleType == MODULE_TYPE_NONE ? PAGE_ID_NONE : PAGE_ID_SLOT_LABELS_AND_COLORS;
}

void Module::onLowPriorityThreadMessage(uint8_t type, uint32_t param) {
}

void Module::onHighPriorityThreadMessage(uint8_t type, uint32_t param) {
}

void Module::resetPowerChannelProfileToDefaults(int powerChannelIndex, uint8_t *buffer) {
}

void Module::getPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer) {
}

void Module::setPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) {
}

bool Module::writePowerChannelProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer) {
    return true; 
}

bool Module::readPowerChannelProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer) {
    return false;
}

bool Module::getProfileOutputEnable(uint8_t *buffer) {
    return false;
}

float Module::getProfileUSet(uint8_t *buffer) {
    return NAN;
}

float Module::getProfileISet(uint8_t *buffer) {
    return NAN;
}

bool Module::testAutoRecallValuesMatch(uint8_t *bufferRecall, uint8_t *bufferDefault) {
    return true;
}

void Module::resetProfileToDefaults(uint8_t *buffer) {
    auto parameters = (ProfileParameters *)buffer;

    *parameters->label = 0;
    parameters->color = 0;
}

void Module::getProfileParameters(uint8_t *buffer) {
    auto parameters = (ProfileParameters *)buffer;

    stringCopy(parameters->label, sizeof(parameters->label), label);

    parameters->color = color;
}

void Module::setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions) {
    auto parameters = (ProfileParameters *)buffer;

    stringCopy(label, sizeof(label), parameters->label);

    color = parameters->color;
}

bool Module::writeProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer) {
    auto parameters = (ProfileParameters *)buffer;

    WRITE_PROPERTY("label", parameters->label);
    WRITE_PROPERTY("color", parameters->color);

    return true;
}

bool Module::readProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer) {
    auto parameters = (ProfileParameters *)buffer;

    READ_STRING_PROPERTY("label", parameters->label, SLOT_LABEL_MAX_LENGTH);
    READ_PROPERTY("color", parameters->color);

    return false;
}

void Module::resetConfiguration() {
    *label = 0;
    color = 0;
}

int Module::getNumSubchannels() {
    return numPowerChannels + numOtherChannels;
}

bool Module::isValidSubchannelIndex(int subchannelIndex) {
    return subchannelIndex >= 0 && subchannelIndex < getNumSubchannels();
}

int Module::getSubchannelIndexFromRelativeChannelIndex(int relativeChannelIndex) {
    return relativeChannelIndex;
}

const char *Module::getLabel() {
    return label;
}

const char *Module::getDefaultLabel() {
    return moduleName;
}

eez_err_t Module::getLabel(const char *&label) {
    label = this->label;
    return SCPI_RES_OK;
}

eez_err_t Module::setLabel(const char *value, int length) {
    if (length == -1) {
        length = strlen(value);
    }
    if (length > (int)SLOT_LABEL_MAX_LENGTH) {
        length = SLOT_LABEL_MAX_LENGTH;
    }
	stringCopy(label, length + 1, value);
    return SCPI_RES_OK;
}

uint8_t Module::getColor() {
    return color;
}

eez_err_t Module::getColor(uint8_t &color) {
    color = this->color;
    return SCPI_RES_OK;
}

eez_err_t Module::setColor(uint8_t value) {
    color = value;
    return SCPI_RES_OK;
}

size_t Module::getChannelLabelMaxLength(int subchannelIndex) {
    return 0;
}

const char *Module::getChannelLabel(int subchannelIndex) {
    return "";
}

const char *Module::getDefaultChannelLabel(int subchannelIndex) {
    return "";
}

eez_err_t Module::getChannelLabel(int subchannelIndex, const char *&label) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t Module::setChannelLabel(int subchannelIndex, const char *label, int length) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

size_t Module::getChannelPinLabelMaxLength(int subchannelIndex, int pin) {
    return 0;
}

const char *Module::getDefaultChannelPinLabel(int subchannelIndex, int pin) {
    return "";
}

eez_err_t Module::getChannelPinLabel(int subchannelIndex, int pin, const char *&label) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t Module::setChannelPinLabel(int subchannelIndex, int pin, const char *label, int length) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

uint8_t Module::getChannelColor(int subchannelIndex) {
    return 0;
}

eez_err_t Module::getChannelColor(int subchannelIndex, uint8_t &color) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t Module::setChannelColor(int subchannelIndex, uint8_t color) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

bool Module::getDigitalInputData(int subchannelIndex, uint8_t &data, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

#ifdef EEZ_PLATFORM_SIMULATOR
bool Module::setDigitalInputData(int subchannelIndex, uint8_t data, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;    
}
#endif

bool Module::getDigitalInputRange(int subchannelIndex, uint8_t pin, uint8_t &range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setDigitalInputRange(int subchannelIndex, uint8_t pin, uint8_t range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getDigitalInputSpeed(int subchannelIndex, uint8_t pin, uint8_t &speed, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setDigitalInputSpeed(int subchannelIndex, uint8_t pin, uint8_t speed, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getDigitalOutputData(int subchannelIndex, uint8_t &data, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setDigitalOutputData(int subchannelIndex, uint8_t data, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSourceMode(int subchannelIndex, SourceMode &mode, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSourceMode(int subchannelIndex, SourceMode mode, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSourceCurrentRange(int subchannelIndex, uint8_t &range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSourceCurrentRange(int subchannelIndex, uint8_t range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSourceVoltageRange(int subchannelIndex, uint8_t &range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSourceVoltageRange(int subchannelIndex, uint8_t range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getMeasureMode(int subchannelIndex, MeasureMode &mode, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setMeasureMode(int subchannelIndex, MeasureMode mode, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getMeasureCurrentRange(int subchannelIndex, uint8_t &range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setMeasureCurrentRange(int subchannelIndex, uint8_t range, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getMeasureVoltageRange(int subchannelIndex, uint8_t &range, int *err) {
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool Module::setMeasureVoltageRange(int subchannelIndex, uint8_t range, int *err) {
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool Module::getMeasureNPLC(int subchannelIndex, float &nplc, int *err) {
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool Module::setMeasureNPLC(int subchannelIndex, float nplc, int *err) {
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool Module::getMeasureAperture(int subchannelIndex, float &nplc, int *err) {
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool Module::setMeasureAperture(int subchannelIndex, float nplc, int *err) {
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool Module::isRouteOpen(int subchannelIndex, bool &isRouteOpen, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::routeOpen(ChannelList channelList, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::routeClose(ChannelList channelList, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::routeCloseExclusive(ChannelList channelList, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSwitchMatrixNumRows(int &numRows, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSwitchMatrixNumColumns(int &numColumns, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSwitchMatrixRowLabel(int subchannelIndex, const char *label, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSwitchMatrixRowLabel(int subchannelIndex, char *label, size_t labelLength, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSwitchMatrixColumnLabel(int subchannelIndex, const char *label, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSwitchMatrixColumnLabel(int subchannelIndex, char *label, size_t labelLength, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getRelayCycles(int subchannelIndex, uint32_t &relayCycles, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::outputEnable(int subchannelIndex, bool enable, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::isOutputEnabled(int subchannelIndex, bool &enabled, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getVoltage(int subchannelIndex, float &value, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setVoltage(int subchannelIndex, float value, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getMeasuredVoltage(int subchannelIndex, float &value, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

void Module::getVoltageStepValues(int subchannelIndex, StepValues *stepValues, bool calibrationMode) {
    stepValues->values = nullptr;
    stepValues->count = 0;
    stepValues->unit = UNIT_VOLT;

    stepValues->encoderSettings.accelerationEnabled = false;
    stepValues->encoderSettings.range = 40.0f;
    stepValues->encoderSettings.step = 0.005f;

    stepValues->encoderSettings.mode = ENCODER_MODE_AUTO;
}

void Module::setVoltageEncoderMode(int subchannelIndex, EncoderMode encoderMode) {
}

float Module::getVoltageResolution(int subchannelIndex) {
    return NAN;
}

float Module::getVoltageMinValue(int subchannelIndex) {
    return NAN;
}

float Module::getVoltageMaxValue(int subchannelIndex) {
    return NAN;
}

bool Module::isConstantVoltageMode(int subchannelIndex) {
    return false;
}

bool Module::isVoltageCalibrationExists(int subchannelIndex) {
    return false;
}

bool Module::isVoltageCalibrationEnabled(int subchannelIndex) {
    return false;
}

void Module::enableVoltageCalibration(int subchannelIndex, bool enable) {
}

bool Module::getCurrent(int subchannelIndex, float &value, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setCurrent(int subchannelIndex, float value, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getMeasuredCurrent(int subchannelIndex, float &value, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

void Module::getCurrentStepValues(int subchannelIndex, StepValues *stepValues, bool calibrationMode, bool highRange) {
    stepValues->values = nullptr;
    stepValues->count = 0;
    stepValues->unit = UNIT_AMPER;

    stepValues->encoderSettings.accelerationEnabled = false;
    stepValues->encoderSettings.range = 5.0f;
    stepValues->encoderSettings.step = 0.0005f;
    
    stepValues->encoderSettings.mode = ENCODER_MODE_AUTO;
}

void Module::setCurrentEncoderMode(int subchannelIndex, EncoderMode encoderMode) {
}


float Module::getCurrentResolution(int subchannelIndex) {
    return NAN;
}

float Module::getCurrentMinValue(int subchannelIndex) {
    return NAN;
}

float Module::getCurrentMaxValue(int subchannelIndex) {
    return NAN;
}

bool Module::isCurrentCalibrationExists(int subchannelIndex) {
    return false;
}

bool Module::isCurrentCalibrationEnabled(int subchannelIndex) {
    return false;
}

void Module::enableCurrentCalibration(int subchannelIndex, bool enable) {
}

bool Module::loadChannelCalibration(int subchannelIndex, int *err) {
    return true;
}

bool Module::saveChannelCalibration(int subchannelIndex, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

void Module::initChannelCalibration(int subchannelIndex) {
}

void Module::startChannelCalibration(int subchannelIndex) {
}

bool Module::calibrationReadAdcValue(int subchannelIndex, float &adcValue, int *err) {
    adcValue = 0.0f;
    return true;
}

bool Module::calibrationMeasure(int subchannelIndex, float &measuredValue, int *err) {
    if (err) {
        *err = SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
    }
    return false;
}

void Module::stopChannelCalibration(int subchannelIndex) {
}

unsigned int Module::getMaxCalibrationPoints(int m_subchannelIndex) {
    return MAX_CALIBRATION_POINTS;
}

CalibrationValueType Module::getCalibrationValueType(int subchannelIndex) {
    return CALIBRATION_VALUE_U;
}

const char *Module::getCalibrationValueRangeDescription(int subchannelIndex) {
    return nullptr;
}

bool Module::isCalibrationValueSource(int subchannelIndex) {
    return true;
}

void Module::getDefaultCalibrationPoints(int subchannelIndex, CalibrationValueType type, unsigned int &numPoints, float *&points) {
    numPoints = 0;
    points = nullptr;
}

bool Module::getCalibrationConfiguration(int subchannelIndex, CalibrationConfiguration &calConf, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setCalibrationConfiguration(int subchannelIndex, const CalibrationConfiguration &calConf, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getCalibrationRemark(int subchannelIndex, const char *&calibrationRemark, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getCalibrationDate(int subchannelIndex, uint32_t &calibrationDate, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

int Module::getNumDlogResources(int subchannelIndex) {
    return 0;
}

DlogResourceType Module::getDlogResourceType(int subchannelIndex, int resourceIndex) {
    return DLOG_RESOURCE_TYPE_NONE;
}

dlog_file::DataType Module::getDlogResourceDataType(int subchannelIndex, int resourceIndex) {
    return dlog_file::DATA_TYPE_FLOAT;
}

double Module::getDlogResourceTransformOffset(int subchannelIndex, int resourceIndex) {
    return 0.0;
}

double Module::getDlogResourceTransformScale(int subchannelIndex, int resourceIndex) {
    return 1.0;
}

const char *Module::getDlogResourceLabel(int subchannelIndex, int resourceIndex) {
    return "";
}

float Module::getDlogResourceMinPeriod(int subchannelIndex, int resourceIndex) {
    return NAN;
}

bool Module::isDlogPeriodAllowed(int subchannelIndex, int resourceIndex, float period) {
    return true;
}

void Module::onStartDlog() {
}

void Module::onStopDlog() {
}

int Module::getNumFunctionGeneratorResources(int subchannelIndex) {
	return 0;
}

FunctionGeneratorResourceType Module::getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) {
	return FUNCTION_GENERATOR_RESOURCE_TYPE_NONE;
}

bool Module::getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;    
}

bool Module::setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;    
}

const char *Module::getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) {
	return nullptr;
}

void Module::getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
	min = 0;
	max = 0;
}

void Module::getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues) {
	min = 0;
	max = 0;
}

int Module::diskDriveInitialize() {
    return 1; // STA_NOINIT
}

int Module::diskDriveStatus() {
    return 1; // STA_NOINIT
}

int Module::diskDriveRead(uint8_t *buff, uint32_t sector) {
    return 1; // RES_ERROR
}

int Module::diskDriveWrite(uint8_t *buff, uint32_t sector) {
    return 1; // RES_ERROR
}

int Module::diskDriveIoctl(uint8_t cmd, void *buff) {
    return 1; // RES_ERROR
}

bool Module::getSourcePwmState(int subchannelIndex, bool &enabled, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSourcePwmState(int subchannelIndex, bool enabled, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSourcePwmFrequency(int subchannelIndex, float &frequency, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSourcePwmFrequency(int subchannelIndex, float frequency, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::getSourcePwmDuty(int subchannelIndex, float &duty, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

bool Module::setSourcePwmDuty(int subchannelIndex, float duty, int *err) {
    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }
    return false;
}

const char *Module::getPinoutFile() {
    return nullptr;
}

bool Module::measureTemperature(int subchannelIndex, float &temperature, int *err) {
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool Module::isCopyToAvailable() {
    return false;
}

void Module::copyTo(int slotIndex) {
}

bool Module::isMicroAmperAllowed(int subchannelIndex) {
	return false;
}

bool Module::isAmperAllowed(int subchannelIndex) {
	return false;
}

float Module::getMaxTemperature() {
    return 25.0f;
}

////////////////////////////////////////////////////////////////////////////////

struct NoneModule : public Module {
public:
    NoneModule() {
        moduleType = MODULE_TYPE_NONE;
        moduleName = "None";
        moduleBrand = "None";
        flashMethod = FLASH_METHOD_NONE;
        spiBaudRatePrescaler = 0;
        spiCrcCalculationEnable = false;
        numPowerChannels = 0;
        numOtherChannels = 0;
        isResyncSupported = false;
    }
};

static NoneModule noneModule;

Module *g_slots[NUM_SLOTS] = { &noneModule, &noneModule, &noneModule, &noneModule, &noneModule };


////////////////////////////////////////////////////////////////////////////////

uint16_t getLatestModuleRevision(uint16_t moduleType) {
    if (moduleType == MODULE_TYPE_DCP405) return MODULE_REVISION_DCP405_PLUS_R1B1;
    if (moduleType == MODULE_TYPE_DCM220) return MODULE_REVISION_DCM220_R2B4;
    if (moduleType == MODULE_TYPE_DCM224) return MODULE_REVISION_DCM224_R3B2;
    if (moduleType == MODULE_TYPE_MIO168) return MODULE_REVISION_MIO168_R1B1;
    if (moduleType == MODULE_TYPE_PREL6) return MODULE_REVISION_PREL6_R1B2;
    if (moduleType == MODULE_TYPE_SMX46) return MODULE_REVISION_SMX46_R1B2;
    if (moduleType == MODULE_TYPE_MUX14D) return MODULE_REVISION_MUX14D_R1B2;
    return 0;
}

Module *createModule(uint16_t moduleType) {
    if (moduleType == MODULE_TYPE_DCP405) return dcp405::createModule();
    if (moduleType == MODULE_TYPE_DCM220) return dcm220::createModule();
    if (moduleType == MODULE_TYPE_DCM224) return dcm224::createModule();
    if (moduleType == MODULE_TYPE_MIO168) return dib_mio168::createModule();
    if (moduleType == MODULE_TYPE_PREL6) return dib_prel6::createModule();
    if (moduleType == MODULE_TYPE_SMX46) return dib_smx46::createModule();
    if (moduleType == MODULE_TYPE_MUX14D) return dib_mux14d::createModule();
    if (moduleType >= MODULE_TYPE_GENERIC) return dib_generic::createModule(moduleType);
    return &noneModule;    
}

int getNumModules() {
    int count = 0;
    for (int i = 0; i < NUM_SLOTS; i++) {
        if (psu::channel_dispatcher::getModuleType(i) != MODULE_TYPE_NONE) {
            count++;
        }
    }
    return count;
}

void getModuleSerialInfo(uint8_t slotIndex, char *serialStr) {
    uint32_t idw0 = psu::channel_dispatcher::getIdw0(slotIndex);
    uint32_t idw1 = psu::channel_dispatcher::getIdw1(slotIndex);
    uint32_t idw2 = psu::channel_dispatcher::getIdw2(slotIndex);
    if (idw0 != 0 || idw1 != 0 || idw2 != 0) {
        snprintf(serialStr, 9, "%08X", (unsigned int)idw0);
        snprintf(serialStr + 8, 9, "%08X", (unsigned int)idw1);
        snprintf(serialStr + 16, 9, "%08X", (unsigned int)idw2);
    } else {
        snprintf(serialStr, 9, "N/A");
    }
}

bool hexStringToNumber(const char *str, uint32_t &num, int *err) {
    num = 0;
    for (int i = 0; i < 8; i++) {
        if (str[i] >= '0' && str[i] <= '9') {
            num = num * 16 + (str[i] - '0');
        } else if (str[i] >= 'A' && str[i] <= 'F') {
            num = num * 16 + (10 + str[i] - 'F');
        } else if (str[i] >= 'a' && str[i] <= 'f') {
            num = num * 16 + (10 + str[i] - 'a');
        } else {
            if (err) {
                *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
            return false;
        }
    }
    return true;
}

bool setModuleSerialInfo(uint8_t slotIndex, const char *serialStr, size_t serialStrLen, int *err) {
    if (psu::channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_DCP405) {
        if (err) {
            *err = SCPI_ERROR_EXECUTION_ERROR;
        }
        return false;
    }

    if (serialStrLen != 24) {
        if (err) {
            *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        return false;
    }

    uint32_t idw0;
    if (!hexStringToNumber(serialStr, idw0, err)) {
        if (err) {
            *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        return false;
    }

    uint32_t idw1;
    if (!hexStringToNumber(serialStr + 8, idw1, err)) {
        if (err) {
            *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        return false;
    }

    uint32_t idw2;
    if (!hexStringToNumber(serialStr + 16, idw2, err)) {
        if (err) {
            *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        return false;
    }

    psu::channel_dispatcher::setIdw(slotIndex, idw0, idw1, idw2);

    psu::persist_conf::saveSerialNo(slotIndex);

    return true;
}

} // namespace eez
