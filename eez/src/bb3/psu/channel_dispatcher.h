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
#include <bb3/psu/channel.h>
#include <bb3/index.h>

namespace eez {

namespace psu {
namespace channel_dispatcher {

enum CouplingType { COUPLING_TYPE_NONE, COUPLING_TYPE_PARALLEL, COUPLING_TYPE_SERIES, COUPLING_TYPE_COMMON_GND, COUPLING_TYPE_SPLIT_RAILS };

////////////////////////////////////////////////////////////////////////////////
// Helper functions - not implemented in any Module.
////////////////////////////////////////////////////////////////////////////////

bool isCouplingTypeAllowed(CouplingType couplingType, int *err);
bool setCouplingType(CouplingType couplingType, int *err);
void setCouplingTypeInPsuThread(CouplingType couplingType);
CouplingType getCouplingType();
void setTrackingChannels(uint16_t trackingEnabled);

// Internal helpers, also used by psu::PsuModule power channel dispatch implementations.
float getTrackingValuePrecision(Unit unit, float value);
float roundTrackingValuePrecision(Unit unit, float value);
bool testOutputEnable(PowerChannel &channel, bool enable, bool &callTriggerAbort, int *err);
float getPowerMinLimit(ChannelAddress channelAddress);
void syncOutputEnable();
bool outputEnable(int numChannels, uint8_t *channels, bool enable, int *err);
void disableOutputForAllChannels();
void disableOutputForAllTrackingChannels();
void clearOtpProtection(int sensor);
void setOtpState(int sensor, int state);
void setOtpLevel(int sensor, float level);
void setOtpDelay(int sensor, float delay);

float *getDwellList(ChannelAddress channelAddress, uint16_t *listLength);
float *getVoltageList(ChannelAddress channelAddress, uint16_t *listLength);
float *getCurrentList(ChannelAddress channelAddress, uint16_t *listLength);
uint16_t getListCount(ChannelAddress channelAddress);
bool isListEmpty(ChannelAddress channelAddress);
bool areListLengthsEquivalent(ChannelAddress channelAddress);
bool areVoltageAndDwellListLengthsEquivalent(ChannelAddress channelAddress);
bool areCurrentAndDwellListLengthsEquivalent(ChannelAddress channelAddress);
bool areVoltageAndCurrentListLengthsEquivalent(ChannelAddress channelAddress);
void resetChannelList(ChannelAddress channelAddress);
void executionStartList(ChannelAddress channelAddress);
int maxListsSize(ChannelAddress channelAddress);
bool setListValue(ChannelAddress channelAddress, int16_t it, int *err);
bool isListActive(ChannelAddress channelAddress);
bool getCurrentDwellTime(ChannelAddress channelAddress, int32_t &remaining, uint32_t &total);
const char *copyChannelToChannel(int srcChannelIndex, int dstChannelIndex);
bool isRouteOpen(ChannelAddress channelAddress, int *err);
bool isRouteOpen(ChannelAddress channelAddress, bool &isRouteOpen, int *err);
bool isPowerChannel(ChannelAddress channelAddress);
bool getChannelAddressFromPowerChannelIndex(int powerChannelIndex, int &slotIndex, int &subchannelIndex);

////////////////////////////////////////////////////////////////////////////////
// Implemented in the power modules (DCM220, DCM224, DCP405) but not in any other module.
////////////////////////////////////////////////////////////////////////////////

bool isTrackingAllowed(ChannelAddress channelAddress, CouplingType couplingType, int *err);
float getValuePrecision(ChannelAddress channelAddress, Unit unit, float value);
float roundChannelValue(ChannelAddress channelAddress, Unit unit, float value);
float getUSet(ChannelAddress channelAddress);
float getUMon(ChannelAddress channelAddress);
float getUMonLast(ChannelAddress channelAddress);
float getUMonDac(ChannelAddress channelAddress);
float getUMonDacLast(ChannelAddress channelAddress);
float getUMonAdc(ChannelAddress channelAddress);
float getIMonAdc(ChannelAddress channelAddress);
float getULimit(ChannelAddress channelAddress);
float getUMaxLimit(ChannelAddress channelAddress);
float getUMin(ChannelAddress channelAddress);
float getUDef(ChannelAddress channelAddress);
float getUMax(ChannelAddress channelAddress);
float getUMaxOvpLimit(ChannelAddress channelAddress);
float getUMaxOvpLevel(ChannelAddress channelAddress);
float getUProtectionLevel(ChannelAddress channelAddress);
void setVoltage(ChannelAddress channelAddress, float voltage);
void setVoltageStep(ChannelAddress channelAddress, float voltageStep);
void setVoltageLimit(ChannelAddress channelAddress, float limit);
void setOvpParameters(ChannelAddress channelAddress, int state, int type, float level, float delay);
void setOvpState(ChannelAddress channelAddress, int state);
void setOvpType(ChannelAddress channelAddress, int type);
void setOvpLevel(ChannelAddress channelAddress, float level);
void setOvpDelay(ChannelAddress channelAddress, float delay);
float getISet(ChannelAddress channelAddress);
float getIMon(ChannelAddress channelAddress);
float getIMonLast(ChannelAddress channelAddress);
float getIMonDac(ChannelAddress channelAddress);
float getILimit(ChannelAddress channelAddress);
float getIMaxLimit(ChannelAddress channelAddress);
float getIMin(ChannelAddress channelAddress);
float getIDef(ChannelAddress channelAddress);
float getIMax(ChannelAddress channelAddress);
void setCurrent(ChannelAddress channelAddress, float current);
void setCurrentStep(ChannelAddress channelAddress, float currentStep);
void setCurrentLimit(ChannelAddress channelAddress, float limit);
float getCurrentLimit(ChannelAddress channelAddress);
void setOcpParameters(ChannelAddress channelAddress, int state, float delay);
void setOcpState(ChannelAddress channelAddress, int state);
void setOcpDelay(ChannelAddress channelAddress, float delay);
float getPowerLimit(ChannelAddress channelAddress);
float getPowerMaxLimit(ChannelAddress channelAddress);
float getPowerDefaultLimit(ChannelAddress channelAddress);
float getPowerProtectionLevel(ChannelAddress channelAddress);
void setPowerLimit(ChannelAddress channelAddress, float limit);
float getOppLevel(ChannelAddress channelAddress);
float getOppMinLevel(ChannelAddress channelAddress);
float getOppMaxLevel(ChannelAddress channelAddress);
float getOppDefaultLevel(ChannelAddress channelAddress);
void setOppParameters(ChannelAddress channelAddress, int state, float level, float delay);
void setOppState(ChannelAddress channelAddress, int state);
void setOppLevel(ChannelAddress channelAddress, float level);
void setOppDelay(ChannelAddress channelAddress, float delay);
void setVoltageRampDuration(ChannelAddress channelAddress, float duration);
void setCurrentRampDuration(ChannelAddress channelAddress, float duration);
void setOutputDelayDuration(ChannelAddress channelAddress, float duration);
void outputEnableOnNextSync(ChannelAddress channelAddress, bool enable);
void calibrationEnable(ChannelAddress channelAddress, bool enable);
void remoteSensingEnable(ChannelAddress channelAddress, bool enable);
void remoteProgrammingEnable(ChannelAddress channelAddress, bool enable);
bool isTripped(ChannelAddress channelAddress, int &powerChannelIndex);
bool isSignificantInputVoltageDetectedWhenChannellIsOff(ChannelAddress channelAddress, int &powerChannelIndex);
bool isErrorInputVoltageDetectedWhenChannellIsOff(ChannelAddress channelAddress, int &powerChannelIndex);
void clearProtection(ChannelAddress channelAddress);
void clearOvpProtection(ChannelAddress channelAddress);
void clearOcpProtection(ChannelAddress channelAddress);
void clearOppProtection(ChannelAddress channelAddress);
void clearOtpProtection(ChannelAddress channelAddress);
void disableProtection(ChannelAddress channelAddress);
bool isOvpTripped(ChannelAddress channelAddress);
bool isOcpTripped(ChannelAddress channelAddress);
bool isOppTripped(ChannelAddress channelAddress);
bool isOtpTripped(ChannelAddress channelAddress);
void setOtpParameters(ChannelAddress channelAddress, int state, float level, float delay);
void setDisplayViewSettings(ChannelAddress channelAddress, DisplayValue *displayValues, float ytViewRate);
TriggerMode getVoltageTriggerMode(ChannelAddress channelAddress);
void setVoltageTriggerMode(ChannelAddress channelAddress, TriggerMode mode);
TriggerMode getCurrentTriggerMode(ChannelAddress channelAddress);
void setCurrentTriggerMode(ChannelAddress channelAddress, TriggerMode mode);
bool getTriggerOutputState(ChannelAddress channelAddress);
void setTriggerOutputState(ChannelAddress channelAddress, bool enable);
TriggerOnListStop getTriggerOnListStop(ChannelAddress channelAddress);
void setTriggerOnListStop(ChannelAddress channelAddress, TriggerOnListStop value);
float getTriggerVoltage(ChannelAddress channelAddress);
void setTriggerVoltage(ChannelAddress channelAddress, float value);
float getTriggerCurrent(ChannelAddress channelAddress);
void setTriggerCurrent(ChannelAddress channelAddress, float value);
void setDwellList(ChannelAddress channelAddress, float *list, uint16_t listLength);
void setVoltageList(ChannelAddress channelAddress, float *list, uint16_t listLength);
void setCurrentList(ChannelAddress channelAddress, float *list, uint16_t listLength);
void setListCount(ChannelAddress channelAddress, uint16_t value);
void setCurrentRangeSelectionMode(ChannelAddress channelAddress, CurrentRangeSelectionMode mode);
void enableAutoSelectCurrentRange(ChannelAddress channelAddress, bool enable);
void setVoltageInPsuThread(int powerChannelIndex);
void setCurrentInPsuThread(int powerChannelIndex);
void setVoltageLimitInPsuThread(int powerChannelIndex);
void setCurrentLimitInPsuThread(int powerChannelIndex);
bool getSourcePwmState(ChannelAddress channelAddress, bool &enabled, int *err);
bool setSourcePwmState(ChannelAddress channelAddress, bool enabled, int *err);
int getPowerChannelIndex(ChannelAddress channelAddress);
const ChannelParams *getChannelParams(ChannelAddress channelAddress);
bool isRemoteProgrammingEnabled(ChannelAddress channelAddress);
bool isRemoteSensingEnabled(ChannelAddress channelAddress);
bool isCalibrationEnabled(ChannelAddress channelAddress);
bool isCalibrationExists(ChannelAddress channelAddress);
bool isTrackingEnabled(ChannelAddress channelAddress);
bool isTestFailed(ChannelAddress channelAddress);
bool isChannelOk(ChannelAddress channelAddress);
bool isChannelTripped(ChannelAddress channelAddress);
bool isPowerOk(ChannelAddress channelAddress);
bool hasSupportForCurrentDualRange(ChannelAddress channelAddress);
float getLowRangeMaxCurrent(ChannelAddress channelAddress);
float getHighRangeMaxCurrent(ChannelAddress channelAddress);
bool isAutoSelectCurrentRangeEnabled(ChannelAddress channelAddress);
CurrentRangeSelectionMode getCurrentRangeSelectionMode(ChannelAddress channelAddress);
uint8_t getCurrentCurrentRange(ChannelAddress channelAddress);
float getDualRangeMax(ChannelAddress channelAddress);
void setCurrentRange(ChannelAddress channelAddress, uint8_t currentRange);
bool isVoltageWithinRange(ChannelAddress channelAddress, float u);
bool isVoltageLimitExceeded(ChannelAddress channelAddress, float u);
bool isCurrentWithinRange(ChannelAddress channelAddress, float i);
bool isCurrentLimitExceeded(ChannelAddress channelAddress, float i);
bool isPowerLimitExceeded(ChannelAddress channelAddress, float u, float i, int *err);
bool isMaxCurrentLimited(ChannelAddress channelAddress);
MaxCurrentLimitCause getMaxCurrentLimitCause(ChannelAddress channelAddress);
const PowerChannel::Value *getUValue(ChannelAddress channelAddress);
const PowerChannel::Value *getIValue(ChannelAddress channelAddress);
float getVoltageStep(ChannelAddress channelAddress);
float getCurrentStep(ChannelAddress channelAddress);
// Raw (non-coupling/tracking-aware) setters, matching the pre-existing behavior of
// the SCPI SOUR:VOLT:STEP/SOUR:CURR:STEP commands, which write the step value for
// only the addressed channel. Prefer setVoltageStep/setCurrentStep (coupling/tracking
// aware) unless this exact narrower behavior is required.
void setVoltageStepRaw(ChannelAddress channelAddress, float step);
void setCurrentStepRaw(ChannelAddress channelAddress, float step);
float getVoltageRampDuration(ChannelAddress channelAddress);
float getCurrentRampDuration(ChannelAddress channelAddress);
float getOutputDelayDuration(ChannelAddress channelAddress);
ChannelMode getMode(ChannelAddress channelAddress);
const char *getModeStr(ChannelAddress channelAddress);
int getAdvancedOptionsPageId(ChannelAddress channelAddress);
int getOvpState(ChannelAddress channelAddress);
int getOvpType(ChannelAddress channelAddress);
float getOvpDelay(ChannelAddress channelAddress);
int getOcpState(ChannelAddress channelAddress);
float getOcpDelay(ChannelAddress channelAddress);
int getOppState(ChannelAddress channelAddress);
float getOppDelay(ChannelAddress channelAddress);
void getDisplayValues(ChannelAddress channelAddress, DisplayValue outDisplayValues[2]);
float getDisplayValueRange(ChannelAddress channelAddress, int displayValueIndex);
float getDisplayValueMaxRange(ChannelAddress channelAddress, int displayValueIndex);
float getYtViewRate(ChannelAddress channelAddress);
uint8_t getChannelColor(ChannelAddress channelAddress);
eez_err_t setChannelColor(ChannelAddress channelAddress, uint8_t color);
void getPowerStepValues(ChannelAddress channelAddress, StepValues *stepValues);
void setPowerEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode);
void resetChannelHistory(ChannelAddress channelAddress);
uint32_t getCurrentHistoryValuePosition(ChannelAddress channelAddress);
void setChannelOperBits(ChannelAddress channelAddress, int bitMask, bool on);
void setChannelQuesBits(ChannelAddress channelAddress, int bitMask, bool on);

#ifdef EEZ_PLATFORM_SIMULATOR
bool getLoadEnabled(ChannelAddress channelAddress);
void setLoadEnabled(ChannelAddress channelAddress, bool state);
float getLoad(ChannelAddress channelAddress);
void setLoad(ChannelAddress channelAddress, float load);
float getVoltProgExt(ChannelAddress channelAddress);
void setVoltProgExt(ChannelAddress channelAddress, float value);
#endif

void dumpDebugVariables(ChannelAddress channelAddress, scpi_t *context);

////////////////////////////////////////////////////////////////////////////////
// Implemented only by MIO168.
////////////////////////////////////////////////////////////////////////////////

bool getDigitalInputData(ChannelAddress channelAddress, uint8_t &data, int *err);
#ifdef EEZ_PLATFORM_SIMULATOR
bool setDigitalInputData(ChannelAddress channelAddress, uint8_t data, int *err);
#endif
bool getDigitalInputRange(ChannelAddress channelAddress, uint8_t pin, uint8_t &range, int *err);
bool setDigitalInputRange(ChannelAddress channelAddress, uint8_t pin, uint8_t range, int *err);
bool getDigitalInputSpeed(ChannelAddress channelAddress, uint8_t pin, uint8_t &speed, int *err);
bool setDigitalInputSpeed(ChannelAddress channelAddress, uint8_t pin, uint8_t speed, int *err);
bool getDigitalOutputData(ChannelAddress channelAddress, uint8_t &data, int *err);
bool setDigitalOutputData(ChannelAddress channelAddress, uint8_t data, int *err);
bool getSourceMode(ChannelAddress channelAddress, SourceMode &mode, int *err);
bool setSourceMode(ChannelAddress channelAddress, SourceMode mode, int *err);
bool getSourceCurrentRange(ChannelAddress channelAddress, uint8_t &range, int *err);
bool setSourceCurrentRange(ChannelAddress channelAddress, uint8_t range, int *err);
bool getSourceVoltageRange(ChannelAddress channelAddress, uint8_t &range, int *err);
bool setSourceVoltageRange(ChannelAddress channelAddress, uint8_t range, int *err);
bool getMeasureMode(ChannelAddress channelAddress, MeasureMode &mode, int *err);
bool setMeasureMode(ChannelAddress channelAddress, MeasureMode mode, int *err);
bool getMeasureCurrentRange(ChannelAddress channelAddress, uint8_t &range, int *err);
bool setMeasureCurrentRange(ChannelAddress channelAddress, uint8_t range, int *err);
bool getMeasureVoltageRange(ChannelAddress channelAddress, uint8_t &range, int *err);
bool setMeasureVoltageRange(ChannelAddress channelAddress, uint8_t range, int *err);
bool getMeasureNPLC(ChannelAddress channelAddress, float &nplc, int *err);
bool setMeasureNPLC(ChannelAddress channelAddress, float nplc, int *err);
bool getMeasureAperture(ChannelAddress channelAddress, float &aperture, int *err);
bool setMeasureAperture(ChannelAddress channelAddress, float aperture, int *err);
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
bool getSourcePwmFrequency(ChannelAddress channelAddress, float &frequency, int *err);  // DCM224 and MIO168
bool setSourcePwmFrequency(ChannelAddress channelAddress, float frequency, int *err);  // DCM224 and MIO168
bool getSourcePwmDuty(ChannelAddress channelAddress, float &duty, int *err);  // DCM224 and MIO168
bool setSourcePwmDuty(ChannelAddress channelAddress, float duty, int *err);  // DCM224 and MIO168
bool isOutputEnabled(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405 and MIO168
bool isOutputEnabled(ChannelAddress channelAddress, bool &enabled, int *err);
bool isVoltageCalibrationExists(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool isCurrentCalibrationExists(ChannelAddress channelAddress);  // general existence check (no current range)
bool isCurrentCalibrationExists(ChannelAddress channelAddress, uint8_t currentRange);  // DCM220, DCM224, DCP405 and MIO168
const char *getChannelLabel(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
const char *getChannelLabelOrDefault(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
const char *getDefaultChannelLabel(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
eez_err_t setChannelLabel(ChannelAddress channelAddress, const char *label, int length = -1);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
bool getCalibrationConfiguration(ChannelAddress channelAddress, CalibrationConfiguration &calConf, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool setCalibrationConfiguration(ChannelAddress channelAddress, const CalibrationConfiguration &calConf, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool getCalibrationRemark(ChannelAddress channelAddress, const char *&remark, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool getCalibrationDate(ChannelAddress channelAddress, uint32_t &date, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool isMicroAmperAllowedChannel(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405 and MIO168
bool isAmperAllowedChannel(ChannelAddress channelAddress);  // DCM220, DCM224, DCP405 and MIO168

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
// Calibration (per subchannel).
////////////////////////////////////////////////////////////////////////////////

bool loadChannelCalibration(ChannelAddress channelAddress, int *err);
bool saveChannelCalibration(ChannelAddress channelAddress, int *err);
void enableVoltageCalibration(ChannelAddress channelAddress, bool enable);
void enableCurrentCalibration(ChannelAddress channelAddress, bool enable);
bool isVoltageCalibrationEnabled(ChannelAddress channelAddress);
bool isCurrentCalibrationEnabled(ChannelAddress channelAddress);
void getDefaultCalibrationPoints(ChannelAddress channelAddress, CalibrationValueType type, unsigned int &numPoints, float *&points);
bool calibrationReadAdcValue(ChannelAddress channelAddress, float &adcValue, int *err);
bool calibrationMeasure(ChannelAddress channelAddress, float &measuredValue, int *err);
CalibrationValueType getCalibrationValueType(ChannelAddress channelAddress);
bool isCalibrationValueSource(ChannelAddress channelAddress);
void initChannelCalibration(ChannelAddress channelAddress);
void startChannelCalibration(ChannelAddress channelAddress);
void stopChannelCalibration(ChannelAddress channelAddress);
unsigned int getMaxCalibrationPoints(ChannelAddress channelAddress);
bool isConstantVoltageMode(ChannelAddress channelAddress);
const char *getCalibrationValueRangeDescription(ChannelAddress channelAddress);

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
FlashMethod getFlashMethod(int slotIndex);
bool isSpiCrcCalculationEnabled(int slotIndex);
uint32_t getSpiBaudRatePrescaler(int slotIndex);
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
void resync(int slotIndex);
void onSpiIrq(int slotIndex);
void onSpiDmaTransferCompleted(int slotIndex, int status);
void initChannels(int slotIndex);
void resetConfiguration(int slotIndex);
void onLowPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param);
void onHighPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param);
eez::gui::Page *getPageFromId(int slotIndex, int pageId);
void animatePageAppearance(int slotIndex, int previousPageId, int activePageId);
int getSlotView(int slotIndex, SlotViewType slotViewType, int cursor);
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
void setFirmwareVersionAcquired(int slotIndex, bool value);
bool isFirmwareBasedModule(int slotIndex);
void setFirmwareMajorVersion(int slotIndex, uint8_t value);
void setFirmwareMinorVersion(int slotIndex, uint8_t value);
void resetProfileToDefaults(int slotIndex, uint8_t *buffer);
void getProfileParameters(int slotIndex, uint8_t *buffer);
void setProfileParameters(int slotIndex, uint8_t *buffer, bool mismatch, int recallOptions);
bool getProfileOutputEnable(int slotIndex, uint8_t *buffer);
float getProfileUSet(int slotIndex, uint8_t *buffer);
float getProfileISet(int slotIndex, uint8_t *buffer);
void resetPowerChannelProfileToDefaults(ChannelAddress channelAddress, int powerChannelIndex, uint8_t *buffer);
void getPowerChannelProfileParameters(ChannelAddress channelAddress, int powerChannelIndex, uint8_t *buffer);
void setPowerChannelProfileParameters(ChannelAddress channelAddress, int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels);
bool testAutoRecallValuesMatch(ChannelAddress channelAddress, uint8_t *bufferRecall, uint8_t *bufferDefault);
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
bool isResyncSupported(int slotIndex);

bool writePowerChannelProfileProperties(int slotIndex, psu::profile::WriteContext &ctx, const uint8_t *buffer);
bool readPowerChannelProfileProperties(int slotIndex, psu::profile::ReadContext &ctx, uint8_t *buffer);
bool writeProfileProperties(int slotIndex, psu::profile::WriteContext &ctx, const uint8_t *buffer);
bool readProfileProperties(int slotIndex, psu::profile::ReadContext &ctx, uint8_t *buffer);

} // namespace channel_dispatcher
} // namespace psu
} // namespace eez
