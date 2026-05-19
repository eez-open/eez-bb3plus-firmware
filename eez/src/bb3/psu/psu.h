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

#include <stdint.h>

#if !defined(EEZ_PLATFORM_SIMULATOR) && !defined(EEZ_PLATFORM_STM32) && !defined(EEZ_PLATFORM_CM5_RASPI)
#define EEZ_PLATFORM_STM32
#endif

#include <bb3/tasks.h>

#include <bb3/psu/conf.h>
#include <bb3/psu/conf_advanced.h>
#include <bb3/psu/conf_user.h>

#include <bb3/index.h>
#include <bb3/firmware.h>
#include <eez/core/util.h>
#include <eez/core/debug.h>

#include <bb3/psu/channel.h>
#include <bb3/psu/serial.h>

/// Namespace for the everything from the EEZ.
namespace eez {

extern bool g_autoRecallExecuted;
extern bool g_autoRecallFinished;

extern TestResult g_masterTestResult;
extern uint8_t g_numMasterErrors;
static const size_t MASTER_ERROR_MESSAGE_SIZE = 100;
extern char g_masterErrorMessage[MASTER_ERROR_MESSAGE_SIZE];

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
char *getConfFilePath(const char *file_name);
#endif

void generateError(int16_t error);
void generateChannelError(int16_t error, int channelIndex);

void onSdCardFileChangeHook(const char *filePath1, const char *filePath2 = nullptr);

/// PSU firmware.
namespace psu {

struct Channel;

struct PsuModule : public Module {
public:
    void setEnabled(bool value) override;

    int getSlotSettingsPageId() override;

    void resetPowerChannelProfileToDefaults(int channelIndex, uint8_t *buffer) override;
    void getPowerChannelProfileParameters(int channelIndex, uint8_t *buffer) override;
    void setPowerChannelProfileParameters(int channelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) override;
    bool writePowerChannelProfileProperties(profile::WriteContext &ctx, const uint8_t *buffer) override;
    bool readPowerChannelProfileProperties(profile::ReadContext &ctx, uint8_t *buffer) override;
    bool getProfileOutputEnable(uint8_t *buffer) override;
    float getProfileUSet(uint8_t *buffer) override;
    float getProfileISet(uint8_t *buffer) override;
    bool testAutoRecallValuesMatch(uint8_t *bufferRecall, uint8_t *bufferDefault) override;

    eez_err_t getLabel(const char *&label) override;
    eez_err_t setLabel(const char *label, int length = -1) override;
    eez_err_t getColor(uint8_t &color) override;
    eez_err_t setColor(uint8_t color) override;

    size_t getChannelLabelMaxLength(int subchannelIndex) override;
    const char *getChannelLabel(int subchannelIndex) override;
    const char *getDefaultChannelLabel(int subchannelIndex) override;

    eez_err_t getChannelLabel(int subchannelIndex, const char *&label) override;
    eez_err_t setChannelLabel(int subchannelIndex, const char *label, int length) override;

    uint8_t getChannelColor(int subchannelIndex) override;

    eez_err_t getChannelColor(int subchannelIndex, uint8_t &color) override;
    eez_err_t setChannelColor(int subchannelIndex, uint8_t color) override;

    bool getCalibrationConfiguration(int subchannelIndex, CalibrationConfiguration &calConf, int *err) override;
    bool setCalibrationConfiguration(int subchannelIndex, const CalibrationConfiguration &calConf, int *err) override;
    bool getCalibrationRemark(int subchannelIndex, const char *&calibrationRemark, int *err) override;
    bool getCalibrationDate(int subchannelIndex, uint32_t &calibrationDate, int *err) override;

    int getNumDlogResources(int subchannelIndex) override;
	DlogResourceType getDlogResourceType(int subchannelIndex, int resourceIndex) override;
	const char *getDlogResourceLabel(int subchannelIndex, int resourceIndex) override;

