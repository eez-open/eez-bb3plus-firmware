/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include <atomic>
#include <mutex>

#include <bb3/index.h>
#include <bb3/psu/channel.h>

#include "dib-comm.h"
#include "dib-metadata.h"
#include "dib-scpi.h"

namespace eez {
namespace dib_generic {

Module *createModule(uint16_t moduleType);

extern int dibSyncCnt;
// Starts DIB SYNC for the modules in sendDibSyncToSlots, it is finished in
// tick() without waiting for the modules.
void sendDibSync(bool *sendDibSyncToSlots);
// Called every PSU tick, after all the modules ticks.
void tick();

struct GenericModule : public Module {
    friend Module *createModule(uint16_t moduleType);

    DibComm comm;

    // SCPI commands forwarded to the module (bb3/scpi/dispatch.cpp)
    DibScpiTransport scpiTransport;

    Assets *assets;

    // TODO: free this once we add support to dynamically create/destroy modules
    psu::DibChannel **channels;
    unsigned numChannels;

    uint8_t *customFields;
    unsigned customFieldsSize;

    // setDibField can be called from the GUI thread, so it only stores the
    // value and marks the field dirty. Dirty fields are queued for sending
    // in queueFields(), from the PSU thread. customFieldsMutex protects
    // customFields and customFieldsDirty.
    bool *customFieldsDirty;
    std::mutex customFieldsMutex;

    // BB3P_FIELD_TAG_TRIGGER_STATE last sent to the module, 0xFF - not sent
    // yet (sent again after resync)
    uint8_t triggerStateSent = 0xFF;
    // BB3P_FIELD_TAG_TRIGGER_EXECUTION last sent to the module
    uint32_t triggerExecutionSent = 0;
    // BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS received from the module
    std::atomic<uint8_t> triggerModuleFlags{0};
    // trigger execution the module was armed for when it started, 0 if not
    // armed
    std::atomic<uint32_t> triggerStartedExecution{0};
    // BB3P_FIELD_TAG_TRIGGER_FINISHED received from the module
    std::atomic<uint32_t> triggerFinishedExecution{0};
    // BB3P_FIELD_TAG_TRIGGER_ERROR received from the module
    std::atomic<int16_t> triggerError{0};

    // BB3P_FIELD_TAG_DATETIME last sent (datetime::now), 0 - not sent yet
    // (sent again after resync)
    uint32_t datetimeSent = 0;

    // BB3P_FIELD_TAG_DIB_SYNC_REQUEST received, DIB SYNC is sent from tick()
    std::atomic<bool> dibSyncRequested{false};

    // BB3P_FIELD_TAG_INHIBIT last sent, 0xFF - not sent yet (sent again after
    // resync)
    uint8_t inhibitSent = 0xFF;
    // BB3P_FIELD_TAG_ALL_OUTPUTS_OFF is to be sent
    std::atomic<bool> allOutputsOffPending{false};

    // BB3P_FIELD_TAG_CHANNEL_VALUE of the non-power channels, by subchannel
    // index
    struct ChannelValue {
        bool received;
        float value;
        float min;
        float max;
        uint8_t unit;
    };
    static const int MAX_CHANNEL_VALUES = 32;
    ChannelValue channelValues[MAX_CHANNEL_VALUES] = {};
    const ChannelValue *getChannelValue(int subchannelIndex);
    void onChannelValueReceived(uint8_t subchannelIndex, const uint8_t *value, uint32_t valueLength);

public:
    GenericModule();

    void boot() override;
    void resync() override;
    psu::DibChannel *findChannel(int subchannelIndex);
    bool isPowerChannel(int subchannelIndex);
    bool isValidSubchannelIndex(int subchannelIndex) override;
    int getSubchannelIndexFromRelativeChannelIndex(int relativeChannelIndex) override;
    bool hasOnlyPowerChannels();
    void initChannels();
    void tick() override;
    // Queues channel field (tag, length, channel index, value) for sending to
    // the module. Length covers channel index and value.
    void sendChannelField(int subchannelIndex, uint16_t tag, const void *value, uint32_t valueLength);
    void registerScpiCommands();
    void onPowerDown() override;
    void writeUnsavedData() override;
    int getSlotView() override;
    int getSlotSettingsPageId() override;
    int getLabelsAndColorsPageId() override;
    void getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues) override;

    ////////////////////////////////////////////////////////////////////////
    // Power channels support (taken from PsuModule).
    // Methods which are also used for non power channels fall back to the
    // Module implementation when subchannelIndex is not a power channel.
    ////////////////////////////////////////////////////////////////////////

    void setEnabled(bool value) override;

