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
#include <bb3/psu/power_channels.h>

#include "dib-comm.h"
#include "dib-metadata.h"
#include "dib-scpi.h"
#include "dib-channel.h"
#include "dib-field-stream.h"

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
    DibChannel **channels;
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

    // sample streams and YT histories of the sampled custom fields
    FieldStreams fieldStreams;

public:
    GenericModule();

    void boot() override;
    void resync() override;
    DibChannel *findChannel(int subchannelIndex);
    ModulePowerChannel *findPowerChannel(int subchannelIndex);

    // Custom field with the value of the non-power channel: ain<n> for the
    // n-th analog input, din for the first digital input (din<n> for the
    // others), -1 if none.
    int findChannelValueField(int subchannelIndex);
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
    // Power channels (ModulePowerChannel) and the labels, function generator
    // resources (FieldFuncgenResource) of the other channels. The methods
    // fall back to the Module implementation for the channels without them.
    ////////////////////////////////////////////////////////////////////////

    size_t getChannelLabelMaxLength(int subchannelIndex) override;
    const char *getChannelLabel(int subchannelIndex) override;
    const char *getDefaultChannelLabel(int subchannelIndex) override;

    eez_err_t getChannelLabel(int subchannelIndex, const char *&label) override;
    eez_err_t setChannelLabel(int subchannelIndex, const char *label, int length) override;

    size_t getChannelPinLabelMaxLength(int subchannelIndex, int pin) override;
    const char *getDefaultChannelPinLabel(int subchannelIndex, int pin) override;
    eez_err_t getChannelPinLabel(int subchannelIndex, int pin, const char *&label) override;
    eez_err_t setChannelPinLabel(int subchannelIndex, int pin, const char *label, int length) override;

    uint8_t getChannelColor(int subchannelIndex) override;

    eez_err_t getChannelColor(int subchannelIndex, uint8_t &color) override;
    eez_err_t setChannelColor(int subchannelIndex, uint8_t color) override;

    int getNumDlogResources(int subchannelIndex) override;
    DlogResourceType getDlogResourceType(int subchannelIndex, int resourceIndex) override;
    const char *getDlogResourceLabel(int subchannelIndex, int resourceIndex) override;

    int getNumFunctionGeneratorResources(int subchannelIndex) override;
    FunctionGeneratorResourceType getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) override;
    bool getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) override;
    bool setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) override;
    const char *getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) override;
    void getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) override;
    FieldFuncgenResource *findFuncgenResource(int subchannelIndex, int resourceIndex);

    // source mode of the analog outputs with the field aout<n>_mode
    bool getSourceMode(int subchannelIndex, SourceMode &mode, int *err) override;
    bool setSourceMode(int subchannelIndex, SourceMode mode, int *err) override;

    bool outputEnable(int subchannelIndex, bool enable, int *err) override;
    bool isOutputEnabled(int subchannelIndex, bool &enabled, int *err) override;

    float getMaxTemperature() override;

    void queueFields();
    // *RST, BB3P_FIELD_TAG_RESET is sent to the module
    void resetConfiguration() override;

    // Persistent global variables of the module flows (not the DIB fields)
    // stored in the profile: the integer and float variables and the
    // position of the struct:$ScrollbarState variables. Collected in boot(),
    // before the flows start: the variables are assigned in place (external
    // assets), so the first assignment clears VALUE_OPTIONS_PERSISTENT.
    struct ProfileVariable {
        // index in assets->flowDefinition->globalVariables
        uint16_t globalVariableIndex;
        // PROFILE_VARIABLE_TYPE_...
        uint8_t type;
    };
    ProfileVariable *profileVariables = nullptr;
    unsigned numProfileVariables = 0;
    void initProfileVariables();
    const char *getProfileVariableName(int profileVariableIndex, char *name, size_t nameSize);
    uint32_t getProfileVariableValue(int profileVariableIndex);
    void setProfileVariableValue(int profileVariableIndex, uint32_t value);

    // profile: label, color, the persistent custom fields (D7) and the
    // persistent global variables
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
    // the value of the field from its raw bytes (of the field type)
    Value getDibFieldValue(DibCustomFieldsMetadata *customField, const uint8_t *raw);
    void onCustomFieldReceived(uint16_t tag, uint8_t *vale, uint32_t value_length);

    // debug log
    void logBoot(const char *bridgeName, bool moduleAvailable);
    void logMetadataLine(const char *format, ...);
    void logAssetsMetadata();
    void logChannelMetadata(DibChannelMetadata *channelMetadata, int subchannelIndex);

    struct Flag {
        uint32_t mask;
        const char *name;
    };

    void logFlags(const char *name, uint32_t value, const Flag *flags);

    void logFloatList(const char *name, const ListOfFundamentalType<float> &list);
};

// power channels registry (CHn numbering), see psu::power_channels
int addPowerChannel(ModulePowerChannel *powerChannel);
ModulePowerChannel *getPowerChannel(int powerChannelIndex);

Value getDibField(uint32_t dibFieldId);
void setDibField(uint32_t dibFieldId, const Value &sourceValue);
// YT history of the DIB field, see flow::getDibFieldYtHistoryHook
bool getDibFieldYtHistory(uint32_t dibFieldId, uint32_t endPosition, float *values, uint32_t count, uint32_t &position, float &period);

// Data logging from the field sample streams (psu/dlog_record.cpp), PSU
// thread. Index of the sampled custom field with the name of the module in the
// slot and its max sample rate, -1 if none.
int findSampledField(int slotIndex, const char *name, float *maxSampleRate = nullptr);
// the sampled value field of the non-power channel (findChannelValueField),
// -1 if none
int findChannelSampledField(int slotIndex, int subchannelIndex);
// highest max sample rate of the sampled fields of the module that are not
// bit fields, 0 if none
float getMaxSampleRate(int slotIndex);
// see FieldStreams::startDlog, FieldStreams::getDlogPeriod and
// FieldStreams::stopDlog
float startDlogFieldStream(int slotIndex, int fieldIndex, FieldStreamSink *sink, float period);
float getDlogFieldStreamPeriod(int slotIndex, int fieldIndex, float period);
void stopDlogFieldStream(int slotIndex, int fieldIndex);
// DIB SYNC can be sent now: no DIB SYNC in progress and no "apply on DIB
// SYNC" command executing
bool isDibSyncIdle();
// DIB SYNC to the modules in the slots, joined with the other requests
void requestDibSync(const bool *slots);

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