    int getNumFunctionGeneratorResources(int subchannelIndex) override;
    FunctionGeneratorResourceType getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) override;
    bool getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) override;
    bool setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) override;
    const char *getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) override;
	virtual void getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) override;

	bool isMicroAmperAllowed(int subchannelIndex) override;
	bool isAmperAllowed(int subchannelIndex) override;

    ////////////////////////////////////////////////////////////////////////
    // Power channel operations, see comment in index.h/struct Module.
    ////////////////////////////////////////////////////////////////////////

    bool outputEnable(int subchannelIndex, bool enable, int *err) override;

    bool isTrackingAllowed(int subchannelIndex, int couplingType, int *err) override;

    float getValuePrecision(int subchannelIndex, Unit unit, float value) override;
    float roundChannelValue(int subchannelIndex, Unit unit, float value) override;

    float getUSet(int subchannelIndex) override;
    float getUMon(int subchannelIndex) override;
    float getUMonLast(int subchannelIndex) override;
    float getUMonDac(int subchannelIndex) override;
    float getUMonDacLast(int subchannelIndex) override;
    float getULimit(int subchannelIndex) override;
    float getUMaxLimit(int subchannelIndex) override;
    float getUMin(int subchannelIndex) override;
    float getUDef(int subchannelIndex) override;
    float getUMax(int subchannelIndex) override;
    float getUMaxOvpLimit(int subchannelIndex) override;
    float getUMaxOvpLevel(int subchannelIndex) override;
    float getUProtectionLevel(int subchannelIndex) override;
    void setVoltageEx(int subchannelIndex, float voltage) override;
    void setVoltageStep(int subchannelIndex, float voltageStep) override;
    void setVoltageLimit(int subchannelIndex, float limit) override;
    void setOvpParameters(int subchannelIndex, int state, int type, float level, float delay) override;
    void setOvpState(int subchannelIndex, int state) override;
    void setOvpType(int subchannelIndex, int type) override;
    void setOvpLevel(int subchannelIndex, float level) override;
    void setOvpDelay(int subchannelIndex, float delay) override;

    float getISet(int subchannelIndex) override;
    float getIMon(int subchannelIndex) override;
    float getIMonLast(int subchannelIndex) override;
    float getIMonDac(int subchannelIndex) override;
    float getILimit(int subchannelIndex) override;
    float getIMaxLimit(int subchannelIndex) override;
    float getIMin(int subchannelIndex) override;
    float getIDef(int subchannelIndex) override;
    float getIMax(int subchannelIndex) override;
    void setCurrentEx(int subchannelIndex, float current) override;
    void setCurrentStep(int subchannelIndex, float currentStep) override;
    void setCurrentLimit(int subchannelIndex, float limit) override;
    void setOcpParameters(int subchannelIndex, int state, float delay) override;
    void setOcpState(int subchannelIndex, int state) override;
    void setOcpDelay(int subchannelIndex, float delay) override;

    float getPowerLimit(int subchannelIndex) override;
    float getPowerMaxLimit(int subchannelIndex) override;
    float getPowerDefaultLimit(int subchannelIndex) override;
    float getPowerProtectionLevel(int subchannelIndex) override;
    void setPowerLimit(int subchannelIndex, float limit) override;

    float getOppLevel(int subchannelIndex) override;
    float getOppMinLevel(int subchannelIndex) override;
    float getOppMaxLevel(int subchannelIndex) override;
    float getOppDefaultLevel(int subchannelIndex) override;
    void setOppParameters(int subchannelIndex, int state, float level, float delay) override;
    void setOppState(int subchannelIndex, int state) override;
    void setOppLevel(int subchannelIndex, float level) override;
    void setOppDelay(int subchannelIndex, float delay) override;

    void setVoltageRampDuration(int subchannelIndex, float duration) override;
    void setCurrentRampDuration(int subchannelIndex, float duration) override;
    void setOutputDelayDuration(int subchannelIndex, float duration) override;

    void outputEnableOnNextSync(int subchannelIndex, bool enable) override;

    void calibrationEnable(int subchannelIndex, bool enable) override;
    void remoteSensingEnable(int subchannelIndex, bool enable) override;

    bool isTripped(int subchannelIndex, int &channelIndex) override;
    bool isErrorInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &channelIndex) override;
    void clearProtection(int subchannelIndex) override;
    void clearOvpProtection(int subchannelIndex) override;
    void clearOcpProtection(int subchannelIndex) override;
    void clearOppProtection(int subchannelIndex) override;
    void clearOtpProtection(int subchannelIndex) override;
    void disableProtection(int subchannelIndex) override;

    bool isOvpTripped(int subchannelIndex) override;
    bool isOcpTripped(int subchannelIndex) override;
    bool isOppTripped(int subchannelIndex) override;
    bool isOtpTripped(int subchannelIndex) override;

    void setOtpParameters(int subchannelIndex, int state, float level, float delay) override;

    void setDisplayViewSettings(int subchannelIndex, void *displayValues, float ytViewRate) override;

    TriggerMode getVoltageTriggerMode(int subchannelIndex) override;
    void setVoltageTriggerMode(int subchannelIndex, TriggerMode mode) override;
    TriggerMode getCurrentTriggerMode(int subchannelIndex) override;
    void setCurrentTriggerMode(int subchannelIndex, TriggerMode mode) override;

    bool getTriggerOutputState(int subchannelIndex) override;
    void setTriggerOutputState(int subchannelIndex, bool enable) override;

    int getTriggerOnListStop(int subchannelIndex) override;
    void setTriggerOnListStop(int subchannelIndex, int value) override;

    float getTriggerVoltage(int subchannelIndex) override;
    void setTriggerVoltage(int subchannelIndex, float value) override;
    float getTriggerCurrent(int subchannelIndex) override;
    void setTriggerCurrent(int subchannelIndex, float value) override;

    void setDwellList(int subchannelIndex, float *list, uint16_t listLength) override;
    void setVoltageList(int subchannelIndex, float *list, uint16_t listLength) override;
    void setCurrentList(int subchannelIndex, float *list, uint16_t listLength) override;
    void setListCount(int subchannelIndex, uint16_t value) override;

    void setCurrentRangeSelectionMode(int subchannelIndex, int mode) override;
    void enableAutoSelectCurrentRange(int subchannelIndex, bool enable) override;

    int getChannelIndex(int subchannelIndex) override;
    const void *getChannelParams(int subchannelIndex) override;
    float getUMonAdc(int subchannelIndex) override;
    float getIMonAdc(int subchannelIndex) override;
    bool isOutputEnabled(int subchannelIndex) override;
    void remoteProgrammingEnable(int subchannelIndex, bool enable) override;
    bool isRemoteProgrammingEnabled(int subchannelIndex) override;
    bool isRemoteSensingEnabled(int subchannelIndex) override;
    bool isCalibrationEnabled(int subchannelIndex) override;
    bool isCalibrationExists(int subchannelIndex) override;
    bool isVoltageCalibrationExists(int subchannelIndex) override;
    bool isCurrentCalibrationExists(int subchannelIndex, uint8_t currentRange) override;
    bool isTrackingEnabled(int subchannelIndex) override;
    bool isTestFailed(int subchannelIndex) override;
    bool isChannelOk(int subchannelIndex) override;
    bool isChannelTripped(int subchannelIndex) override;
    bool isPowerOk(int subchannelIndex) override;
    bool hasSupportForCurrentDualRange(int subchannelIndex) override;
    bool isAutoSelectCurrentRangeEnabled(int subchannelIndex) override;
    int getCurrentRangeSelectionMode(int subchannelIndex) override;
    uint8_t getCurrentCurrentRange(int subchannelIndex) override;
    float getDualRangeMax(int subchannelIndex) override;
    void setCurrentRange(int subchannelIndex, uint8_t currentRange) override;
    bool isVoltageWithinRange(int subchannelIndex, float u) override;
    bool isVoltageLimitExceeded(int subchannelIndex, float u) override;
    bool isCurrentWithinRange(int subchannelIndex, float i) override;
    bool isCurrentLimitExceeded(int subchannelIndex, float i) override;
    bool isPowerLimitExceeded(int subchannelIndex, float u, float i, int *err) override;
    bool isMaxCurrentLimited(int subchannelIndex) override;
    int getMaxCurrentLimitCause(int subchannelIndex) override;
    const void *getUValue(int subchannelIndex) override;
    const void *getIValue(int subchannelIndex) override;
    float getCurrentLimit(int subchannelIndex) override;
    float getVoltageStep(int subchannelIndex) override;
    float getCurrentStep(int subchannelIndex) override;
    void setVoltageStepRaw(int subchannelIndex, float step) override;
    void setCurrentStepRaw(int subchannelIndex, float step) override;
    float getVoltageRampDuration(int subchannelIndex) override;
    float getCurrentRampDuration(int subchannelIndex) override;
    float getOutputDelayDuration(int subchannelIndex) override;
    int getMode(int subchannelIndex) override;
    const char *getModeStr(int subchannelIndex) override;
    int getAdvancedOptionsPageId(int subchannelIndex) override;
    int getOvpState(int subchannelIndex) override;
    int getOvpType(int subchannelIndex) override;
    bool isOvpHwOvpDeactivated(int subchannelIndex) override;
    float getOvpDelay(int subchannelIndex) override;
    int getOcpState(int subchannelIndex) override;
    float getOcpDelay(int subchannelIndex) override;
    int getOppState(int subchannelIndex) override;
    float getOppDelay(int subchannelIndex) override;
    void getDisplayValues(int subchannelIndex, void *outDisplayValues) override;
    float getDisplayValueRange(int subchannelIndex, int displayValueIndex) override;
    float getDisplayValueMaxRange(int subchannelIndex, int displayValueIndex) override;
    float getYtViewRate(int subchannelIndex) override;
    int getDprogState(int subchannelIndex) override;
    void setDprogState(int subchannelIndex, int state) override;
    void getPowerStepValues(int subchannelIndex, StepValues *stepValues) override;
    void setPowerEncoderMode(int subchannelIndex, EncoderMode encoderMode) override;
    void resetChannelHistory(int subchannelIndex) override;
    uint32_t getCurrentHistoryValuePosition(int subchannelIndex) override;
    void setChannelOperBits(int subchannelIndex, int bitMask, bool on) override;
    void setChannelQuesBits(int subchannelIndex, int bitMask, bool on) override;