    void resetPowerChannelProfileToDefaults(int powerChannelIndex, uint8_t *buffer) override;
    void getPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer) override;
    void setPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) override;
    bool writePowerChannelProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer) override;
    bool readPowerChannelProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer) override;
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
	void getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) override;

	bool isMicroAmperAllowed(int subchannelIndex) override;
	bool isAmperAllowed(int subchannelIndex) override;

    ////////////////////////////////////////////////////////////////////////
    // Power channel operations dispatched from psu::channel_dispatcher,
    // see comment in index.h/struct Module.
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

    bool isTripped(int subchannelIndex, int &powerChannelIndex) override;
    bool isSignificantInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) override;
    bool isErrorInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) override;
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

    int getPowerChannelIndex(int subchannelIndex) override;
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
    int getOvpState(int subchannelIndex) override;
    int getOvpType(int subchannelIndex) override;
    float getOvpDelay(int subchannelIndex) override;
    int getOcpState(int subchannelIndex) override;
    float getOcpDelay(int subchannelIndex) override;
    int getOppState(int subchannelIndex) override;
    float getOppDelay(int subchannelIndex) override;
    void getDisplayValues(int subchannelIndex, void *outDisplayValues) override;
    float getDisplayValueRange(int subchannelIndex, int displayValueIndex) override;
    float getDisplayValueMaxRange(int subchannelIndex, int displayValueIndex) override;
    float getYtViewRate(int subchannelIndex) override;
    void getPowerStepValues(int subchannelIndex, StepValues *stepValues) override;
    void setPowerEncoderMode(int subchannelIndex, EncoderMode encoderMode) override;
    uint32_t getCurrentHistoryValuePosition(int subchannelIndex) override;
    void setChannelOperBits(int subchannelIndex, int bitMask, bool on) override;

#ifdef EEZ_PLATFORM_SIMULATOR
    void setLoadEnabled(int subchannelIndex, bool state) override;
    void setLoad(int subchannelIndex, float load) override;
    bool getLoadEnabled(int subchannelIndex) override;
    float getLoad(int subchannelIndex) override;
    float getVoltProgExt(int subchannelIndex) override;
    void setVoltProgExt(int subchannelIndex, float value) override;
#endif

    void dumpDebugVariables(int subchannelIndex, void *context) override;

    void queueFields();
    // *RST, BB3P_FIELD_TAG_RESET is sent to the module
    void resetConfiguration() override;

    // profile: label, color and the persistent custom fields (D7)
    void resetProfileToDefaults(uint8_t *buffer) override;
    void getProfileParameters(uint8_t *buffer) override;
    void setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions) override;
    bool writeProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer) override;
    bool readProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer) override;

    // non-power channels values (BB3P_FIELD_TAG_CHANNEL_VALUE)
    bool getMeasuredVoltage(int subchannelIndex, float &value, int *err) override;
    bool getMeasuredCurrent(int subchannelIndex, float &value, int *err) override;
    float getVoltageMinValue(int subchannelIndex) override;
    float getVoltageMaxValue(int subchannelIndex) override;
    float getCurrentMinValue(int subchannelIndex) override;
    float getCurrentMaxValue(int subchannelIndex) override;
    bool getDigitalInputData(int subchannelIndex, uint8_t &data, int *err) override;
    std::atomic<bool> resetPending{false};
    // index of the custom field with the name, -1 if not found (or the assets
    // are not received yet)
    int findDibField(const char *name);

    // external page id of the module page with the name, if not found of the
    // page with the fallbackPageId, EEZ_PAGE_ID_NONE if none
    int findPage(const char *name, int fallbackPageId);
    Value getDibField(int fieldIndex);
    void setDibField(int fieldIndex, const Value &sourceValue);
    void onCustomFieldReceived(uint16_t tag, uint8_t *vale, uint32_t value_length);

    static void printChannelMetadata(DibChannelMetadata *channelMetadata, int subchannelIndex);

    struct Flag {
        uint32_t mask;
        const char *name;
    };

    static void printFlags(const char *name, uint32_t value, const Flag *flags);

    static void printFloatList(const char *name, const ListOfFundamentalType<float> &list);
};

Value getDibField(uint32_t dibFieldId);
void setDibField(uint32_t dibFieldId, const Value &sourceValue);

// Transport for the SCPI commands forwarded to the module in the slot,
// nullptr if the module can't receive them now (no module, slot in error).
DibScpiTransport *getScpiTransport(int slotIndex);

// SCPI command marked "apply on DIB SYNC" is executed (bb3/scpi/dispatch.cpp):
// the DIB SYNC requests of the modules wait until the end, then one DIB SYNC is
// sent to the requesting and the target modules.
void beginDibSyncGroup();
void endDibSyncGroup(const bool *targetSlots);

// BB3+ inhibit input changed, sent to all the modules (BB3P_FIELD_TAG_INHIBIT)
void setInhibited(bool inhibited);
// all the module outputs off (BB3P_FIELD_TAG_ALL_OUTPUTS_OFF), e.g. power down
void allOutputsOff();

// Trigger subsystem state (BB3P_TRIGGER_STATE_...), called by psu/trigger.cpp
// when it changes, from any thread. It is sent to all the modules.
void setTriggerState(uint8_t state);
// true if some module has outputs in a non-fixed trigger mode
// (BB3P_TRIGGER_ARMED), i.e. INITiate has something to start
bool isTriggerArmed();
// true if all the modules that were armed when the trigger execution started
// finished it (BB3P_FIELD_TAG_TRIGGER_FINISHED)
bool isTriggerExecutionFinished();
// SCPI error INITiate gives because of a module (BB3P_FIELD_TAG_TRIGGER_ERROR),
// 0 if none
int getTriggerError();

} // namespace dib_generic
} // namespace eez

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
void loadDynamicDibModuleLibraries();
#endif
