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
bool isRouteOpen(SlotAndSubchannelIndex slotAndSubchannelIndex, bool &isRouteOpen, int *err);
bool isPowerChannel(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool getSlotAndSubchannelIndexFromPowerChannelIndex(int powerChannelIndex, int &slotIndex, int &subchannelIndex);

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
bool isTripped(SlotAndSubchannelIndex slotAndSubchannelIndex, int &powerChannelIndex);
bool isSignificantInputVoltageDetectedWhenChannellIsOff(SlotAndSubchannelIndex slotAndSubchannelIndex, int &powerChannelIndex);
bool isErrorInputVoltageDetectedWhenChannellIsOff(SlotAndSubchannelIndex slotAndSubchannelIndex, int &powerChannelIndex);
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
void setVoltageInPsuThread(int powerChannelIndex);
void setCurrentInPsuThread(int powerChannelIndex);
void setVoltageLimitInPsuThread(int powerChannelIndex);
void setCurrentLimitInPsuThread(int powerChannelIndex);
bool getSourcePwmState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool &enabled, int *err);
bool setSourcePwmState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enabled, int *err);
int getPowerChannelIndex(SlotAndSubchannelIndex slotAndSubchannelIndex);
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
const PowerChannel::Value *getUValue(SlotAndSubchannelIndex slotAndSubchannelIndex);
const PowerChannel::Value *getIValue(SlotAndSubchannelIndex slotAndSubchannelIndex);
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
float getOvpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex);
int getOcpState(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOcpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex);
int getOppState(SlotAndSubchannelIndex slotAndSubchannelIndex);
float getOppDelay(SlotAndSubchannelIndex slotAndSubchannelIndex);
void getDisplayValues(SlotAndSubchannelIndex slotAndSubchannelIndex, DisplayValue outDisplayValues[2]);
float getDisplayValueRange(SlotAndSubchannelIndex slotAndSubchannelIndex, int displayValueIndex);
float getDisplayValueMaxRange(SlotAndSubchannelIndex slotAndSubchannelIndex, int displayValueIndex);
float getYtViewRate(SlotAndSubchannelIndex slotAndSubchannelIndex);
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
int getNumFunctionGeneratorResources(SlotAndSubchannelIndex slotAndSubchannelIndex); // DCM220, DCM224, DCP405, MIO168 and SMX46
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
bool isOutputEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex, bool &enabled, int *err);
bool isVoltageCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex);  // DCM220, DCM224, DCP405, MIO168 and SMX46
bool isCurrentCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex);  // general existence check (no current range)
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

////////////////////////////////////////////////////////////////////////////////
// Function generator resource info (not per-resource trigger mode - see getTriggerMode/
// setTriggerMode above, which already forward to
// getFunctionGeneratorResourceTriggerMode/setFunctionGeneratorResourceTriggerMode).
////////////////////////////////////////////////////////////////////////////////

void getFunctionGeneratorAmplitudeInfo(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues = nullptr);
void getFunctionGeneratorFrequencyInfo(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues = nullptr);
const char *getFunctionGeneratorResourceLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
FunctionGeneratorResourceType getFunctionGeneratorResourceType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);

////////////////////////////////////////////////////////////////////////////////
// Calibration (per subchannel).
////////////////////////////////////////////////////////////////////////////////

bool loadChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, int *err);
bool saveChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, int *err);
void enableVoltageCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
void enableCurrentCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable);
bool isVoltageCalibrationEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isCurrentCalibrationEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex);
void getDefaultCalibrationPoints(SlotAndSubchannelIndex slotAndSubchannelIndex, CalibrationValueType type, unsigned int &numPoints, float *&points);
bool calibrationReadAdcValue(SlotAndSubchannelIndex slotAndSubchannelIndex, float &adcValue, int *err);
bool calibrationMeasure(SlotAndSubchannelIndex slotAndSubchannelIndex, float &measuredValue, int *err);
CalibrationValueType getCalibrationValueType(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isCalibrationValueSource(SlotAndSubchannelIndex slotAndSubchannelIndex);
void initChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex);
void startChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex);
void stopChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex);
unsigned int getMaxCalibrationPoints(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isConstantVoltageMode(SlotAndSubchannelIndex slotAndSubchannelIndex);
const char *getCalibrationValueRangeDescription(SlotAndSubchannelIndex slotAndSubchannelIndex);

////////////////////////////////////////////////////////////////////////////////
// Dlog resources (per subchannel) and dlog start/stop (per slot).
////////////////////////////////////////////////////////////////////////////////

int getNumDlogResources(SlotAndSubchannelIndex slotAndSubchannelIndex);
DlogResourceType getDlogResourceType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
dlog_file::DataType getDlogResourceDataType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
double getDlogResourceTransformOffset(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
double getDlogResourceTransformScale(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
const char *getDlogResourceLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
float getDlogResourceMinPeriod(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
bool isDlogPeriodAllowed(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float period);
void onStartDlog(int slotIndex);
void onStopDlog(int slotIndex);

////////////////////////////////////////////////////////////////////////////////
// Subchannel addressing/labels (per subchannel).
////////////////////////////////////////////////////////////////////////////////

size_t getChannelLabelMaxLength(SlotAndSubchannelIndex slotAndSubchannelIndex);
bool isValidSubchannelIndex(SlotAndSubchannelIndex slotAndSubchannelIndex);
eez_err_t getChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, const char *&label);
eez_err_t getChannelColor(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &color);
bool getRelayCycles(SlotAndSubchannelIndex slotAndSubchannelIndex, uint32_t &relayCycles, int *err);
size_t getChannelPinLabelMaxLength(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin);
const char *getDefaultChannelPinLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin);
eez_err_t getChannelPinLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin, const char *&label);
eez_err_t setChannelPinLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin, const char *label, int length = -1);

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
void resetPowerChannelProfileToDefaults(SlotAndSubchannelIndex slotAndSubchannelIndex, int powerChannelIndex, uint8_t *buffer);
void getPowerChannelProfileParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int powerChannelIndex, uint8_t *buffer);
void setPowerChannelProfileParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels);
bool testAutoRecallValuesMatch(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t *bufferRecall, uint8_t *bufferDefault);
float getMaxTemperature(int slotIndex);
bool measureTemperature(SlotAndSubchannelIndex slotAndSubchannelIndex, float &temperature, int *err);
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