#ifdef EEZ_PLATFORM_SIMULATOR
    void setLoadEnabled(int subchannelIndex, bool state) override;
    void setLoad(int subchannelIndex, float load) override;
    bool getLoadEnabled(int subchannelIndex) override;
    float getLoad(int subchannelIndex) override;
    float getVoltProgExt(int subchannelIndex) override;
    void setVoltProgExt(int subchannelIndex, float value) override;
#endif

    void dumpDebugVariables(int subchannelIndex, void *context) override;
};

/// Channel binary flags stored in profile.
struct PowerChannelProfileChannelFlags {
    unsigned output_enabled : 1;
    unsigned sense_enabled : 1;
    unsigned u_state : 1;
    unsigned i_state : 1;
    unsigned p_state : 1;
    unsigned rprog_enabled : 1;
    unsigned u_triggerMode : 2;
    unsigned i_triggerMode : 2;
    unsigned currentRangeSelectionMode : 2;
    unsigned autoSelectCurrentRange : 1;
    unsigned triggerOutputState : 1;
    unsigned triggerOnListStop : 3;
    unsigned u_type : 1;
    unsigned dprogState : 2;
    unsigned trackingEnabled : 1;
};

struct PowerChannelProfileParameters {
    PowerChannelProfileChannelFlags flags;
    float u_set;
    float u_step;
    float u_limit;
    float u_delay;
    float u_level;
    float i_set;
    float i_step;
    float i_limit;
    float i_delay;
    float p_limit;
    float p_delay;
    float p_level;
    float ytViewRate;
    float u_triggerValue;
    float i_triggerValue;
    uint16_t listCount;
    float u_rampDuration;
    float i_rampDuration;
    float outputDelayDuration;
    char label[Channel::CHANNEL_LABEL_MAX_LENGTH + 1];
    uint8_t color;
	DisplayValue displayValues[2];
#ifdef EEZ_PLATFORM_SIMULATOR
    bool load_enabled;
    float load;
    float voltProgExt;
#endif
};

