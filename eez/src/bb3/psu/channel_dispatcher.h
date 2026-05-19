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


#include <bb3/psu/persist_conf.h>
#include <bb3/psu/temp_sensor.h>
#include <bb3/psu/channel.h>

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
bool testOutputEnable(Channel &channel, bool enable, bool &callTriggerAbort, int *err);
float getPowerMinLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
void syncOutputEnable();
bool outputEnable(int numChannels, uint8_t *channels, bool enable, int *err);
void disableOutputForAllChannels();
void disableOutputForAllTrackingChannels();
void clearOtpProtection(int sensor);
void setOtpState(int sensor, int state);
void setOtpLevel(int sensor, float level);
void setOtpDelay(int sensor, float delay);

float *getDwellList(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t *listLength);
float *getVoltageList(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t *listLength);
float *getCurrentList(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t *listLength);
uint16_t getListCount(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isListEmpty(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool areListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool areVoltageAndDwellListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool areCurrentAndDwellListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool areVoltageAndCurrentListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex);
void resetChannelList(SlotAndSubchannelIndex slotAndSubchannelIndex);
void executionStartList(SlotAndSubchannelIndex slotAndSubchannelIndex);
int maxListsSize(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool setListValue(SlotAndSubchannelIndex slotAndSubchannelIndex, int16_t it, int *err);
bool isListActive(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool getCurrentDwellTime(SlotAndSubchannelIndex slotAndSubchannelIndex, int32_t &remaining, uint32_t &total);
const char *copyChannelToChannel(int srcChannelIndex, int dstChannelIndex);
bool isRouteOpen(SlotAndSubchannelIndex slotAndSubchannelIndex, int *err);
bool isPowerChannel(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool getSlotAndSubchannelIndexFromChannelIndex(int channelIndex, int &slotIndex, int &subchannelIndex);

////////////////////////////////////////////////////////////////////////////////
// Implemented in the power modules (DCM220, DCM224, DCP405) but not in any other module.
////////////////////////////////////////////////////////////////////////////////

bool isTrackingAllowed(SlotAndSubchannelIndex slotAndSubchannelIndex, CouplingType couplingType, int *err);
float getValuePrecision(SlotAndSubchannelIndex slotAndSubchannelIndex, Unit unit, float value);
float roundChannelValue(SlotAndSubchannelIndex slotAndSubchannelIndex, Unit unit, float value);
float getUSet(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMon(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMonLast(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMonDac(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMonDacLast(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMonAdc(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIMonAdc(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getULimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMaxLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMin(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUDef(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMax(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMaxOvpLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUMaxOvpLevel(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getUProtectionLevel(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float voltage);
void setVoltageStep(SlotAndSubchannelIndex slotAndSubchannelIndex, float voltageStep);
void setVoltageLimit(SlotAndSubchannelIndex slotAndSubchannelIndex, float limit);
void setOvpParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, int type, float level, float delay);
void setOvpState(SlotAndSubchannelIndex slotAndSubchannelIndex, int state);
void setOvpType(SlotAndSubchannelIndex slotAndSubchannelIndex, int type);
void setOvpLevel(SlotAndSubchannelIndex slotAndSubchannelIndex, float level);
void setOvpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex, float delay);
float getISet(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIMon(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIMonLast(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIMonDac(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getILimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIMaxLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIMin(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIDef(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getIMax(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float current);
void setCurrentStep(SlotAndSubchannelIndex slotAndSubchannelIndex, float currentStep);
void setCurrentLimit(SlotAndSubchannelIndex slotAndSubchannelIndex, float limit);
float getCurrentLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setOcpParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, float delay);
void setOcpState(SlotAndSubchannelIndex slotAndSubchannelIndex, int state);
void setOcpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex, float delay);
float getPowerLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getPowerMaxLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getPowerDefaultLimit(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getPowerProtectionLevel(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setPowerLimit(SlotAndSubchannelIndex slotAndSubchannelIndex, float limit);
float getOppLevel(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOppMinLevel(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOppMaxLevel(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOppDefaultLevel(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setOppParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, float level, float delay);
void setOppState(SlotAndSubchannelIndex slotAndSubchannelIndex, int state);
void setOppLevel(SlotAndSubchannelIndex slotAndSubchannelIndex, float level);
void setOppDelay(SlotAndSubchannelIndex slotAndSubchannelIndex, float delay);
void setVoltageRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex, float duration);
void setCurrentRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex, float duration);
void setOutputDelayDuration(SlotAndSubchannelIndex slotAndSubchannelIndex, float duration);
void outputEnableOnNextSync(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
void calibrationEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
void remoteSensingEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
void remoteProgrammingEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
bool isTripped(SlotAndSubchannelIndex slotAndSubchannelIndex, int &channelIndex);
bool isErrorInputVoltageDetectedWhenChannellIsOff(SlotAndSubchannelIndex slotAndSubchannelIndex, int &channelIndex);
void clearProtection(SlotAndSubchannelIndex slotAndSubchannelIndex);
void clearOvpProtection(SlotAndSubchannelIndex slotAndSubchannelIndex);
void clearOcpProtection(SlotAndSubchannelIndex slotAndSubchannelIndex);
void clearOppProtection(SlotAndSubchannelIndex slotAndSubchannelIndex);
void clearOtpProtection(SlotAndSubchannelIndex slotAndSubchannelIndex);
void disableProtection(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isOvpTripped(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isOcpTripped(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isOppTripped(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isOtpTripped(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setOtpParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, float level, float delay);
void setDisplayViewSettings(SlotAndSubchannelIndex slotAndSubchannelIndex, DisplayValue *displayValues, float ytViewRate);
TriggerMode getVoltageTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setVoltageTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, TriggerMode mode);
TriggerMode getCurrentTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setCurrentTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, TriggerMode mode);
bool getTriggerOutputState(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setTriggerOutputState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
TriggerOnListStop getTriggerOnListStop(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setTriggerOnListStop(SlotAndSubchannelIndex slotAndSubchannelIndex, TriggerOnListStop value);
float getTriggerVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setTriggerVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float value);
float getTriggerCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setTriggerCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float value);
void setDwellList(SlotAndSubchannelIndex slotAndSubchannelIndex, float *list, uint16_t listLength);
void setVoltageList(SlotAndSubchannelIndex slotAndSubchannelIndex, float *list, uint16_t listLength);
void setCurrentList(SlotAndSubchannelIndex slotAndSubchannelIndex, float *list, uint16_t listLength);
void setListCount(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t value);
void setCurrentRangeSelectionMode(SlotAndSubchannelIndex slotAndSubchannelIndex, CurrentRangeSelectionMode mode);
void enableAutoSelectCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
void setVoltageInPsuThread(int channelIndex);
void setCurrentInPsuThread(int channelIndex);
void setVoltageLimitInPsuThread(int channelIndex);
void setCurrentLimitInPsuThread(int channelIndex);
bool getSourcePwmState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool &enabled, int *err);
bool setSourcePwmState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enabled, int *err);
int getChannelIndex(SlotAndSubchannelIndex slotAndSubchannelIndex);
const ChannelParams *getChannelParams(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isRemoteProgrammingEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isRemoteSensingEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isCalibrationEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isTrackingEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isTestFailed(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isChannelOk(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isChannelTripped(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isPowerOk(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool hasSupportForCurrentDualRange(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isAutoSelectCurrentRangeEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
CurrentRangeSelectionMode getCurrentRangeSelectionMode(SlotAndSubchannelIndex slotAndSubchannelIndex);
uint8_t getCurrentCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getDualRangeMax(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t currentRange);
bool isVoltageWithinRange(SlotAndSubchannelIndex slotAndSubchannelIndex, float u);
bool isVoltageLimitExceeded(SlotAndSubchannelIndex slotAndSubchannelIndex, float u);
bool isCurrentWithinRange(SlotAndSubchannelIndex slotAndSubchannelIndex, float i);
bool isCurrentLimitExceeded(SlotAndSubchannelIndex slotAndSubchannelIndex, float i);
bool isPowerLimitExceeded(SlotAndSubchannelIndex slotAndSubchannelIndex, float u, float i, int *err);
bool isMaxCurrentLimited(SlotAndSubchannelIndex slotAndSubchannelIndex);
MaxCurrentLimitCause getMaxCurrentLimitCause(SlotAndSubchannelIndex slotAndSubchannelIndex);
const Channel::Value *getUValue(SlotAndSubchannelIndex slotAndSubchannelIndex);
const Channel::Value *getIValue(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getVoltageStep(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getCurrentStep(SlotAndSubchannelIndex slotAndSubchannelIndex);
// Raw (non-coupling/tracking-aware) setters, matching the pre-existing behavior of
// the SCPI SOUR:VOLT:STEP/SOUR:CURR:STEP commands, which write the step value for
// only the addressed channel. Prefer setVoltageStep/setCurrentStep (coupling/tracking
// aware) unless this exact narrower behavior is required.
void setVoltageStepRaw(SlotAndSubchannelIndex slotAndSubchannelIndex, float step);
void setCurrentStepRaw(SlotAndSubchannelIndex slotAndSubchannelIndex, float step);
float getVoltageRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getCurrentRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOutputDelayDuration(SlotAndSubchannelIndex slotAndSubchannelIndex);
ChannelMode getMode(SlotAndSubchannelIndex slotAndSubchannelIndex);
const char *getModeStr(SlotAndSubchannelIndex slotAndSubchannelIndex);
int getAdvancedOptionsPageId(SlotAndSubchannelIndex slotAndSubchannelIndex);
int getOvpState(SlotAndSubchannelIndex slotAndSubchannelIndex);
int getOvpType(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isOvpHwOvpDeactivated(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOvpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex);
int getOcpState(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOcpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex);
int getOppState(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOppDelay(SlotAndSubchannelIndex slotAndSubchannelIndex);
void getDisplayValues(SlotAndSubchannelIndex slotAndSubchannelIndex, DisplayValue outDisplayValues[2]);
float getDisplayValueRange(SlotAndSubchannelIndex slotAndSubchannelIndex, int displayValueIndex);
float getDisplayValueMaxRange(SlotAndSubchannelIndex slotAndSubchannelIndex, int displayValueIndex);
float getYtViewRate(SlotAndSubchannelIndex slotAndSubchannelIndex);
DprogState getDprogState(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setDprogState(SlotAndSubchannelIndex slotAndSubchannelIndex, DprogState state);
uint8_t getChannelColor(SlotAndSubchannelIndex slotAndSubchannelIndex);
eez_err_t setChannelColor(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t color);
void getPowerStepValues(SlotAndSubchannelIndex slotAndSubchannelIndex, StepValues *stepValues);
void setPowerEncoderMode(SlotAndSubchannelIndex slotAndSubchannelIndex, EncoderMode encoderMode);
void resetChannelHistory(SlotAndSubchannelIndex slotAndSubchannelIndex);
uint32_t getCurrentHistoryValuePosition(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setChannelOperBits(SlotAndSubchannelIndex slotAndSubchannelIndex, int bitMask, bool on);
void setChannelQuesBits(SlotAndSubchannelIndex slotAndSubchannelIndex, int bitMask, bool on);

#ifdef EEZ_PLATFORM_SIMULATOR
bool getLoadEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setLoadEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex, bool state);
float getLoad(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setLoad(SlotAndSubchannelIndex slotAndSubchannelIndex, float load);
float getVoltProgExt(SlotAndSubchannelIndex slotAndSubchannelIndex);
void setVoltProgExt(SlotAndSubchannelIndex slotAndSubchannelIndex, float value);
#endif

void dumpDebugVariables(SlotAndSubchannelIndex slotAndSubchannelIndex, scpi_t *context);

////////////////////////////////////////////////////////////////////////////////
// Implemented only by MIO168.
////////////////////////////////////////////////////////////////////////////////

bool getDigitalInputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &data, int *err);
#ifdef EEZ_PLATFORM_SIMULATOR
bool setDigitalInputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t data, int *err);
#endif
bool getDigitalInputRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t &range, int *err);
bool setDigitalInputRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t range, int *err);
bool getDigitalInputSpeed(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t &speed, int *err);
bool setDigitalInputSpeed(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t speed, int *err);
bool getDigitalOutputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &data, int *err);
bool setDigitalOutputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t data, int *err);
bool getSourceMode(SlotAndSubchannelIndex slotAndSubchannelIndex, SourceMode &mode, int *err);
bool setSourceMode(SlotAndSubchannelIndex slotAndSubchannelIndex, SourceMode mode, int *err);
bool getSourceCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err);
bool setSourceCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err);
bool getSourceVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err);
bool setSourceVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err);
bool getMeasureMode(SlotAndSubchannelIndex slotAndSubchannelIndex, MeasureMode &mode, int *err);
bool setMeasureMode(SlotAndSubchannelIndex slotAndSubchannelIndex, MeasureMode mode, int *err);
bool getMeasureCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err);
bool setMeasureCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err);
bool getMeasureVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err);
bool setMeasureVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err);
bool getMeasureNPLC(SlotAndSubchannelIndex slotAndSubchannelIndex, float &nplc, int *err);
bool setMeasureNPLC(SlotAndSubchannelIndex slotAndSubchannelIndex, float nplc, int *err);
bool getMeasureAperture(SlotAndSubchannelIndex slotAndSubchannelIndex, float &aperture, int *err);
bool setMeasureAperture(SlotAndSubchannelIndex slotAndSubchannelIndex, float aperture, int *err);
bool getCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err);
bool setCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float value, int *err);
void getCurrentStepValues(SlotAndSubchannelIndex slotAndSubchannelIndex, StepValues *stepValues, bool calibrationMode);
void setCurrentEncoderMode(SlotAndSubchannelIndex slotAndSubchannelIndex, EncoderMode encoderMode);
float getCurrentResolution(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getCurrentMinValue(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getCurrentMaxValue(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool getMeasuredVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err);
bool getMeasuredCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err);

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

bool outputEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable, int *err);  // DCM220, DCM224, DCP405 and MIO168
bool getTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, TriggerMode &mode, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool setTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, TriggerMode mode, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool routeOpen(ChannelList channelList, int *err);  // MUX14D, PREL6 and SMX46
bool routeClose(ChannelList channelList, int *err);  // MUX14D, PREL6 and SMX46
bool routeCloseExclusive(ChannelList channelList, int *err);  // MUX14D and PREL6
bool getVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err);  // MIO168 and SMX46
bool setVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float value, int *err);  // MIO168 and SMX46
void getVoltageStepValues(SlotAndSubchannelIndex slotAndSubchannelIndex, StepValues *stepValues, bool calibrationMode);  // MIO168 and SMX46
void setVoltageEncoderMode(SlotAndSubchannelIndex slotAndSubchannelIndex, EncoderMode encoderMode);  // MIO168 and SMX46
float getVoltageResolution(SlotAndSubchannelIndex slotAndSubchannelIndex);  // MIO168 and SMX46
float getVoltageMinValue(SlotAndSubchannelIndex slotAndSubchannelIndex);  // MIO168 and SMX46
float getVoltageMaxValue(SlotAndSubchannelIndex slotAndSubchannelIndex);  // MIO168 and SMX46
bool getSourcePwmFrequency(SlotAndSubchannelIndex slotAndSubchannelIndex, float &frequency, int *err);  // DCM224 and MIO168
bool setSourcePwmFrequency(SlotAndSubchannelIndex slotAndSubchannelIndex, float frequency, int *err);  // DCM224 and MIO168
bool getSourcePwmDuty(SlotAndSubchannelIndex slotAndSubchannelIndex, float &duty, int *err);  // DCM224 and MIO168
bool setSourcePwmDuty(SlotAndSubchannelIndex slotAndSubchannelIndex, float duty, int *err);  // DCM224 and MIO168
bool isOutputEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405 and MIO168
bool isVoltageCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool isCurrentCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t currentRange);  // DCM220, DCM224, DCP405 and MIO168
const char *getChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
const char *getChannelLabelOrDefault(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
const char *getDefaultChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
eez_err_t setChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, const char *label, int length = -1);  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
bool getCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, CalibrationConfiguration &calConf, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool setCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, const CalibrationConfiguration &calConf, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool getCalibrationRemark(SlotAndSubchannelIndex slotAndSubchannelIndex, const char *&remark, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool getCalibrationDate(SlotAndSubchannelIndex slotAndSubchannelIndex, uint32_t &date, int *err);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool isMicroAmperAllowedChannel(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405 and MIO168
bool isAmperAllowedChannel(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405 and MIO168

} // namespace channel_dispatcher
} // namespace psu
} // namespace eez