void init();

void onThreadMessage(uint8_t type, uint32_t param);

bool measureAllAdcValuesOnChannel(int channelIndex);

void initChannels();
bool testChannels();

bool powerUp();
void powerDown();
void powerDownOnlyPowerChannels();
void powerDownChannels(bool onlyPowerChannels = false);
extern bool g_powerIsUp;
void changePowerState(bool up);
void powerDownBySensor();

bool psuReset();

bool autoRecall(int recallOptions = 0);

void onProtectionTripped();

extern bool g_fastTickEnabled;
void updateFastTickEnabled();

void tick();

void setQuesBits(int bit_mask, bool on);
void setOperBits(int bit_mask, bool on);

bool isMaxCurrentLimited();
MaxCurrentLimitCause getMaxCurrentLimitCause();
void limitMaxCurrent(MaxCurrentLimitCause cause);
void unlimitMaxCurrent();

extern volatile bool g_insideInterruptHandler;

enum RLState { RL_STATE_LOCAL = 0, RL_STATE_REMOTE = 1, RL_STATE_RW_LOCK = 2 };

extern RLState g_rlState;

extern bool g_rprogAlarm;

extern void (*g_diagCallback)();

#if defined(EEZ_PLATFORM_SIMULATOR)
namespace simulator {

void init();
void tick();

void setTemperature(int sensor, float value);
float getTemperature(int sensor);

bool getPwrgood(int pin);
void setPwrgood(int pin, bool on);

bool getRPol(int pin);
void setRPol(int pin, bool on);

bool getCV(int pin);
void setCV(int pin, bool on);

bool getCC(int pin);
void setCC(int pin, bool on);

void exit();

} // namespace simulator
#endif

} // namespace psu
} // namespace eez
