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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <eez/conf-internal.h>
#include <eez/flow/flow.h>

#include <bb3/assets.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/calibration.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/ramp.h>
#include <bb3/psu/temperature.h>
#include <bb3/psu/trigger.h>

#include <bb3/scpi/scpi.h>
#include <bb3/scpi/registry.h>

#include <bb3/gui/document.h>

#include <bb3p-dib-module.h>

#include "dib-generic.h"
#include "dib-bridge.h"
#include "dib-bridge-local.h"
#include "dib-bridge-spi.h"
#include "dib-bridge-usb.h"
#include "dib-metadata.h"
#include "dib-comm.h"
#include "dib-channel.h"

#if defined(EEZ_PLATFORM_STM32)
#include <main.h>
#elif defined(EEZ_PLATFORM_CM5_RASPI)
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#if !defined(EEZ_PLATFORM_STM32)
#include <thread>
#endif

namespace eez {

namespace gui {
}

using namespace psu;

namespace dib_generic {

int dibSyncCnt;

// how long to wait for DIB_SYNC_ACK from all the modules before DIB SYNC pulse
static const uint32_t DIB_SYNC_ACK_TIMEOUT_MS = 100;

// minimum DIB SYNC pulse duration
static const uint32_t DIB_SYNC_PULSE_MS = 1;

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

GenericModule::GenericModule() {
    moduleType = MODULE_TYPE_GENERIC;
    moduleName = "Generic";
    moduleBrand = "Envox";

    numPowerChannels = 0;
    numOtherChannels = 0;

    testResult = TEST_OK;

    assets = nullptr;

    channels = nullptr;
    numChannels = 0;

    customFieldsSize = 0;
    customFields = nullptr;
    customFieldsDirty = nullptr;
}

void GenericModule::boot() {
    DibBridge *bridge;
#if defined(EEZ_PLATFORM_SIMULATOR)
    bridge = &g_dibBridgeLocal;
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    // if (slotIndex == 2) 
    //     bridge = &g_dibBridgeUSB;
    // else 
        bridge = &g_dibBridgeSPI;
#else
    bridge = &g_dibBridgeSPI;
#endif
    void *bridgeContext = bridge->init(slotIndex, moduleType);
    comm.init(this, bridge, bridgeContext);
    if (bridgeContext) {
        assets = comm.readAssets();
    }

    if (assets) {
        Metadata *metadata = (Metadata *)(void *)assets->metadata;

        printf("Version: %04x\n", (int)metadata->version);
        printf("Module type: %04x\n", (int)metadata->moduleType);
        printf("Module revision: %04x\n", (int)metadata->moduleRevision);
        printf("Firmware version: %04x\n", (int)metadata->firmwareVersion);
        firmwareMajorVersion = (uint8_t)(metadata->firmwareVersion >> 8);
        firmwareMinorVersion = (uint8_t)(metadata->firmwareVersion & 0xFF);
        firmwareVersionAcquired = true;
        printf("Module name: %s\n", (const char *)metadata->moduleName);
        printf("Module brand: %s\n", (const char *)metadata->moduleBrand);

        customFieldsSize = 0;
        printf("Custom fields: %d\n", (int)metadata->customFields.count);
        for (uint32_t i = 0; i < metadata->customFields.count; i++) {
            DibCustomFieldsMetadata *customField = metadata->customFields[i];
            const char *direction =
                customField->direction == DIB_FIELD_DIRECTION_INPUT ? "INPUT" :
                customField->direction == DIB_FIELD_DIRECTION_OUTPUT ? "OUTPUT" :
                customField->direction == DIB_FIELD_DIRECTION_INPUT_OUTPUT ? "INPUT_OUTPUT" :
                "UNKNOWN";
            printf("\t%s: value_type=%d, direction=%s, offset=%u, size=%u\n",
                (const char *)customField->name,
                (int)customField->valueType,
                direction,
                (unsigned)customField->offset,
                (unsigned)customField->size);

            customFieldsSize += customField->size;
        }

        customFields = (uint8_t *)alloc(customFieldsSize, 0x2ab157c8);
        customFieldsDirty = (bool *)alloc(metadata->customFields.count * sizeof(bool), 0x5d3e81a4);
        if (customFieldsDirty) {
            memset(customFieldsDirty, 0, metadata->customFields.count * sizeof(bool));
        }

        moduleName = (const char *)metadata->moduleName;
        moduleBrand = (const char *)metadata->moduleBrand;

        numChannels = metadata->channels.count;

        channels = (DibChannel **)alloc(numChannels * sizeof(DibChannel *), 0x12acde1f);

        for (uint32_t i = 0; i < numChannels; i++) {
            DibChannelMetadata *channelMetadata = metadata->channels[i];

            int subchannelIndex = i;
            
            printChannelMetadata(channelMetadata, subchannelIndex);

            DibChannel *channel;

            if (channelMetadata->type == DIB_CHANNEL_TYPE_POWER) {
                numPowerChannels++;

                void *buffer = malloc(sizeof(GenericPowerChannel));
                memset(buffer, 0, sizeof(GenericPowerChannel));
                GenericPowerChannel *powerChannel = new (buffer) GenericPowerChannel(slotIndex, CH_NUM, subchannelIndex, (const PowerChannelMetadata *)channelMetadata);

                PowerChannel::g_channelAddress[CH_NUM] = ChannelAddress{slotIndex, subchannelIndex};
                PowerChannel::g_channels[CH_NUM] = powerChannel;
                powerChannel->initParams(moduleRevision);
                CH_NUM++;

                channel = powerChannel;
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
                channel = new DigitalInputChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT) {
                channel = new DigitalOutputChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_INPUT) {
                channel = new AnalogInputChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_OUTPUT) {
                channel = new AnalogOutputChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_PWM_SOURCE) {
                channel = new PWMSourceChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_RELAY) {
                channel = new RelayChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ROUTE) {
                channel = new RouteChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_TEMPERATURE) {
                channel = new TemperatureChannel(slotIndex, subchannelIndex);
            } else if (channelMetadata->type == DIB_CHANNEL_TYPE_USER) {
                channel = new UserChannel(slotIndex, subchannelIndex);
            } else {
                channel = new UnknownChannel(slotIndex, subchannelIndex);
            }

            channels[i] = channel;
        }

        assets->reserved = slotIndex;

        registerScpiCommands();

        eez::flow::start(assets);
    }
}

void GenericModule::registerScpiCommands() {
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (metadata->scpiCommands.count > 0) {
        scpiTransport.maxMessageSize = metadata->scpiMaxMessageSize;
        eez::scpi::registerModuleCommands(slotIndex, metadata);
    }
}

DibScpiTransport *getScpiTransport(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return nullptr;
    }
    // module commands are registered only by GenericModule::boot
    auto module = static_cast<GenericModule *>(g_slots[slotIndex]);
    if (!module || !module->assets || !module->comm.bridgeContext || module->comm.slotInError) {
        return nullptr;
    }
    return &module->scpiTransport;
}

static std::atomic<uint8_t> g_triggerState{BB3P_TRIGGER_STATE_IDLE};
static std::atomic<uint32_t> g_triggerExecution{0};

static bool isModuleConnected(GenericModule *module) {
    return module && module->assets && module->comm.bridgeContext && !module->comm.slotInError;
}

void setTriggerState(uint8_t state) {
    if (state == BB3P_TRIGGER_STATE_EXECUTING && g_triggerState != BB3P_TRIGGER_STATE_EXECUTING) {
        uint32_t execution = ++g_triggerExecution;
        if (execution == 0) {
            execution = ++g_triggerExecution;
        }
        // the modules armed now must finish the execution
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            auto module = static_cast<GenericModule *>(g_slots[slotIndex]);
            if (isModuleConnected(module)) {
                module->triggerStartedExecution = (module->triggerModuleFlags & BB3P_TRIGGER_ARMED) ? execution : 0;
            }
        }
    }

    // queued to each module in GenericModule::queueFields
    g_triggerState = state;
}

bool isTriggerExecutionFinished() {
    uint32_t execution = g_triggerExecution;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto module = static_cast<GenericModule *>(g_slots[slotIndex]);
        if (isModuleConnected(module) &&
            module->triggerStartedExecution == execution &&
            module->triggerFinishedExecution != execution
        ) {
            return false;
        }
    }
    return true;
}

int getTriggerError() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto module = static_cast<GenericModule *>(g_slots[slotIndex]);
        if (isModuleConnected(module) && module->triggerError != 0) {
            return module->triggerError;
        }
    }
    return 0;
}

bool isTriggerArmed() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto module = static_cast<GenericModule *>(g_slots[slotIndex]);
        if (isModuleConnected(module) && (module->triggerModuleFlags & BB3P_TRIGGER_ARMED)) {
            return true;
        }
    }
    return false;
}

void GenericModule::resync() {
    // called from the GUI thread, the reset is done in tick() (PSU thread)
    if (comm.bridgeContext) {
        comm.resyncRequested = true;
    }
}

DibChannel *GenericModule::findChannel(int subchannelIndex) {
    for (unsigned i = 0; i < numChannels; i++) {
        if (channels[i]->channelAddress.subchannelIndex == subchannelIndex) {
            return channels[i];
        }
    }
    return nullptr;
}

bool GenericModule::isPowerChannel(int subchannelIndex) {
    DibChannel *channelInfo = findChannel(subchannelIndex);
    return channelInfo && channelInfo->channelType == DIB_CHANNEL_TYPE_POWER;
}

bool GenericModule::isValidSubchannelIndex(int subchannelIndex) {
    return findChannel(subchannelIndex) != nullptr;
}

int GenericModule::getSubchannelIndexFromRelativeChannelIndex(int relativeChannelIndex) {
    if (relativeChannelIndex >= 0 && relativeChannelIndex < (int)numChannels) {
        return channels[relativeChannelIndex]->channelAddress.subchannelIndex;
    }
    return relativeChannelIndex;
}

bool GenericModule::hasOnlyPowerChannels() {
    return numPowerChannels > 0 && numPowerChannels == numChannels;
}

void GenericModule::initChannels() {
    if (!enabled) {
        return;
    }
    if (numPowerChannels > 0) {
        setTestResult(TEST_NONE);
    }
    for (unsigned i = 0; i < numChannels; i++) {
        channels[i]->init();
    }
}

void GenericModule::tick() {
    if (comm.resyncRequested.exchange(false) && comm.slotInError) {
        // if communication fails again the slot is declared in error again
        comm.resync();
        triggerStateSent = 0xFF;
        inhibitSent = 0xFF;
        datetimeSent = 0;
        setTestResult(TEST_OK);
        if (assets) {
            registerScpiCommands();
        }
    }

    // exchange frames continuously, even without queued fields, so the
    // module can send its fields (with variable frame size bridge only
    // received frames are handled if there are no queued fields)
    if (comm.bridgeContext) {
        comm.tick();
        comm.updateRxRates();
    }
}

// Queues channel field (tag, length, channel index, value) for sending to
// the module. Length covers channel index and value.
void GenericModule::sendChannelField(int subchannelIndex, uint16_t tag, const void *value, uint32_t valueLength) {
    uint8_t channelIndex = (uint8_t)subchannelIndex;
    comm.queueField(tag, &channelIndex, value, valueLength);
}

void GenericModule::onPowerDown() {
    if (numPowerChannels > 0) {
        setTestResult(TEST_FAILED);
    }
}

void GenericModule::writeUnsavedData() {
}

int GenericModule::findPage(const char *name, int fallbackPageId) {
    if (!assets) {
        return EEZ_PAGE_ID_NONE;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (metadata) {
        for (uint32_t i = 0; i < metadata->pageNames.count; i++) {
            const char *pageName = metadata->pageNames[i];
            if (pageName && strcmp(pageName, name) == 0) {
                return getExternalAssetsPageId(assets, (int)i + 1);
            }
        }
    }

    if (fallbackPageId == EEZ_PAGE_ID_NONE) {
        return EEZ_PAGE_ID_NONE;
    }
    return getExternalAssetsPageId(assets, fallbackPageId);
}

// Module pages: slot_view_vert (vertical layouts), slot_view_horz (horizontal
// layouts), slot_view_max (max layout, slot_view_vert if not defined) and
// slot_settings. Without these names, the pages with ids 1, 2 and 3.
int GenericModule::getSlotView() {
    if (persist_conf::getSlotViewConfigurationLayout() == SLOT_VIEW_CONFIGURATION_LAYOUT_MAX) {
        int pageId = findPage("slot_view_max", EEZ_PAGE_ID_NONE);
        if (pageId != EEZ_PAGE_ID_NONE) {
            return pageId;
        }
        return findPage("slot_view_vert", 1);
    }

    if (persist_conf::isVerticalSlotViewConfiguration()) {
        return findPage("slot_view_vert", 1);
    }

    return findPage("slot_view_horz", 2);
}

int GenericModule::getSlotSettingsPageId() {
    return findPage("slot_settings", 3);
}

int GenericModule::getLabelsAndColorsPageId() {
    if (getTestResult() == TEST_OK) {
        int pageId = findPage("slot_labels_and_colors", EEZ_PAGE_ID_NONE);
        if (pageId != EEZ_PAGE_ID_NONE) {
            return pageId;
        }
    }
    return Module::getLabelsAndColorsPageId();
}

void GenericModule::getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues) {
    if (!isPowerChannel(subchannelIndex)) {
        Module::getFunctionGeneratorFrequencyInfo(subchannelIndex, resourceIndex, min, max, stepValues);
        return;
    }

    // TODO: get this from the metadata, these are DCP405 values
    min = 0.01f;
    max = 200.0f;

    if (stepValues) {
        static float values[] = { 0.01f, 0.1f, 1.0f, 10.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
        stepValues->unit = UNIT_HERTZ;
    }
}

// Queues output enable flags of the power channels that changed and the
// custom fields set by setDibField.
void GenericModule::resetConfiguration() {
    Module::resetConfiguration();
    resetPending = true;
}

////////////////////////////////////////////////////////////////////////////////
// DIB SYNC requests, inhibit, all outputs off

static std::atomic<int> g_dibSyncGroupDepth{0};
static std::atomic<bool> g_inhibited{false};

static GenericModule *getGenericModule(int slotIndex);

void beginDibSyncGroup() {
    ++g_dibSyncGroupDepth;
}

void endDibSyncGroup(const bool *targetSlots) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        if (module && targetSlots[slotIndex]) {
            module->dibSyncRequested = true;
        }
    }
    --g_dibSyncGroupDepth;
}

void setInhibited(bool inhibited) {
    g_inhibited = inhibited;
}

void allOutputsOff() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        if (module) {
            module->allOutputsOffPending = true;
        }
    }
}

// called from tick(), when no DIB SYNC is in progress
static void sendRequestedDibSync() {
    if (g_dibSyncGroupDepth > 0) {
        return;
    }

    bool slots[NUM_SLOTS];
    bool any = false;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        slots[slotIndex] = module && module->dibSyncRequested.exchange(false);
        if (slots[slotIndex]) {
            any = true;
        }
    }

    if (any) {
        sendDibSync(slots);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Profile (D7): label, color and the persistent custom fields

struct GenericModuleProfileParameters : public Module::ProfileParameters {
    uint8_t numFields;
    uint32_t fieldValues[(MAX_SLOT_PARAMETERS_SIZE - sizeof(Module::ProfileParameters) - 4) / 4];
};

static_assert(sizeof(GenericModuleProfileParameters) <= MAX_SLOT_PARAMETERS_SIZE, "GenericModuleProfileParameters too large");

static const int MAX_PROFILE_FIELDS = sizeof(GenericModuleProfileParameters::fieldValues) / sizeof(uint32_t);

void GenericModule::resetProfileToDefaults(uint8_t *buffer) {
    Module::resetProfileToDefaults(buffer);
    auto parameters = (GenericModuleProfileParameters *)buffer;
    parameters->numFields = 0;
}

void GenericModule::getProfileParameters(uint8_t *buffer) {
    Module::getProfileParameters(buffer);
    auto parameters = (GenericModuleProfileParameters *)buffer;
    parameters->numFields = 0;

    if (!assets || !customFields) {
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    std::lock_guard<std::mutex> lock(customFieldsMutex);
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if ((customField->flags & DIB_FIELD_FLAG_PERSISTENT) && customField->size == sizeof(uint32_t) && parameters->numFields < MAX_PROFILE_FIELDS) {
            memcpy(&parameters->fieldValues[parameters->numFields++], customFields + customField->offset, sizeof(uint32_t));
        }
    }
}

void GenericModule::setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions) {
    Module::setProfileParameters(buffer, mismatch, recallOptions);
    auto parameters = (GenericModuleProfileParameters *)buffer;

    if (mismatch || !assets || !customFields || !customFieldsDirty) {
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    std::lock_guard<std::mutex> lock(customFieldsMutex);
    int profileFieldIndex = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if ((customField->flags & DIB_FIELD_FLAG_PERSISTENT) && customField->size == sizeof(uint32_t)) {
            memcpy(customFields + customField->offset, &parameters->fieldValues[profileFieldIndex++], sizeof(uint32_t));
            customFieldsDirty[fieldIndex] = true;
        }
    }
}

bool GenericModule::writeProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer) {
    if (!Module::writeProfileProperties(ctx, buffer)) {
        return false;
    }

    auto parameters = (const GenericModuleProfileParameters *)buffer;
    if (!assets) {
        return true;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    int profileFieldIndex = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if ((customField->flags & DIB_FIELD_FLAG_PERSISTENT) && customField->size == sizeof(uint32_t)) {
            uint32_t raw = parameters->fieldValues[profileFieldIndex++];
            const char *name = (const char *)customField->name;
            if (customField->valueType == VALUE_TYPE_FLOAT) {
                float value;
                memcpy(&value, &raw, sizeof(value));
                WRITE_PROPERTY(name, value);
            } else {
                int value;
                memcpy(&value, &raw, sizeof(value));
                WRITE_PROPERTY(name, value);
            }
        }
    }

    return true;
}

bool GenericModule::readProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer) {
    if (Module::readProfileProperties(ctx, buffer)) {
        return true;
    }

    auto parameters = (GenericModuleProfileParameters *)buffer;
    if (!assets) {
        return false;
    }

    // the fields not in the file get the current value
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    int profileFieldIndex = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count && profileFieldIndex < MAX_PROFILE_FIELDS; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if (!(customField->flags & DIB_FIELD_FLAG_PERSISTENT) || customField->size != sizeof(uint32_t)) {
            continue;
        }

        if (profileFieldIndex >= parameters->numFields) {
            std::lock_guard<std::mutex> lock(customFieldsMutex);
            memcpy(&parameters->fieldValues[profileFieldIndex], customFields + customField->offset, sizeof(uint32_t));
            parameters->numFields = profileFieldIndex + 1;
        }

        const char *name = (const char *)customField->name;
        if (customField->valueType == VALUE_TYPE_FLOAT) {
            float value;
            if (ctx.property(name, value)) {
                memcpy(&parameters->fieldValues[profileFieldIndex], &value, sizeof(value));
                return true;
            }
        } else {
            int value;
            if (ctx.property(name, value)) {
                memcpy(&parameters->fieldValues[profileFieldIndex], &value, sizeof(value));
                return true;
            }
        }

        profileFieldIndex++;
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////
// Values of the non-power channels (D12), for the data logging

void GenericModule::onChannelValueReceived(uint8_t subchannelIndex, const uint8_t *value, uint32_t valueLength) {
    if (subchannelIndex >= MAX_CHANNEL_VALUES || valueLength != 3 * sizeof(float) + sizeof(uint8_t)) {
        return;
    }
    ChannelValue &channelValue = channelValues[subchannelIndex];
    memcpy(&channelValue.value, value, sizeof(float));
    memcpy(&channelValue.min, value + 4, sizeof(float));
    memcpy(&channelValue.max, value + 8, sizeof(float));
    channelValue.unit = value[12];
    channelValue.received = true;
}

const GenericModule::ChannelValue *GenericModule::getChannelValue(int subchannelIndex) {
    if (subchannelIndex < 0 || subchannelIndex >= MAX_CHANNEL_VALUES || !channelValues[subchannelIndex].received) {
        return nullptr;
    }
    return &channelValues[subchannelIndex];
}

bool GenericModule::getMeasuredVoltage(int subchannelIndex, float &value, int *err) {
    auto channelValue = getChannelValue(subchannelIndex);
    if (!channelValue || channelValue->unit != BB3P_UNIT_VOLT) {
        return Module::getMeasuredVoltage(subchannelIndex, value, err);
    }
    value = channelValue->value;
    return true;
}

bool GenericModule::getMeasuredCurrent(int subchannelIndex, float &value, int *err) {
    auto channelValue = getChannelValue(subchannelIndex);
    if (!channelValue || channelValue->unit != BB3P_UNIT_AMPER) {
        return Module::getMeasuredCurrent(subchannelIndex, value, err);
    }
    value = channelValue->value;
    return true;
}

float GenericModule::getVoltageMinValue(int subchannelIndex) {
    auto channelValue = getChannelValue(subchannelIndex);
    return channelValue ? channelValue->min : Module::getVoltageMinValue(subchannelIndex);
}

float GenericModule::getVoltageMaxValue(int subchannelIndex) {
    auto channelValue = getChannelValue(subchannelIndex);
    return channelValue ? channelValue->max : Module::getVoltageMaxValue(subchannelIndex);
}

float GenericModule::getCurrentMinValue(int subchannelIndex) {
    auto channelValue = getChannelValue(subchannelIndex);
    return channelValue ? channelValue->min : Module::getCurrentMinValue(subchannelIndex);
}

float GenericModule::getCurrentMaxValue(int subchannelIndex) {
    auto channelValue = getChannelValue(subchannelIndex);
    return channelValue ? channelValue->max : Module::getCurrentMaxValue(subchannelIndex);
}

bool GenericModule::getDigitalInputData(int subchannelIndex, uint8_t &data, int *err) {
    auto channelValue = getChannelValue(subchannelIndex);
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channelValue || !channel || channel->channelType != DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
        return Module::getDigitalInputData(subchannelIndex, data, err);
    }
    data = (uint8_t)channelValue->value;
    return true;
}

void GenericModule::queueFields() {
    // before the settings (custom fields), they are applied after the reset
    if (resetPending.exchange(false)) {
        comm.queueField(BB3P_FIELD_TAG_RESET, nullptr, nullptr, 0);
    }

    uint8_t inhibited = g_inhibited ? 1 : 0;
    if (inhibited != inhibitSent) {
        inhibitSent = inhibited;
        comm.queueField(BB3P_FIELD_TAG_INHIBIT, nullptr, &inhibited, sizeof(inhibited));
    }

    if (allOutputsOffPending.exchange(false)) {
        comm.queueField(BB3P_FIELD_TAG_ALL_OUTPUTS_OFF, nullptr, nullptr, 0);
    }

    for (uint32_t i = 0; i < numChannels; i++) {
        channels[i]->queueFields();
    }

    scpiTransport.queueChunk(comm);

    // the execution before the state, the module handles a new execution
    // even if it didn't get the states in between
    uint8_t triggerState = g_triggerState;
    uint32_t triggerExecution = g_triggerExecution;
    if (triggerState != triggerStateSent || triggerExecution != triggerExecutionSent) {
        triggerStateSent = triggerState;
        triggerExecutionSent = triggerExecution;
        comm.queueField(BB3P_FIELD_TAG_TRIGGER_EXECUTION, nullptr, &triggerExecution, sizeof(triggerExecution));
        comm.queueField(BB3P_FIELD_TAG_TRIGGER_STATE, nullptr, &triggerState, sizeof(triggerState));
    }

    // every minute, at once if the clock was set back
    static const uint32_t DATETIME_PERIOD = 60;
    uint32_t now = psu::datetime::now();
    if (datetimeSent == 0 || now < datetimeSent || now - datetimeSent >= DATETIME_PERIOD) {
        datetimeSent = now;
        comm.queueField(BB3P_FIELD_TAG_DATETIME, nullptr, &now, sizeof(now));
    }

    if (!assets || !customFields || !customFieldsDirty) {
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];

        // copy the value under the lock and queue it outside of it, because
        // queueField can call DibComm::tick which calls queueFields again
        uint8_t value[sizeof(int32_t) > sizeof(float) ? sizeof(int32_t) : sizeof(float)];
        {
            std::lock_guard<std::mutex> lock(customFieldsMutex);
            if (!customFieldsDirty[fieldIndex] || customField->size > sizeof(value) || customField->direction == DIB_FIELD_DIRECTION_OUTPUT) {
                continue;
            }
            customFieldsDirty[fieldIndex] = false;
            memcpy(value, customFields + customField->offset, customField->size);
        }

        comm.queueField(BB3P_CUSTOM_FIELD_TAG_START + fieldIndex, nullptr, value, customField->size);
    }
}

int GenericModule::findDibField(const char *name) {
    if (!assets) {
        return -1;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
        const char *fieldName = (const char *)metadata->customFields[fieldIndex]->name;
        if (fieldName && strcmp(fieldName, name) == 0) {
            return (int)fieldIndex;
        }
    }

    return -1;
}

Value GenericModule::getDibField(int fieldIndex) {
    if (!assets) {
        printf("GenericModule::getDibField: slot %d has no assets\n", (int)slotIndex);
        return Value();
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->customFields.count) {
        printf("GenericModule::getDibField: slot %d, invalid field index %d (num custom fields: %d)\n",
            (int)slotIndex, fieldIndex, (int)metadata->customFields.count);
        return Value();
    }

    DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];

    if (customField->valueType == VALUE_TYPE_INT32) {
        int32_t value;
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        memcpy(&value, customFields + customField->offset, sizeof(int32_t));
        return Value(value, VALUE_TYPE_INT32);
    } else if (customField->valueType == VALUE_TYPE_FLOAT) {
        float value;
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        memcpy(&value, customFields + customField->offset, sizeof(float));
        return Value(value, (Unit)customField->unit);
    }

    printf("GenericModule::getDibField: slot %d, field %d (%s), unsupported value type %d\n",
        (int)slotIndex, fieldIndex, (const char *)customField->name, (int)customField->valueType);
    return Value();
}

void GenericModule::setDibField(int fieldIndex, const Value &sourceValue) {
    if (!assets) {
        printf("GenericModule::setDibField: slot %d has no assets\n", (int)slotIndex);
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->customFields.count) {
        printf("GenericModule::setDibField: slot %d, invalid field index %d (num custom fields: %d)\n",
            (int)slotIndex, fieldIndex, (int)metadata->customFields.count);
        return;
    }

    DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];

    if (customField->direction == DIB_FIELD_DIRECTION_OUTPUT) {
        printf("GenericModule::setDibField: slot %d, field %d (%s) is an output field (set by the module only)\n",
            (int)slotIndex, fieldIndex, (const char *)customField->name);
        return;
    }

    if (customField->valueType == VALUE_TYPE_INT32) {
        int32_t value = sourceValue.toInt32();
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        memcpy(customFields + customField->offset, &value, sizeof(int32_t));
        customFieldsDirty[fieldIndex] = true;
        return;
    } else if (customField->valueType == VALUE_TYPE_FLOAT) {
        float value = sourceValue.toFloat();
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        memcpy(customFields + customField->offset, &value, sizeof(float));
        customFieldsDirty[fieldIndex] = true;
        return;
    }

    printf("GenericModule::setDibField: slot %d, field %d (%s), unsupported value type %d\n",
        (int)slotIndex, fieldIndex, (const char *)customField->name, (int)customField->valueType);
}

void GenericModule::onCustomFieldReceived(uint16_t tag, uint8_t *value, uint32_t value_length) {
    if (!assets) {
        printf("GenericModule::onCustomFieldReceived: slot %d has no assets\n", (int)slotIndex);
        return;
    }

    int fieldIndex = tag - BB3P_CUSTOM_FIELD_TAG_START;
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->customFields.count) {
        printf("GenericModule::onCustomFieldReceived: slot %d, invalid tag %d, field index %d (num custom fields: %d)\n",
            (int)slotIndex, (int)tag, fieldIndex, (int)metadata->customFields.count);
        return;
    }

    DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];

    if (customField->size != value_length) {
        printf("GenericModule::onCustomFieldReceived: slot %d, field %d (%s), invalid value length %u (expected %u)\n",
            (int)slotIndex, fieldIndex, (const char *)customField->name, (unsigned)value_length, (unsigned)customField->size);
        return;
    }

    if (customField->valueType == VALUE_TYPE_INT32 || customField->valueType == VALUE_TYPE_FLOAT) {
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        // value set by setDibField and not yet sent wins over the received one
        if (!customFieldsDirty[fieldIndex]) {
            memcpy(customFields + customField->offset, value, value_length);
        }
        return;
    }

    printf("GenericModule::onCustomFieldReceived: slot %d, field %d (%s), unsupported value type %d\n",
        (int)slotIndex, fieldIndex, (const char *)customField->name, (int)customField->valueType);
}

void GenericModule::printChannelMetadata(DibChannelMetadata *channelMetadata, int subchannelIndex) {
    printf("Channel @n%02d\n", subchannelIndex + 1);

    if (channelMetadata->type == DIB_CHANNEL_TYPE_POWER) {
        printf("\tType: POWER\n");

        PowerChannelMetadata *powerChannelMetadata = (PowerChannelMetadata *)channelMetadata;

        static const Flag FEATURE_FLAGS[] = {
            { CH_FEATURE_VOLT, "VOLT" },
            { CH_FEATURE_CURRENT, "CURRENT" },
            { CH_FEATURE_POWER, "POWER" },
            { CH_FEATURE_OE, "OE" },
            { CH_FEATURE_RPROG, "RPROG" },
            { CH_FEATURE_RPOL, "RPOL" },
            { CH_FEATURE_CURRENT_DUAL_RANGE, "CURRENT_DUAL_RANGE" },
            { CH_FEATURE_HW_OVP, "HW_OVP" },
            { CH_FEATURE_COUPLING, "COUPLING" },
            { CH_FEATURE_DINPUT, "DINPUT" },
            { CH_FEATURE_DOUTPUT, "DOUTPUT" },
            { 0, nullptr }
        };
        printFlags("FEATURES", powerChannelMetadata->FEATURES, FEATURE_FLAGS);

        printf("\tU_MIN: %f\n", powerChannelMetadata->U_MIN);
        printf("\tU_DEF: %f\n", powerChannelMetadata->U_DEF);
        printf("\tU_MAX: %f\n", powerChannelMetadata->U_MAX);
        
        printf("\tU_MIN_STEP: %f\n", powerChannelMetadata->U_MIN_STEP);
        printf("\tU_DEF_STEP: %f\n", powerChannelMetadata->U_DEF_STEP);
        printf("\tU_MAX_STEP: %f\n", powerChannelMetadata->U_MAX_STEP);

        printf("\tI_MIN: %f\n", powerChannelMetadata->I_MIN);
        printf("\tI_DEF: %f\n", powerChannelMetadata->I_DEF);
        printf("\tI_MAX: %f\n", powerChannelMetadata->I_MAX);
        
        printf("\tI_MON_MIN: %f\n", powerChannelMetadata->I_MON_MIN);

        printf("\tI_MIN_STEP: %f\n", powerChannelMetadata->I_MIN_STEP);
        printf("\tI_DEF_STEP: %f\n", powerChannelMetadata->I_DEF_STEP);
        printf("\tI_MAX_STEP: %f\n", powerChannelMetadata->I_MAX_STEP);

        printf("\tI_LOW_RANGE_MAX: %f\n", powerChannelMetadata->I_LOW_RANGE_MAX);

        printFloatList("U_CAL_POINTS", powerChannelMetadata->U_CAL_POINTS);
        printf("\tU_CAL_I_SET: %f\n", powerChannelMetadata->U_CAL_I_SET);

        printFloatList("I_CAL_POINTS", powerChannelMetadata->I_CAL_POINTS);
        printf("\tI_CAL_U_SET: %f\n", powerChannelMetadata->I_CAL_U_SET);

        printFloatList("I_LOW_RANGE_CAL_POINTS", powerChannelMetadata->I_LOW_RANGE_CAL_POINTS);
        printf("\tI_LOW_RANGE_CAL_U_SET: %f\n", powerChannelMetadata->I_LOW_RANGE_CAL_U_SET);

        static const Flag PROTECTION_FLAGS[] = {
            { OVP_DEFAULT_STATE, "OVP" },
            { OCP_DEFAULT_STATE, "OCP" },
            { OPP_DEFAULT_STATE, "OPP" },
            { 0, nullptr }
        };
        printFlags("PROTECTION_DEFAULT_STATE", powerChannelMetadata->PROTECTION_DEFAULT_STATE, PROTECTION_FLAGS);

        printf("\tOVP_MIN_DELAY: %f\n", powerChannelMetadata->OVP_MIN_DELAY);
        printf("\tOVP_DEFAULT_DELAY: %f\n", powerChannelMetadata->OVP_DEFAULT_DELAY);
        printf("\tOVP_MAX_DELAY: %f\n", powerChannelMetadata->OVP_MAX_DELAY);

        printf("\tOCP_MIN_DELAY: %f\n", powerChannelMetadata->OCP_MIN_DELAY);
        printf("\tOCP_DEFAULT_DELAY: %f\n", powerChannelMetadata->OCP_DEFAULT_DELAY);
        printf("\tOCP_MAX_DELAY: %f\n", powerChannelMetadata->OCP_MAX_DELAY);

        printf("\tOPP_MIN_DELAY: %f\n", powerChannelMetadata->OPP_MIN_DELAY);
        printf("\tOPP_DEFAULT_DELAY: %f\n", powerChannelMetadata->OPP_DEFAULT_DELAY);
        printf("\tOPP_MAX_DELAY: %f\n", powerChannelMetadata->OPP_MAX_DELAY);
        printf("\tOPP_MIN_LEVEL: %f\n", powerChannelMetadata->OPP_MIN_LEVEL);
        printf("\tOPP_DEFAULT_LEVEL: %f\n", powerChannelMetadata->OPP_DEFAULT_LEVEL);

        printf("\tPTOT: %f\n", powerChannelMetadata->PTOT);

        printf("\tU_RESOLUTION: %f\n", powerChannelMetadata->U_RESOLUTION);
        printf("\tU_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannelMetadata->U_RESOLUTION_DURING_CALIBRATION);
        printf("\tI_RESOLUTION: %f\n", powerChannelMetadata->I_RESOLUTION);
        printf("\tI_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannelMetadata->I_RESOLUTION_DURING_CALIBRATION);
        printf("\tI_LOW_RESOLUTION: %f\n", powerChannelMetadata->I_LOW_RESOLUTION);
        printf("\tI_LOW_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannelMetadata->I_LOW_RESOLUTION_DURING_CALIBRATION);
        printf("\tP_RESOLUTION: %f\n", powerChannelMetadata->P_RESOLUTION);

        printf("\tVOLTAGE_GND_OFFSET: %f\n", powerChannelMetadata->VOLTAGE_GND_OFFSET);
        printf("\tCURRENT_GND_OFFSET: %f\n", powerChannelMetadata->CURRENT_GND_OFFSET);

        printf("\tCALIBRATION_DATA_TOLERANCE_PERCENT: %f\n", powerChannelMetadata->CALIBRATION_DATA_TOLERANCE_PERCENT);
        printf("\tCALIBRATION_MID_TOLERANCE_PERCENT: %f\n", powerChannelMetadata->CALIBRATION_MID_TOLERANCE_PERCENT);

        printf("\tMON_REFRESH_RATE_MS: %u\n", (unsigned int)powerChannelMetadata->MON_REFRESH_RATE_MS);

        printf("\tU_RAMP_DURATION_MIN_VALUE: %f\n", powerChannelMetadata->U_RAMP_DURATION_MIN_VALUE);

        printf("\tOCP_TRIP_LEVEL_PERCENT: %f\n", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT);
        printf("\tOCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE: %f\n", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE);
        printf("\tOCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE: %f\n", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE);
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
        printf("\tType: DIGITAL_INPUT\n");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT) {
        printf("\tType: DIGITAL_OUTPUT\n");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_INPUT) {
        printf("\tType: ANALOG_INPUT\n");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_OUTPUT) {
        printf("\tType: ANALOG_OUTPUT\n");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_PWM_SOURCE) {
        printf("\tType: PWM_SOURCE\n");

        PWMSourceChannelMetadata *pwmSourceChannelMetadata = (PWMSourceChannelMetadata *)channelMetadata;

        printf("\tMIN_FREQUENCY: %f\n", pwmSourceChannelMetadata->MIN_FREQUENCY);
        printf("\tMAX_FREQUENCY: %f\n", pwmSourceChannelMetadata->MAX_FREQUENCY);
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_RELAY) {
        printf("\tType: RELAY\n");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ROUTE) {
        printf("\tType: ROUTE\n");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_TEMPERATURE) {
        printf("\tType: TEMPERATURE\n");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_USER) {
        printf("\tType: USER\n");
    } else {
        printf("\tType: UNKNOWN\n");
    }
}

void GenericModule::printFlags(const char *name, uint32_t value, const Flag *flags) {
    printf("\t%s: ", name);
    bool first = true;
    for (const Flag *flag = flags; flag->name; flag++) {
        if (value & flag->mask) {
            printf(first ? "%s" : " | %s", flag->name);
            first = false;
        }
    }
    printf("\n");
}

void GenericModule::printFloatList(const char *name, const ListOfFundamentalType<float> &list) {
    printf("\t%s: ", name);
    for (uint32_t i = 0; i < list.count; i++) {
        printf(i > 0 ? ", %f" : "%f", list[i]);
    }
    printf("\n");
}

void GenericModule::setEnabled(bool value) {
    if (enabled != value) {
        if (enabled) {
            for (unsigned i = 0; i < numChannels; i++) {
                if (channels[i]->channelType == DIB_CHANNEL_TYPE_POWER) {
                    GenericPowerChannel &channel = *(GenericPowerChannel *)channels[i];
                    if (channel.isOk()) {
                        if (channel.powerChannelIndex < 2 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
                            channel_dispatcher::setCouplingType(channel_dispatcher::COUPLING_TYPE_NONE, nullptr);
                        }

                        channel.setVoltage(channel.params.U_MIN);
                        channel.setCurrent(channel.params.I_MIN);
                        channel_dispatcher::outputEnable(channel.channelAddress, false, nullptr);
                        channel.onPowerDown();
                    }
                }
            }
        }

        Module::setEnabled(value);

        if (enabled) {
            initChannels();

            for (unsigned i = 0; i < numChannels; i++) {
                if (channels[i]->channelType == DIB_CHANNEL_TYPE_POWER) {
                    GenericPowerChannel &channel = *(GenericPowerChannel *)channels[i];
                    channel.test();

                    if (channel.isOk()) {
                        channel.setVoltage(channel.params.U_MIN);
                        channel.setCurrent(channel.params.I_MIN);
                        channel_dispatcher::outputEnable(channel.channelAddress, false, nullptr);
                    }
                }
            }
        }
    }
}

void GenericModule::resetPowerChannelProfileToDefaults(int powerChannelIndex, uint8_t *buffer) {
    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    parameters->flags.output_enabled = 0;
    parameters->flags.sense_enabled = 0;

    parameters->flags.rprog_enabled = 0;

    parameters->flags.u_state = channel.params.OVP_DEFAULT_STATE;
    if (channel.params.features & CH_FEATURE_HW_OVP) {
        parameters->flags.u_type = 1; // HW
    } else {
        parameters->flags.u_type = 0; // SW
    }    
    parameters->flags.i_state = channel.params.OCP_DEFAULT_STATE;
    parameters->flags.p_state = channel.params.OPP_DEFAULT_STATE;

    parameters->u_set = channel.params.U_MIN;
    parameters->u_step = channel.params.U_DEF_STEP;
    parameters->u_limit = channel.u.max;

    parameters->i_set = channel.params.I_MIN;
    parameters->i_step = channel.params.I_DEF_STEP;
    parameters->i_limit = channel.i.max;

    parameters->p_limit = channel.roundChannelValue(UNIT_WATT, channel.params.PTOT);

    parameters->u_delay = channel.params.OVP_DEFAULT_DELAY;
    parameters->u_level = channel.u.max;
    parameters->i_delay = channel.params.OCP_DEFAULT_DELAY;
    parameters->p_delay = channel.params.OPP_DEFAULT_DELAY;
    parameters->p_level = channel.params.OPP_DEFAULT_LEVEL;

    parameters->displayValues[0].type = DISPLAY_VALUE_VOLTAGE;
	parameters->displayValues[0].scale = DISPLAY_VALUE_SCALE_LIMIT;

	parameters->displayValues[1].type = DISPLAY_VALUE_CURRENT;
	parameters->displayValues[1].scale = DISPLAY_VALUE_SCALE_LIMIT;
	
	parameters->ytViewRate = GUI_YT_VIEW_RATE_DEFAULT;

#ifdef EEZ_PLATFORM_SIMULATOR
    parameters->load_enabled = 0;
    parameters->load = 0;
    parameters->voltProgExt = 0;
#endif

    parameters->flags.u_triggerMode = TRIGGER_MODE_FIXED;
    parameters->flags.i_triggerMode = TRIGGER_MODE_FIXED;
    parameters->flags.triggerOutputState = 1;
    parameters->flags.triggerOnListStop = TRIGGER_ON_LIST_STOP_OUTPUT_OFF;
    parameters->u_triggerValue = channel.params.U_MIN;
    parameters->i_triggerValue = channel.params.I_MIN;
    parameters->listCount = 0;

    parameters->flags.currentRangeSelectionMode = CURRENT_RANGE_SELECTION_USE_BOTH;
    parameters->flags.autoSelectCurrentRange = 0;

    parameters->flags.trackingEnabled = 0;

    parameters->u_rampDuration = RAMP_DURATION_DEF_VALUE_U;
    parameters->i_rampDuration = RAMP_DURATION_DEF_VALUE_I;

    parameters->outputDelayDuration = 0;
    
    *parameters->label = 0;
    parameters->color = 0;
}

void GenericModule::getPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer) {
    assert(sizeof(PowerChannelProfileParameters) < MAX_CHANNEL_PARAMETERS_SIZE);

    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    parameters->flags.output_enabled = channel.flags.outputEnabled;
    parameters->flags.sense_enabled = channel.flags.senseEnabled;

    if (channel.params.features & CH_FEATURE_RPROG) {
        parameters->flags.rprog_enabled = channel.flags.rprogEnabled;
    } else {
        parameters->flags.rprog_enabled = 0;
    }

    parameters->flags.u_state = channel.prot_conf.flags.u_state;
    parameters->flags.u_type = channel.prot_conf.flags.u_type;
    parameters->flags.i_state = channel.prot_conf.flags.i_state;
    parameters->flags.p_state = channel.prot_conf.flags.p_state;

    parameters->u_set = channel.getUSet();
    parameters->u_step = channel.u.step;
    parameters->u_limit = channel.u.limit;

    parameters->i_set = channel.getISet();
    parameters->i_step = channel.i.step;
    parameters->i_limit = channel.i.limit;

    parameters->p_limit = channel.p_limit;

    parameters->u_delay = channel.prot_conf.u_delay;
    parameters->u_level = channel.prot_conf.u_level;
    parameters->i_delay = channel.prot_conf.i_delay;
    parameters->p_delay = channel.prot_conf.p_delay;
    parameters->p_level = channel.prot_conf.p_level;

    parameters->displayValues[0] = channel.displayValues[0];
    parameters->displayValues[1] = channel.displayValues[1];
    parameters->ytViewRate = channel.ytViewRate;

#ifdef EEZ_PLATFORM_SIMULATOR
    parameters->load_enabled = channel.simulator.load_enabled;
    parameters->load = channel.simulator.load;
    parameters->voltProgExt = channel.simulator.voltProgExt;
#endif

    parameters->flags.u_triggerMode = channel.flags.voltageTriggerMode;
    parameters->flags.i_triggerMode = channel.flags.currentTriggerMode;
    parameters->flags.triggerOutputState = channel.flags.triggerOutputState;
    parameters->flags.triggerOnListStop = channel.flags.triggerOnListStop;
    parameters->u_triggerValue = channel.u.triggerLevel;
    parameters->i_triggerValue = channel.i.triggerLevel;
    parameters->listCount = list::getListCount(channel);

    parameters->flags.currentRangeSelectionMode = channel.flags.currentRangeSelectionMode;
    parameters->flags.autoSelectCurrentRange = channel.flags.autoSelectCurrentRange;

    parameters->flags.trackingEnabled = channel.flags.trackingEnabled;

    parameters->u_rampDuration = channel.u.rampDuration;
    parameters->i_rampDuration = channel.i.rampDuration;

    parameters->outputDelayDuration = channel.outputDelayDuration;

    stringCopy(parameters->label, sizeof(parameters->label), channel.label);
    parameters->color = channel.color;
}

void GenericModule::setPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) {
    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    channel.flags.currentRangeSelectionMode = parameters->flags.currentRangeSelectionMode;
    channel.flags.autoSelectCurrentRange = parameters->flags.autoSelectCurrentRange;

    channel.u.set = channel.roundChannelValue(UNIT_VOLT, MIN(parameters->u_set, channel.u.max));
    channel.u.step = channel.roundChannelValue(UNIT_VOLT, parameters->u_step);
    channel.u.limit = channel.roundChannelValue(UNIT_VOLT, MIN(parameters->u_limit, channel.u.max));

    channel.i.set = channel.roundChannelValue(UNIT_AMPER, MIN(parameters->i_set, channel.i.max));
    channel.i.step = channel.roundChannelValue(UNIT_AMPER, parameters->i_step);

    channel.p_limit = channel.roundChannelValue(UNIT_WATT, MIN(parameters->p_limit, channel.u.max * channel.i.max));

    channel.prot_conf.u_delay = parameters->u_delay;
    channel.prot_conf.u_level = parameters->u_level;
    channel.prot_conf.i_delay = parameters->i_delay;
    channel.prot_conf.p_delay = parameters->p_delay;
    channel.prot_conf.p_level = parameters->p_level;

    channel.prot_conf.flags.u_state = parameters->flags.u_state;
    channel.prot_conf.flags.u_type = parameters->flags.u_type;
    channel.prot_conf.flags.i_state = parameters->flags.i_state;
    channel.prot_conf.flags.p_state = parameters->flags.p_state;

    channel.setCurrentLimit(parameters->i_limit);

#ifdef EEZ_PLATFORM_SIMULATOR
    channel.simulator.load_enabled = parameters->load_enabled;
    channel.simulator.load = parameters->load;
    channel.simulator.voltProgExt = parameters->voltProgExt;
#endif

    channel.flags.outputEnabled = 
        channel.isTripped() ||
        (!persist_conf::devConf.outputProtectionMeasureDisabled && channel.isErrorInputVoltageDetectedWhenChannellIsOff()) ||
        mismatch ||
        (recallOptions & profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT) ? 
            0 : 
            parameters->flags.output_enabled;
    channel.flags.senseEnabled = parameters->flags.sense_enabled;

    if (channel.params.features & CH_FEATURE_RPROG) {
        channel.flags.rprogEnabled = parameters->flags.rprog_enabled;
    } else {
        channel.flags.rprogEnabled = 0;
    }

    channel.displayValues[0] = parameters->displayValues[0];
    channel.displayValues[1] = parameters->displayValues[1];
    channel.ytViewRate = parameters->ytViewRate;
    if (channel.displayValues[0].type == 0 && channel.displayValues[1].type == 0) {
		channel.displayValues[0].type = DISPLAY_VALUE_VOLTAGE;
		channel.displayValues[0].scale = DISPLAY_VALUE_SCALE_LIMIT;

		channel.displayValues[1].type = DISPLAY_VALUE_CURRENT;
		channel.displayValues[1].scale = DISPLAY_VALUE_SCALE_LIMIT;
	}
    if (channel.ytViewRate == 0) {
        channel.ytViewRate = GUI_YT_VIEW_RATE_DEFAULT;
    }

    channel.flags.voltageTriggerMode = (TriggerMode)parameters->flags.u_triggerMode;
    channel.flags.currentTriggerMode = (TriggerMode)parameters->flags.i_triggerMode;
    channel.flags.triggerOutputState = parameters->flags.triggerOutputState;
    channel.flags.triggerOnListStop = parameters->flags.triggerOnListStop;
    channel.u.triggerLevel = channel.roundChannelValue(UNIT_VOLT, parameters->u_triggerValue);
    channel.i.triggerLevel = channel.roundChannelValue(UNIT_AMPER, parameters->i_triggerValue);
    list::setListCount(channel, parameters->listCount);

    channel.flags.trackingEnabled = parameters->flags.trackingEnabled;
    if (channel.flags.trackingEnabled) {
        ++numTrackingChannels;
    }

    channel.u.rampDuration = parameters->u_rampDuration;
    if (channel.u.rampDuration > 0 && channel.u.rampDuration < channel.params.U_RAMP_DURATION_MIN_VALUE) {
        channel.u.rampDuration = channel.params.U_RAMP_DURATION_MIN_VALUE;
    }
    channel.i.rampDuration = parameters->i_rampDuration;

    channel.outputDelayDuration = parameters->outputDelayDuration;

    stringCopy(channel.label, sizeof(channel.label), parameters->label);
    channel.color = parameters->color;
}

bool GenericModule::writePowerChannelProfileProperties(profile::WriteContext &ctx, const uint8_t *buffer) {
    auto parameters = (const PowerChannelProfileParameters *)buffer;

    WRITE_PROPERTY("output_enabled", parameters->flags.output_enabled);
    WRITE_PROPERTY("sense_enabled", parameters->flags.sense_enabled);
    WRITE_PROPERTY("u_state", parameters->flags.u_state);
    WRITE_PROPERTY("i_state", parameters->flags.i_state);
    WRITE_PROPERTY("p_state", parameters->flags.p_state);
    WRITE_PROPERTY("rprog_enabled", parameters->flags.rprog_enabled);
	WRITE_PROPERTY("u_triggerMode", parameters->flags.u_triggerMode);
    WRITE_PROPERTY("i_triggerMode", parameters->flags.i_triggerMode);
    WRITE_PROPERTY("currentRangeSelectionMode", parameters->flags.currentRangeSelectionMode);
    WRITE_PROPERTY("autoSelectCurrentRange", parameters->flags.autoSelectCurrentRange);
    WRITE_PROPERTY("triggerOutputState", parameters->flags.triggerOutputState);
    WRITE_PROPERTY("triggerOnListStop", parameters->flags.triggerOnListStop);
    WRITE_PROPERTY("u_type", parameters->flags.u_type);
    WRITE_PROPERTY("trackingEnabled", parameters->flags.trackingEnabled);

    WRITE_PROPERTY("u_set", parameters->u_set);
    WRITE_PROPERTY("u_step", parameters->u_step);
    WRITE_PROPERTY("u_limit", parameters->u_limit);
    WRITE_PROPERTY("u_delay", parameters->u_delay);
    WRITE_PROPERTY("u_level", parameters->u_level);
    WRITE_PROPERTY("i_set", parameters->i_set);
    WRITE_PROPERTY("i_step", parameters->i_step);
    WRITE_PROPERTY("i_limit", parameters->i_limit);
    WRITE_PROPERTY("i_delay", parameters->i_delay);
    WRITE_PROPERTY("p_limit", parameters->p_limit);
    WRITE_PROPERTY("p_delay", parameters->p_delay);
    WRITE_PROPERTY("p_level", parameters->p_level);
	
	WRITE_PROPERTY("displayValue1.type", parameters->displayValues[0].type);
	WRITE_PROPERTY("displayValue1.scale", parameters->displayValues[0].scale);
	WRITE_PROPERTY("displayValue1.range", parameters->displayValues[0].range);
	
	WRITE_PROPERTY("displayValue2.type", parameters->displayValues[1].type);
	WRITE_PROPERTY("displayValue2.scale", parameters->displayValues[1].scale);
	WRITE_PROPERTY("displayValue2.range", parameters->displayValues[1].range);

	WRITE_PROPERTY("ytViewRate", parameters->ytViewRate);

	WRITE_PROPERTY("u_triggerValue", parameters->u_triggerValue);
    WRITE_PROPERTY("i_triggerValue", parameters->i_triggerValue);
    WRITE_PROPERTY("listCount", parameters->listCount);

    WRITE_PROPERTY("u_rampDuration", parameters->u_rampDuration);
    WRITE_PROPERTY("i_rampDuration", parameters->i_rampDuration);

    WRITE_PROPERTY("outputDelayDuration", parameters->outputDelayDuration);

    WRITE_PROPERTY("label", parameters->label);
    WRITE_PROPERTY("color", parameters->color);

#ifdef EEZ_PLATFORM_SIMULATOR
    WRITE_PROPERTY("load_enabled", parameters->load_enabled);
    WRITE_PROPERTY("load", parameters->load);
    WRITE_PROPERTY("voltProgExt", parameters->voltProgExt);
#endif

    return true;
}

bool GenericModule::readPowerChannelProfileProperties(profile::ReadContext &ctx, uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;

    READ_FLAG("output_enabled", parameters->flags.output_enabled);
    READ_FLAG("sense_enabled", parameters->flags.sense_enabled);
    READ_FLAG("u_state", parameters->flags.u_state);
    READ_FLAG("i_state", parameters->flags.i_state);
    READ_FLAG("p_state", parameters->flags.p_state);
    READ_FLAG("rprog_enabled", parameters->flags.rprog_enabled);
    READ_FLAG("u_triggerMode", parameters->flags.u_triggerMode);
    READ_FLAG("i_triggerMode", parameters->flags.i_triggerMode);
    READ_FLAG("currentRangeSelectionMode", parameters->flags.currentRangeSelectionMode);
    READ_FLAG("autoSelectCurrentRange", parameters->flags.autoSelectCurrentRange);
    READ_FLAG("triggerOutputState", parameters->flags.triggerOutputState);
    READ_FLAG("triggerOnListStop", parameters->flags.triggerOnListStop);
    READ_FLAG("u_type", parameters->flags.u_type);
    READ_FLAG("trackingEnabled", parameters->flags.trackingEnabled);

    READ_PROPERTY("u_set", parameters->u_set);
    READ_PROPERTY("u_step", parameters->u_step);
    READ_PROPERTY("u_limit", parameters->u_limit);
    READ_PROPERTY("u_delay", parameters->u_delay);
    READ_PROPERTY("u_level", parameters->u_level);
    READ_PROPERTY("i_set", parameters->i_set);
    READ_PROPERTY("i_step", parameters->i_step);
    READ_PROPERTY("i_limit", parameters->i_limit);
    READ_PROPERTY("i_delay", parameters->i_delay);
    READ_PROPERTY("p_limit", parameters->p_limit);
    READ_PROPERTY("p_delay", parameters->p_delay);
    READ_PROPERTY("p_level", parameters->p_level);

	READ_PROPERTY("displayValue1.type", parameters->displayValues[0].type);
	READ_PROPERTY("displayValue1.scale", parameters->displayValues[0].scale);
	READ_PROPERTY("displayValue1.range", parameters->displayValues[0].range);
	
	READ_PROPERTY("displayValue2.type", parameters->displayValues[1].type);
	READ_PROPERTY("displayValue2.scale", parameters->displayValues[1].scale);
	READ_PROPERTY("displayValue2.range", parameters->displayValues[1].range);

	READ_PROPERTY("ytViewRate", parameters->ytViewRate);
	
	READ_PROPERTY("u_triggerValue", parameters->u_triggerValue);
    READ_PROPERTY("i_triggerValue", parameters->i_triggerValue);
    READ_PROPERTY("listCount", parameters->listCount);

    READ_PROPERTY("u_rampDuration", parameters->u_rampDuration);
    READ_PROPERTY("i_rampDuration", parameters->i_rampDuration);

    READ_PROPERTY("outputDelayDuration", parameters->outputDelayDuration);

    READ_STRING_PROPERTY("label", parameters->label, PowerChannel::CHANNEL_LABEL_MAX_LENGTH);
    READ_PROPERTY("color", parameters->color);

#ifdef EEZ_PLATFORM_SIMULATOR
    READ_PROPERTY("load_enabled", parameters->load_enabled);
    READ_PROPERTY("load", parameters->load);
    READ_PROPERTY("voltProgExt", parameters->voltProgExt);
#endif

    return false;
}

bool GenericModule::getProfileOutputEnable(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->flags.output_enabled;
}

float GenericModule::getProfileUSet(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->u_set;
}

float GenericModule::getProfileISet(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->i_set;
}

bool GenericModule::testAutoRecallValuesMatch(uint8_t *bufferRecall, uint8_t *bufferDefault) {
    auto recallParameters = (PowerChannelProfileParameters *)bufferRecall;
    auto defaultParameters = (PowerChannelProfileParameters *)bufferDefault;

    return 
        recallParameters->u_set == defaultParameters->u_set &&
        recallParameters->i_set == defaultParameters->i_set;
}

eez_err_t GenericModule::getLabel(const char *&label) {
    if (!hasOnlyPowerChannels()) {
        return Module::getLabel(label);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t GenericModule::setLabel(const char *label, int length) {
    if (!hasOnlyPowerChannels()) {
        return Module::setLabel(label, length);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t GenericModule::getColor(uint8_t &color) {
    if (!hasOnlyPowerChannels()) {
        return Module::getColor(color);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t GenericModule::setColor(uint8_t color) {
    if (!hasOnlyPowerChannels()) {
        return Module::setColor(color);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

size_t GenericModule::getChannelLabelMaxLength(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelLabelMaxLength(subchannelIndex);
    }

    return PowerChannel::CHANNEL_LABEL_MAX_LENGTH;
}

const char *GenericModule::getChannelLabel(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelLabel(subchannelIndex);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->getLabel();
}

const char *GenericModule::getDefaultChannelLabel(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getDefaultChannelLabel(subchannelIndex);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->getDefaultLabel();
}

eez_err_t GenericModule::getChannelLabel(int subchannelIndex, const char *&label) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelLabel(subchannelIndex, label);
    }

    label = getChannelLabel(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t GenericModule::setChannelLabel(int subchannelIndex, const char *label, int length) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setChannelLabel(subchannelIndex, label, length);
    }

    if (length == -1) {
        length = (int)strlen(label);
    }
    if (length > (int)PowerChannel::CHANNEL_LABEL_MAX_LENGTH) {
        length = PowerChannel::CHANNEL_LABEL_MAX_LENGTH;
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    memcpy(channel->label, label, length);
    channel->label[length] = 0;
    return SCPI_RES_OK;
}

uint8_t GenericModule::getChannelColor(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelColor(subchannelIndex);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->color;
}

eez_err_t GenericModule::getChannelColor(int subchannelIndex, uint8_t &color) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelColor(subchannelIndex, color);
    }

    color = getChannelColor(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t GenericModule::setChannelColor(int subchannelIndex, uint8_t color) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setChannelColor(subchannelIndex, color);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    channel->color = color;
    return SCPI_RES_OK;
}

bool GenericModule::getCalibrationConfiguration(int subchannelIndex, CalibrationConfiguration &calConf, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getCalibrationConfiguration(subchannelIndex, calConf, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    memcpy(&calConf, &channel->cal_conf, sizeof(CalibrationConfiguration));
    return true;
}

bool GenericModule::setCalibrationConfiguration(int subchannelIndex, const CalibrationConfiguration &calConf, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setCalibrationConfiguration(subchannelIndex, calConf, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    memcpy(&channel->cal_conf, &calConf, sizeof(CalibrationConfiguration));
    return true;
}

bool GenericModule::getCalibrationRemark(int subchannelIndex, const char *&calibrationRemark, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getCalibrationRemark(subchannelIndex, calibrationRemark, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    calibrationRemark = channel->cal_conf.calibrationRemark;
    return true;
}

bool GenericModule::getCalibrationDate(int subchannelIndex, uint32_t &calibrationDate, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getCalibrationDate(subchannelIndex, calibrationDate, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    calibrationDate = channel->cal_conf.calibrationDate;
    return true;
}

int GenericModule::getNumDlogResources(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        // channels with the values from the module (D12)
        auto channelValue = getChannelValue(subchannelIndex);
        DibChannel *channel = findChannel(subchannelIndex);
        if (channelValue && channel) {
            if (channel->channelType == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
                return 8;
            }
            if (channelValue->unit == BB3P_UNIT_VOLT || channelValue->unit == BB3P_UNIT_AMPER) {
                return 1;
            }
        }
        return Module::getNumDlogResources(subchannelIndex);
    }

    if (
        slotIndex == 1 && (
            channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || 
            channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES
        )
    ) {
        return 0;
    }

    return 3;
}

DlogResourceType GenericModule::getDlogResourceType(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        auto channelValue = getChannelValue(subchannelIndex);
        DibChannel *channel = findChannel(subchannelIndex);
        if (channelValue && channel) {
            if (channel->channelType == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
                return (DlogResourceType)(DLOG_RESOURCE_TYPE_DIN0 + resourceIndex);
            }
            if (channelValue->unit == BB3P_UNIT_VOLT) {
                return DLOG_RESOURCE_TYPE_U;
            }
            if (channelValue->unit == BB3P_UNIT_AMPER) {
                return DLOG_RESOURCE_TYPE_I;
            }
        }
        return Module::getDlogResourceType(subchannelIndex, resourceIndex);
    }

    static const DlogResourceType g_resourceTypes[] = { DLOG_RESOURCE_TYPE_U, DLOG_RESOURCE_TYPE_I, DLOG_RESOURCE_TYPE_P };
    return g_resourceTypes[resourceIndex];
}

static char g_resourceLabel[20];

const char *GenericModule::getDlogResourceLabel(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        auto channelValue = getChannelValue(subchannelIndex);
        DibChannel *channel = findChannel(subchannelIndex);
        if (channelValue && channel) {
            const char *label = getChannelLabel(subchannelIndex);
            if (!label || !*label) {
                label = getDefaultChannelLabel(subchannelIndex);
            }
            if (channel->channelType == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
                snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %d", label ? label : "", resourceIndex + 1);
            } else {
                snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s", label ? label : "");
            }
            return g_resourceLabel;
        }
        return Module::getDlogResourceLabel(subchannelIndex, resourceIndex);
    }

    static const char *g_resourceTypeLabels[] = { "U", "I", "P" };
    auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", channel->getLabelOrDefault(), g_resourceTypeLabels[resourceIndex]);
    return g_resourceLabel;
}

int GenericModule::getNumFunctionGeneratorResources(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getNumFunctionGeneratorResources(subchannelIndex);
    }

	auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

	if (channel->powerChannelIndex == 1 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES)) {
		return 0;
	}

	if (channel->flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; i++) {
            if (PowerChannel::get(i).flags.trackingEnabled) {
				if (channel->powerChannelIndex > PowerChannel::get(i).powerChannelIndex) {
					return 0;
				}
				break;
            }
        }
    }
	
	return 2;
}

FunctionGeneratorResourceType GenericModule::getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getFunctionGeneratorResourceType(subchannelIndex, resourceIndex);
    }

	return resourceIndex == 0 ? FUNCTION_GENERATOR_RESOURCE_TYPE_U : FUNCTION_GENERATOR_RESOURCE_TYPE_I;
}

bool GenericModule::getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, triggerMode, err);
    }

    if (resourceIndex == 0) {
        triggerMode = getVoltageTriggerMode(subchannelIndex);
        return true;
    }

    if (resourceIndex == 1) {
        triggerMode = getCurrentTriggerMode(subchannelIndex);
        return true;
    }

    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }

    return false;
}

bool GenericModule::setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, triggerMode, err);
    }

    if (resourceIndex == 0) {
        setVoltageTriggerMode(subchannelIndex, triggerMode);
        return true;
    }

    if (resourceIndex == 1) {
        setCurrentTriggerMode(subchannelIndex, triggerMode);
        return true;
    }

    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }

    return false;
}

const char *GenericModule::getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getFunctionGeneratorResourceLabel(subchannelIndex, resourceIndex);
    }

    static const char *g_resourceTypeLabels[] = { "U", "I" };
    auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", channel->getLabelOrDefault(), g_resourceTypeLabels[resourceIndex]);
    return g_resourceLabel;
}

void GenericModule::getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
    if (!isPowerChannel(subchannelIndex)) {
        Module::getFunctionGeneratorAmplitudeInfo(subchannelIndex, resourceIndex, resourceType, min, max, stepValues);
        return;
    }

    auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (resourceIndex == 0) {
        min = getUMin(subchannelIndex);
        max = getUMax(subchannelIndex);
        if (stepValues) {
            channel->getVoltageStepValues(stepValues, false);
        }
    } else {
		min = getIMin(subchannelIndex);
		max = getIMax(subchannelIndex);
		if (stepValues) {
            channel->getCurrentStepValues(stepValues, false, true);
        }
    }
}

bool GenericModule::isMicroAmperAllowed(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::isMicroAmperAllowed(subchannelIndex);
    }

	return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isMicroAmperAllowed();
}

bool GenericModule::isAmperAllowed(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::isAmperAllowed(subchannelIndex);
    }

	return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isAmperAllowed();
}

////////////////////////////////////////////////////////////////////////////////
// Power channel operations dispatched from psu::channel_dispatcher.
// See comment on struct Module in index.h.
////////////////////////////////////////////////////////////////////////////////

using channel_dispatcher::getCouplingType;

bool GenericModule::outputEnable(int subchannelIndex, bool enable, int *err) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (enable) {
        bool callTriggerAbort;
        if (!channel_dispatcher::testOutputEnable(channel, enable, callTriggerAbort, err)) {
            return false;
        }
    }

    outputEnableOnNextSync(subchannelIndex, enable);
    channel_dispatcher::syncOutputEnable();
    return true;
}

bool GenericModule::isTrackingAllowed(int subchannelIndex, int couplingType, int *err) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!channel.isOk()) {
        if (err) {
            *err = SCPI_ERROR_HARDWARE_ERROR;
        }
        return false;
    }

    if (CH_NUM < 2) {
        if (err) {
            *err = SCPI_ERROR_HARDWARE_MISSING;
        }
        return false;
    }

    if (channel.powerChannelIndex < 2 && (couplingType == channel_dispatcher::COUPLING_TYPE_SERIES || couplingType == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (err) {
            *err = SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED;
        }
        return false;
    }

    return true;
}

float GenericModule::getValuePrecision(int subchannelIndex, Unit unit, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.flags.trackingEnabled) {
        return channel_dispatcher::getTrackingValuePrecision(unit, value);
    }
    return channel.getValuePrecision(unit, value);
}

float GenericModule::roundChannelValue(int subchannelIndex, Unit unit, float value) {
    return roundPrec(value, getValuePrecision(subchannelIndex, unit, value));
}

float GenericModule::getUSet(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).getUSet() + PowerChannel::get(1).getUSet();
    }
    return channel.getUSet();
}

float GenericModule::getUMon(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon + PowerChannel::get(1).u.mon;
    }
    return channel.u.mon;
}

float GenericModule::getUMonLast(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getUMonLast(subchannelIndex);
    }
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_last + PowerChannel::get(1).u.mon_last;
    }
    return channel.u.mon_last;
}

float GenericModule::getUMonDac(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_dac + PowerChannel::get(1).u.mon_dac;
    }
    return channel.u.mon_dac;
}

float GenericModule::getUMonDacLast(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_dac_last + PowerChannel::get(1).u.mon_dac_last;
    }
    return channel.u.mon_dac_last;
}

float GenericModule::getULimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).getVoltageLimit(), PowerChannel::get(1).getVoltageLimit());
    }
    return channel.getVoltageLimit();
}

float GenericModule::getUMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).getVoltageMaxLimit(), PowerChannel::get(1).getVoltageMaxLimit());
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MIN(PowerChannel::get(0).getVoltageMaxLimit(), PowerChannel::get(1).getVoltageMaxLimit());
    } else if (channel.flags.trackingEnabled) {
        float value = channel.getVoltageMaxLimit();
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.getVoltageMaxLimit());
                }
            }
        }
        return value;
    }
    return channel.getVoltageMaxLimit();
}

float GenericModule::getUMin(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getUMin(subchannelIndex);
    }
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MAX(PowerChannel::get(0).u.min, PowerChannel::get(1).u.min);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MAX(PowerChannel::get(0).u.min, PowerChannel::get(1).u.min);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.u.min;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MAX(value, trackingChannel.u.min);
                }
            }
        }
        return value;
    }
    return channel.u.min;
}

float GenericModule::getUDef(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.def + PowerChannel::get(1).u.def;
    }
    return channel.u.def;
}

float GenericModule::getUMax(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getUMax(subchannelIndex);
    }
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).u.max, PowerChannel::get(1).u.max);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MIN(PowerChannel::get(0).u.max, PowerChannel::get(1).u.max);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.u.max;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.u.max);
                }
            }
        }
        return value;
    }
    return channel.u.max;
}

float GenericModule::getUMaxOvpLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.flags.rprogEnabled) {
        return getUMax(subchannelIndex) + 0.05f;
    }
    return getUMax(subchannelIndex);
}

float GenericModule::getUMaxOvpLevel(int subchannelIndex) {
    return getUMax(subchannelIndex) + 0.05f;
}

float GenericModule::getUProtectionLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).prot_conf.u_level + PowerChannel::get(1).prot_conf.u_level + 0.01f;
    }
    return channel.prot_conf.u_level;
}

void GenericModule::setVoltageEx(int subchannelIndex, float voltage) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setVoltage(voltage / 2);
        PowerChannel::get(1).setVoltage(voltage / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setVoltage(voltage);
        PowerChannel::get(1).setVoltage(voltage);
    } else if (channel.flags.trackingEnabled) {
        voltage = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, voltage);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltage(voltage);
            }
        }
    } else {
        channel.setVoltage(voltage);
    }
}

void GenericModule::setVoltageStep(int subchannelIndex, float voltageStep) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.step = voltageStep;
        PowerChannel::get(1).u.step = voltageStep;
    } else if (channel.flags.trackingEnabled) {
        voltageStep = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, voltageStep);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.step = voltageStep;
            }
        }
    } else {
        channel.u.step = voltageStep;
    }
}

void GenericModule::setVoltageLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setVoltageLimit(limit / 2);
        PowerChannel::get(1).setVoltageLimit(limit / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setVoltageLimit(limit);
        PowerChannel::get(1).setVoltageLimit(limit);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltageLimit(limit);
            }
        }
    } else {
        channel.setVoltageLimit(limit);
    }
}

void GenericModule::setOvpParameters(int subchannelIndex, int state, int type, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOvpTripped(subchannelIndex)) {
        clearOvpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? level / 2 : level;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getVoltageResolution());

        PowerChannel::get(0).prot_conf.flags.u_state = state;
        if (PowerChannel::get(0).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(0).prot_conf.flags.u_type = type;
        }
        PowerChannel::get(0).prot_conf.u_level = coupledLevel;
        PowerChannel::get(0).prot_conf.u_delay = delay;

        PowerChannel::get(1).prot_conf.flags.u_state = state;
        if (PowerChannel::get(1).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(1).prot_conf.flags.u_type = type;
        }
        PowerChannel::get(1).prot_conf.u_level = coupledLevel;
        PowerChannel::get(1).prot_conf.u_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.u_state = state;
                if (trackingChannel.params.features & CH_FEATURE_HW_OVP) {
                    trackingChannel.prot_conf.flags.u_type = type;
                }
                trackingChannel.prot_conf.u_level = level;
                trackingChannel.prot_conf.u_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.u_state = state;
        if (channel.params.features & CH_FEATURE_HW_OVP) {
            channel.prot_conf.flags.u_type = type;
        }
        channel.prot_conf.u_level = roundPrec(level, channel.getVoltageResolution());
        channel.prot_conf.u_delay = delay;
    }
}

void GenericModule::setOvpState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.u_state = state;
        PowerChannel::get(1).prot_conf.flags.u_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.u_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.u_state = state;
    }
}

void GenericModule::setOvpType(int subchannelIndex, int type) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(0).prot_conf.flags.u_type = type;
        }
        if (PowerChannel::get(1).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(1).prot_conf.flags.u_type = type;
        }
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.params.features & CH_FEATURE_HW_OVP) {
                if (trackingChannel.flags.trackingEnabled) {
                    trackingChannel.prot_conf.flags.u_type = type;
                }
            }
        }
    } else {
        if (channel.params.features & CH_FEATURE_HW_OVP) {
            channel.prot_conf.flags.u_type = type;
        }
    }
}

void GenericModule::setOvpLevel(int subchannelIndex, float level) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? level / 2 : level;
        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getVoltageResolution());
        PowerChannel::get(0).prot_conf.u_level = coupledLevel;
        PowerChannel::get(1).prot_conf.u_level = coupledLevel;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.u_level = level;
            }
        }
    } else {
        channel.prot_conf.u_level = roundPrec(level, channel.getVoltageResolution());
    }
}

void GenericModule::setOvpDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.u_delay = delay;
        PowerChannel::get(1).prot_conf.u_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.u_delay = delay;
            }
        }
    } else {
        channel.prot_conf.u_delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

float GenericModule::getISet(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).getISet() + PowerChannel::get(1).getISet();
    }
    return channel.getISet();
}

float GenericModule::getIMon(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon + PowerChannel::get(1).i.mon;
    }
    return channel.i.mon;
}

float GenericModule::getIMonLast(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getIMonLast(subchannelIndex);
    }
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon_last + PowerChannel::get(1).i.mon_last;
    }
    return channel.i.mon_last;
}

float GenericModule::getIMonDac(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon_dac + PowerChannel::get(1).i.mon_dac;
    }
    return channel.i.mon_dac;
}

float GenericModule::getILimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).getCurrentLimit(), PowerChannel::get(1).getCurrentLimit());
    }
    return channel.getCurrentLimit();
}

float GenericModule::getIMaxLimit(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getIMaxLimit(subchannelIndex);
    }
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).getMaxCurrentLimit(), PowerChannel::get(1).getMaxCurrentLimit());
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MIN(PowerChannel::get(0).getMaxCurrentLimit(), PowerChannel::get(1).getMaxCurrentLimit());
    } else if (channel.flags.trackingEnabled) {
        float value = channel.getMaxCurrentLimit();
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.getMaxCurrentLimit());
                }
            }
        }
        return value;
    }
    return channel.getMaxCurrentLimit();
}

float GenericModule::getIMin(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getIMin(subchannelIndex);
    }
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MAX(PowerChannel::get(0).i.min, PowerChannel::get(1).i.min);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MAX(PowerChannel::get(0).i.min, PowerChannel::get(1).i.min);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.i.min;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MAX(value, trackingChannel.i.min);
                }
            }
        }
        return value;
    }
    return channel.i.min;
}

float GenericModule::getIDef(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.def + PowerChannel::get(1).i.def;
    }
    return channel.i.def;
}

float GenericModule::getIMax(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).i.max, PowerChannel::get(1).i.max);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MIN(PowerChannel::get(0).i.max, PowerChannel::get(1).i.max);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.i.max;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.i.max);
                }
            }
        }
        return value;
    }
    return channel.i.max;
}

void GenericModule::setCurrentEx(int subchannelIndex, float current) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setCurrent(current / 2);
        PowerChannel::get(1).setCurrent(current / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setCurrent(current);
        PowerChannel::get(1).setCurrent(current);
    } else if (channel.flags.trackingEnabled) {
        current = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, current);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrent(current);
            }
        }
    } else {
        channel.setCurrent(current);
    }
}

void GenericModule::setCurrentStep(int subchannelIndex, float currentStep) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.step = currentStep;
        PowerChannel::get(1).i.step = currentStep;
    } else if (channel.flags.trackingEnabled) {
        currentStep = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, currentStep);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.step = currentStep;
            }
        }
    } else {
        channel.i.step = currentStep;
    }
}

void GenericModule::setCurrentLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setCurrentLimit(limit / 2);
        PowerChannel::get(1).setCurrentLimit(limit / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setCurrentLimit(limit);
        PowerChannel::get(1).setCurrentLimit(limit);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrentLimit(limit);
            }
        }
    } else {
        channel.setCurrentLimit(limit);
    }
}

void GenericModule::setOcpParameters(int subchannelIndex, int state, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOcpTripped(subchannelIndex)) {
        clearOcpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.i_state = state;
        PowerChannel::get(0).prot_conf.i_delay = delay;

        PowerChannel::get(1).prot_conf.flags.i_state = state;
        PowerChannel::get(1).prot_conf.i_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.i_state = state;
                trackingChannel.prot_conf.i_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.i_state = state;
        channel.prot_conf.i_delay = delay;
    }
}

void GenericModule::setOcpState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.i_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.i_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.i_state = state;
    }
}

void GenericModule::setOcpDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.i_delay = delay;
        PowerChannel::get(1).prot_conf.i_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.i_delay = delay;
            }
        }
    } else {
        channel.prot_conf.i_delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

float GenericModule::getPowerLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MIN(PowerChannel::get(0).getPowerLimit(), PowerChannel::get(1).getPowerLimit());
    }
    return channel.getPowerLimit();
}

float GenericModule::getPowerMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MIN(PowerChannel::get(0).params.PTOT, PowerChannel::get(1).params.PTOT);
    }
    return channel.params.PTOT;
}

float GenericModule::getPowerDefaultLimit(int subchannelIndex) {
    return getPowerMaxLimit(subchannelIndex);
}

float GenericModule::getPowerProtectionLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).prot_conf.p_level + PowerChannel::get(1).prot_conf.p_level;
    }
    return channel.prot_conf.p_level;
}

void GenericModule::setPowerLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setPowerLimit(limit / 2);
        PowerChannel::get(1).setPowerLimit(limit / 2);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setPowerLimit(limit);
            }
        }
    } else {
        channel.setPowerLimit(limit);
    }

    if (getOppLevel(subchannelIndex) > getPowerLimit(subchannelIndex)) {
        setOppLevel(subchannelIndex, getPowerLimit(subchannelIndex));
    }
}

float GenericModule::getOppLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).prot_conf.p_level + PowerChannel::get(1).prot_conf.p_level;
    }
    return channel.prot_conf.p_level;
}

float GenericModule::getOppMinLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MAX(PowerChannel::get(0).params.OPP_MIN_LEVEL, PowerChannel::get(1).params.OPP_MIN_LEVEL);
    }
    return channel.params.OPP_MIN_LEVEL;
}

float GenericModule::getOppMaxLevel(int subchannelIndex) {
    return getPowerLimit(subchannelIndex);
}

float GenericModule::getOppDefaultLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).params.OPP_DEFAULT_LEVEL + PowerChannel::get(1).params.OPP_DEFAULT_LEVEL;
    }
    return channel.params.OPP_DEFAULT_LEVEL;
}

void GenericModule::setOppParameters(int subchannelIndex, int state, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOppTripped(subchannelIndex)) {
        clearOppProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = level / 2;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getPowerResolution());

        PowerChannel::get(0).prot_conf.flags.p_state = state;
        PowerChannel::get(0).prot_conf.p_level = coupledLevel;
        PowerChannel::get(0).prot_conf.p_delay = delay;

        PowerChannel::get(1).prot_conf.flags.p_state = state;
        PowerChannel::get(1).prot_conf.p_level = coupledLevel;
        PowerChannel::get(1).prot_conf.p_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.p_state = state;
                trackingChannel.prot_conf.p_level = level;
                trackingChannel.prot_conf.p_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.p_state = state;
        channel.prot_conf.p_level = roundPrec(level, channel.getPowerResolution());
        channel.prot_conf.p_delay = delay;
    }
}

void GenericModule::setOppState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.p_state = state;
        PowerChannel::get(1).prot_conf.flags.p_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.p_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.p_state = state;
    }
}

void GenericModule::setOppLevel(int subchannelIndex, float level) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = level / 2;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getPowerResolution());

        PowerChannel::get(0).prot_conf.p_level = coupledLevel;
        PowerChannel::get(1).prot_conf.p_level = coupledLevel;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.p_level = level;
            }
        }
    } else {
        channel.prot_conf.p_level = roundPrec(level, channel.getPowerResolution());
    }
}

void GenericModule::setOppDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.p_delay = delay;
        PowerChannel::get(1).prot_conf.p_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.p_delay = delay;
            }
        }
    } else {
        channel.prot_conf.p_delay = delay;
    }
}

void GenericModule::setVoltageRampDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.rampDuration = duration;
        PowerChannel::get(1).u.rampDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.rampDuration = duration;
            }
        }
    } else {
        channel.u.rampDuration = duration;
    }
}

void GenericModule::setCurrentRampDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.rampDuration = duration;
        PowerChannel::get(1).i.rampDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.rampDuration = duration;
            }
        }
    } else {
        channel.i.rampDuration = duration;
    }
}

void GenericModule::setOutputDelayDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).outputDelayDuration = duration;
        PowerChannel::get(1).outputDelayDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.outputDelayDuration = duration;
            }
        }
    } else {
        channel.outputDelayDuration = duration;
    }
}

void GenericModule::outputEnableOnNextSync(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).flags.doOutputEnableOnNextSync = 1;
        PowerChannel::get(0).flags.outputEnabledValueOnNextSync = enable;

        PowerChannel::get(1).flags.doOutputEnableOnNextSync = 1;
        PowerChannel::get(1).flags.outputEnabledValueOnNextSync = enable;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.flags.doOutputEnableOnNextSync = 1;
                trackingChannel.flags.outputEnabledValueOnNextSync = enable;
            }
        }
    } else {
        channel.flags.doOutputEnableOnNextSync = 1;
        channel.flags.outputEnabledValueOnNextSync = enable;
    }
}

void GenericModule::calibrationEnable(int subchannelIndex, bool enable) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->calibrationEnable(enable);
}

void GenericModule::remoteSensingEnable(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).remoteSensingEnable(enable);
        PowerChannel::get(1).remoteSensingEnable(enable);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.remoteSensingEnable(enable);
            }
        }
    } else {
        channel.remoteSensingEnable(enable);
    }
}

////////////////////////////////////////////////////////////////////////////////

bool GenericModule::isTripped(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isTripped()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isTripped();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isTripped()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isTripped()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isTripped()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }
}

bool GenericModule::isSignificantInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isSignificantInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isSignificantInputVoltageDetectedWhenChannellIsOff();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }    
}

bool GenericModule::isErrorInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isErrorInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isErrorInputVoltageDetectedWhenChannellIsOff();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }
}

void GenericModule::clearProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearProtection();
        PowerChannel::get(1).clearProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearProtection();
            }
        }
    } else {
        channel.clearProtection();
    }
}

void GenericModule::clearOvpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOvpProtection();
        PowerChannel::get(1).clearOvpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOvpProtection();
            }
        }
    } else {
        channel.clearOvpProtection();
    }
}

void GenericModule::clearOcpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOcpProtection();
        PowerChannel::get(1).clearOcpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOcpProtection();
            }
        }
    } else {
        channel.clearOcpProtection();
    }
}

void GenericModule::clearOppProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOppProtection();
        PowerChannel::get(1).clearOppProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOppProtection();
            }
        }
    } else {
        channel.clearOppProtection();
    }
}

void GenericModule::clearOtpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOtpProtection();
        PowerChannel::get(1).clearOtpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOtpProtection();
            }
        }
    } else {
        channel.clearOtpProtection();
    }
}

void GenericModule::disableProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).disableProtection();
        PowerChannel::get(1).disableProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.disableProtection();
            }
        }
    } else {
        channel.disableProtection();
    }
}

bool GenericModule::isOvpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).ovp.flags.tripped || PowerChannel::get(1).ovp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.ovp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.ovp.flags.tripped;
    }
}

bool GenericModule::isOcpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).ocp.flags.tripped || PowerChannel::get(1).ocp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.ocp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.ocp.flags.tripped;
    }
}

bool GenericModule::isOppTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).opp.flags.tripped || PowerChannel::get(1).opp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.opp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.opp.flags.tripped;
    }
}

bool GenericModule::isOtpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return temperature::sensors[temp_sensor::CH1].isTripped() || temperature::sensors[temp_sensor::CH2].isTripped();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && temperature::sensors[temp_sensor::CH1 + i].isTripped()) {
                return true;
            }
        }
        return false;
    } else {
        return temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].isTripped();
    }
}

void GenericModule::setOtpParameters(int subchannelIndex, int state, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOtpTripped(subchannelIndex)) {
        clearOtpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);
    level = roundPrec(level, 1);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        temperature::sensors[temp_sensor::CH1].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH1].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH1].prot_conf.delay = delay;

        temperature::sensors[temp_sensor::CH2].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH2].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH2].prot_conf.delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.state = state ? true : false;
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.level = level;
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.delay = delay;
            }
        }
    } else {
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

void GenericModule::setDisplayViewSettings(int subchannelIndex, void *displayValuesArg, float ytViewRate) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    DisplayValue *displayValues = (DisplayValue *)displayValuesArg;

    bool resetHistory = false;

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).displayValues[0] = displayValues[0];
        PowerChannel::get(0).displayValues[1] = displayValues[1];
        if (PowerChannel::get(0).ytViewRate != ytViewRate) {
            PowerChannel::get(0).ytViewRate = ytViewRate;
            resetHistory = true;
        }

        PowerChannel::get(1).displayValues[0] = displayValues[0];
        PowerChannel::get(1).displayValues[1] = displayValues[1];
        if (PowerChannel::get(1).ytViewRate != ytViewRate) {
            PowerChannel::get(1).ytViewRate = ytViewRate;
            resetHistory = true;
        }
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.displayValues[1] = displayValues[0];
                trackingChannel.displayValues[1] = displayValues[1];
                if (trackingChannel.ytViewRate != ytViewRate) {
                    trackingChannel.ytViewRate = ytViewRate;
                    resetHistory = true;
                }
            }
        }
    } else {
        channel.displayValues[0] = displayValues[0];
        channel.displayValues[1] = displayValues[1];
        if (channel.ytViewRate != ytViewRate) {
            channel.ytViewRate = ytViewRate;
            resetHistory = true;
        }
    }

    if (resetHistory) {
        if (!isPsuThread()) {
            sendMessageToPsu(PSU_MESSAGE_RESET_CHANNELS_HISTORY);
        } else {
            PowerChannel::resetHistoryForAllChannels();
        }
    }
}

TriggerMode GenericModule::getVoltageTriggerMode(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getVoltageTriggerMode();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getVoltageTriggerMode();
            }
        }
    }

    return channel.getVoltageTriggerMode();
}

void GenericModule::setVoltageTriggerMode(int subchannelIndex, TriggerMode mode) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setVoltageTriggerMode(mode);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltageTriggerMode(mode);
            }
        }
    } else {
        channel.setVoltageTriggerMode(mode);
    }
}

TriggerMode GenericModule::getCurrentTriggerMode(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getCurrentTriggerMode();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getCurrentTriggerMode();
            }
        }
    }
    return channel.getCurrentTriggerMode();
}

void GenericModule::setCurrentTriggerMode(int subchannelIndex, TriggerMode mode) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setCurrentTriggerMode(mode);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrentTriggerMode(mode);
            }
        }
    } else {
        channel.setCurrentTriggerMode(mode);
    }
}

bool GenericModule::getTriggerOutputState(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getTriggerOutputState();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getTriggerOutputState();
            }
        }
    }
    return channel.getTriggerOutputState();
}

void GenericModule::setTriggerOutputState(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setTriggerOutputState(enable);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setTriggerOutputState(enable);
            }
        }
    } else {
        channel.setTriggerOutputState(enable);
    }
}

int GenericModule::getTriggerOnListStop(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getTriggerOnListStop();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getTriggerOnListStop();
            }
        }
    }
    return channel.getTriggerOnListStop();
}

void GenericModule::setTriggerOnListStop(int subchannelIndex, int valueArg) {
    TriggerOnListStop value = (TriggerOnListStop)valueArg;
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setTriggerOnListStop(value);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setTriggerOnListStop(value);
            }
        }
    } else {
        channel.setTriggerOnListStop(value);
    }
}

float GenericModule::getTriggerVoltage(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).u.triggerLevel;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.u.triggerLevel;
            }
        }
    }
    return channel.u.triggerLevel;
}

void GenericModule::setTriggerVoltage(int subchannelIndex, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    value = roundChannelValue(subchannelIndex, UNIT_VOLT, value);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.triggerLevel = value;
    } else if (channel.flags.trackingEnabled) {
        value = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, value);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.triggerLevel = value;
            }
        }
    } else {
        channel.u.triggerLevel = value;
    }
}

float GenericModule::getTriggerCurrent(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).i.triggerLevel;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.i.triggerLevel;
            }
        }
    }
    return channel.i.triggerLevel;
}

void GenericModule::setTriggerCurrent(int subchannelIndex, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    value = roundChannelValue(subchannelIndex, UNIT_AMPER, value);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.triggerLevel = value;
    } else if (channel.flags.trackingEnabled) {
        value = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, value);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.triggerLevel = value;
            }
        }
    } else {
        channel.i.triggerLevel = value;
    }
}

void GenericModule::setDwellList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setDwellList(PowerChannel::get(0), list, listLength);
        list::setDwellList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setDwellList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setDwellList(channel, list, listLength);
    }
}

void GenericModule::setVoltageList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setVoltageList(PowerChannel::get(0), list, listLength);
        list::setVoltageList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setVoltageList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setVoltageList(channel, list, listLength);
    }
}

void GenericModule::setCurrentList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setCurrentList(PowerChannel::get(0), list, listLength);
        list::setCurrentList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setCurrentList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setCurrentList(channel, list, listLength);
    }
}

void GenericModule::setListCount(int subchannelIndex, uint16_t value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setListCount(PowerChannel::get(0), value);
        list::setListCount(PowerChannel::get(1), value);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setListCount(trackingChannel, value);
            }
        }
    } else {
        list::setListCount(channel, value);
    }
}

void GenericModule::setCurrentRangeSelectionMode(int subchannelIndex, int modeArg) {
    CurrentRangeSelectionMode mode = (CurrentRangeSelectionMode)modeArg;
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setCurrentRangeSelectionMode(mode);
        PowerChannel::get(1).setCurrentRangeSelectionMode(mode);
    } else {
        channel.setCurrentRangeSelectionMode(mode);
    }
}

void GenericModule::enableAutoSelectCurrentRange(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).enableAutoSelectCurrentRange(enable);
        PowerChannel::get(1).enableAutoSelectCurrentRange(enable);
    } else {
        channel.enableAutoSelectCurrentRange(enable);
    }
}

int GenericModule::getPowerChannelIndex(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->powerChannelIndex;
}

const void *GenericModule::getChannelParams(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->params;
}

float GenericModule::getUMonAdc(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.mon_adc;
}

float GenericModule::getIMonAdc(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.mon_adc;
}

bool GenericModule::isOutputEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isOutputEnabled();
}

void GenericModule::remoteProgrammingEnable(int subchannelIndex, bool enable) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->remoteProgrammingEnable(enable);
}

bool GenericModule::isRemoteProgrammingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isRemoteProgrammingEnabled();
}

bool GenericModule::isRemoteSensingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isRemoteSensingEnabled();
}

bool GenericModule::isCalibrationEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCalibrationEnabled();
}

bool GenericModule::isCalibrationExists(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCalibrationExists();
}

bool GenericModule::isVoltageCalibrationExists(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isVoltageCalibrationExists();
}

bool GenericModule::isCurrentCalibrationExists(int subchannelIndex, uint8_t currentRange) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCurrentCalibrationExists(currentRange);
}

bool GenericModule::isTrackingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->flags.trackingEnabled;
}

bool GenericModule::isTestFailed(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isTestFailed();
}

bool GenericModule::isChannelOk(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isOk();
}

bool GenericModule::isChannelTripped(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isTripped();
}

bool GenericModule::isPowerOk(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->flags.powerOk;
}

bool GenericModule::hasSupportForCurrentDualRange(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->hasSupportForCurrentDualRange();
}

bool GenericModule::isAutoSelectCurrentRangeEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isAutoSelectCurrentRangeEnabled();
}

int GenericModule::getCurrentRangeSelectionMode(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getCurrentRangeSelectionMode();
}

uint8_t GenericModule::getCurrentCurrentRange(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->flags.currentCurrentRange;
}

float GenericModule::getDualRangeMax(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getDualRangeMax();
}

void GenericModule::setCurrentRange(int subchannelIndex, uint8_t currentRange) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->setCurrentRange(currentRange);
}

bool GenericModule::isVoltageWithinRange(int subchannelIndex, float u) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isVoltageWithinRange(u);
}

bool GenericModule::isVoltageLimitExceeded(int subchannelIndex, float u) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isVoltageLimitExceeded(u);
}

bool GenericModule::isCurrentWithinRange(int subchannelIndex, float i) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCurrentWithinRange(i);
}

bool GenericModule::isCurrentLimitExceeded(int subchannelIndex, float i) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCurrentLimitExceeded(i);
}

bool GenericModule::isPowerLimitExceeded(int subchannelIndex, float u, float i, int *err) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isPowerLimitExceeded(u, i, err);
}

bool GenericModule::isMaxCurrentLimited(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isMaxCurrentLimited();
}

int GenericModule::getMaxCurrentLimitCause(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getMaxCurrentLimitCause();
}

const void *GenericModule::getUValue(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u;
}

const void *GenericModule::getIValue(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i;
}

float GenericModule::getCurrentLimit(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getCurrentLimit();
}

float GenericModule::getVoltageStep(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.step;
}

float GenericModule::getCurrentStep(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.step;
}

void GenericModule::setVoltageStepRaw(int subchannelIndex, float step) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.step = step;
}

void GenericModule::setCurrentStepRaw(int subchannelIndex, float step) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.step = step;
}

float GenericModule::getVoltageRampDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.rampDuration;
}

float GenericModule::getCurrentRampDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.rampDuration;
}

float GenericModule::getOutputDelayDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->outputDelayDuration;
}

int GenericModule::getMode(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getMode();
}

const char *GenericModule::getModeStr(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getModeStr();
}

int GenericModule::getOvpState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.u_state;
}

int GenericModule::getOvpType(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.u_type;
}

float GenericModule::getOvpDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.u_delay;
}

int GenericModule::getOcpState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.i_state;
}

float GenericModule::getOcpDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.i_delay;
}

int GenericModule::getOppState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.p_state;
}

float GenericModule::getOppDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.p_delay;
}

void GenericModule::getDisplayValues(int subchannelIndex, void *outDisplayValues) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    DisplayValue *out = (DisplayValue *)outDisplayValues;
    out[0] = channel->displayValues[0];
    out[1] = channel->displayValues[1];
}

float GenericModule::getDisplayValueRange(int subchannelIndex, int displayValueIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->displayValues[displayValueIndex].getRange(channel);
}

float GenericModule::getDisplayValueMaxRange(int subchannelIndex, int displayValueIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->displayValues[displayValueIndex].getMaxRange(channel);
}

float GenericModule::getYtViewRate(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->ytViewRate;
}

void GenericModule::getPowerStepValues(int subchannelIndex, StepValues *stepValues) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getPowerStepValues(stepValues);
}

void GenericModule::setPowerEncoderMode(int subchannelIndex, EncoderMode encoderMode) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->setPowerEncoderMode(encoderMode);
}

uint32_t GenericModule::getCurrentHistoryValuePosition(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getCurrentHistoryValuePosition();
}

void GenericModule::setChannelOperBits(int subchannelIndex, int bitMask, bool on) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->setOperBits(bitMask, on);
}

#ifdef EEZ_PLATFORM_SIMULATOR
void GenericModule::setLoadEnabled(int subchannelIndex, bool state) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.setLoadEnabled(state);
}

void GenericModule::setLoad(int subchannelIndex, float load) {
    load = roundPrec(load, 0.001f);
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.setLoad(load);
}

bool GenericModule::getLoadEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.getLoadEnabled();
}

float GenericModule::getLoad(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.getLoad();
}

float GenericModule::getVoltProgExt(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.getVoltProgExt();
}

void GenericModule::setVoltProgExt(int subchannelIndex, float value) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.setVoltProgExt(value);
}
#endif

void GenericModule::dumpDebugVariables(int subchannelIndex, void *context) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->dumpDebugVariables((scpi_t *)context);
}

////////////////////////////////////////////////////////////////////////////////

Module *createModule(uint16_t moduleType) {
    GenericModule *module = new GenericModule();
    module->moduleType = moduleType;
    return module;
}

////////////////////////////////////////////////////////////////////////////////

// DIB SYNC line is shared by all DIB modules.
// It is set while channels outputs are enabled/disabled, see
// PowerChannel::executeOutputEnable.

#if defined(EEZ_PLATFORM_CM5_RASPI)

#define DIB_SYNC_GPIO_CHIP "/dev/gpiochip0"
#define DIB_SYNC_GPIO_OFFSET 27U

static int g_dibSyncFd = -1;
static bool g_dibSyncErrorReported = false;

static void reportDibSyncError(const char *operation) {
    // report only the first of consecutive errors
    if (!g_dibSyncErrorReported) {
        fprintf(stderr, "DIB SYNC: %s %s:%u failed: %s\n", operation, DIB_SYNC_GPIO_CHIP, DIB_SYNC_GPIO_OFFSET, strerror(errno));
        g_dibSyncErrorReported = true;
    }
}

// Requests DIB SYNC line as output, initially low.
static bool openDibSync() {
    if (g_dibSyncFd >= 0) {
        return true;
    }

    int chipFd = open(DIB_SYNC_GPIO_CHIP, O_RDONLY | O_CLOEXEC);
    if (chipFd < 0) {
        reportDibSyncError("open");
        return false;
    }

    struct gpio_v2_line_request request = {};
    request.offsets[0] = DIB_SYNC_GPIO_OFFSET;
    request.num_lines = 1;
    request.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    request.config.num_attrs = 1;
    request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
    request.config.attrs[0].attr.values = 0;
    request.config.attrs[0].mask = 1;
    snprintf(request.consumer, sizeof(request.consumer), "%s", "bb3-plus-dib-sync");

    if (ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
        reportDibSyncError("request");
        close(chipFd);
        return false;
    }
    close(chipFd);

    g_dibSyncFd = request.fd;
    return true;
}

static void writeDibSync(bool value) {
    if (!openDibSync()) {
        return;
    }

    printf("%d: sync %d\n", dibSyncCnt, (int)value);    

    struct gpio_v2_line_values values = {};
    values.mask = 1;
    values.bits = value ? 1 : 0;
    if (ioctl(g_dibSyncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0) {
        reportDibSyncError("write");
        // request the line again on the next write
        close(g_dibSyncFd);
        g_dibSyncFd = -1;
        return;
    }

    g_dibSyncErrorReported = false;
}

#endif

static GenericModule *getGenericModule(int slotIndex) {
    Module *module = g_slots[slotIndex];
    return module && module->moduleType >= MODULE_TYPE_GENERIC ? (GenericModule *)module : nullptr;
}

// DIB SYNC is done in steps from tick(), so the PSU thread doesn't wait for
// the modules: DIB_SYNC field is queued to the modules and, after all of them
// acknowledged it (or after DIB_SYNC_ACK_TIMEOUT_MS), SYNC pulse is set and
// cleared after DIB_SYNC_PULSE_MS.
enum DibSyncState {
    DIB_SYNC_IDLE,
    DIB_SYNC_WAIT_ACK,
    DIB_SYNC_PULSE
};

static DibSyncState g_dibSyncState = DIB_SYNC_IDLE;
static bool g_dibSyncSlots[NUM_SLOTS];
static uint32_t g_dibSyncStateTime;

static void setDibSyncPulse(bool value) {
#if defined(EEZ_PLATFORM_STM32)
    HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, value ? GPIO_PIN_SET : GPIO_PIN_RESET);
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    writeDibSync(value);
    if (!value) {
        printf("%d: -------------\n", dibSyncCnt);
    }
#else
    (void)value;
#endif
}

void sendDibSync(bool *sendDibSyncToSlots) {
    // SYNC pulse of the previous DIB SYNC must be done first
    while (g_dibSyncState != DIB_SYNC_IDLE) {
        for (int i = 0; i < NUM_SLOTS; i++) {
            GenericModule *module = getGenericModule(i);
            if (module && g_dibSyncSlots[i]) {
                module->comm.tick();
            }
        }
        tick();
#if !defined(EEZ_PLATFORM_STM32)
        std::this_thread::yield();
#endif
    }

    // Fields queued before SYNC pulse must be processed by the modules before
    // the pulse. Modules in sendDibSyncToSlots get DIB_SYNC after the queued
    // fields and must acknowledge it.
    uint32_t seq = (uint32_t)dibSyncCnt;
    for (int i = 0; i < NUM_SLOTS; i++) {
        GenericModule *module = getGenericModule(i);
        g_dibSyncSlots[i] = module && sendDibSyncToSlots[i];
        if (g_dibSyncSlots[i]) {
            module->comm.sendDibSyncField(seq);
        }
    }

    g_dibSyncState = DIB_SYNC_WAIT_ACK;
    g_dibSyncStateTime = millis();
}

void tick() {
    if (g_dibSyncState == DIB_SYNC_IDLE) {
        sendRequestedDibSync();
    }

    if (g_dibSyncState == DIB_SYNC_WAIT_ACK) {
        // modules in error will not acknowledge it
        bool allAcked = true;
        for (int i = 0; i < NUM_SLOTS; i++) {
            GenericModule *module = getGenericModule(i);
            if (module && g_dibSyncSlots[i] && !module->comm.slotInError && !module->comm.isDibSyncAckReceived()) {
                allAcked = false;
            }
        }

        if (!allAcked) {
            if (millis() - g_dibSyncStateTime < DIB_SYNC_ACK_TIMEOUT_MS) {
                return;
            }
            for (int i = 0; i < NUM_SLOTS; i++) {
                GenericModule *module = getGenericModule(i);
                if (module && g_dibSyncSlots[i] && !module->comm.slotInError && !module->comm.isDibSyncAckReceived()) {
                    printf("DIB%d: DIB_SYNC_ACK %u timeout\n", i + 1, (unsigned)dibSyncCnt);
                }
            }
        }

        setDibSyncPulse(true);
        g_dibSyncState = DIB_SYNC_PULSE;
        g_dibSyncStateTime = millis();
    } else if (g_dibSyncState == DIB_SYNC_PULSE) {
        // millis() has 1 ms resolution, > makes the pulse at least DIB_SYNC_PULSE_MS long
        if (millis() - g_dibSyncStateTime <= DIB_SYNC_PULSE_MS) {
            return;
        }

        setDibSyncPulse(false);
        dibSyncCnt++;
        g_dibSyncState = DIB_SYNC_IDLE;
    }
}

Value getDibField(uint32_t dibFieldId) {
    uint16_t slotIndex = dibFieldId >> 16;
    GenericModule *module = (GenericModule *)g_slots[slotIndex];
    uint16_t fieldIndex = dibFieldId & 0xFFFF;
    return module->getDibField(fieldIndex);
}

void setDibField(uint32_t dibFieldId, const Value &sourceValue) {
    uint16_t slotIndex = dibFieldId >> 16;
    GenericModule *module = (GenericModule *)g_slots[slotIndex];
    uint16_t fieldIndex = dibFieldId & 0xFFFF;
    module->setDibField(fieldIndex, sourceValue);
}

} // namespace dib_generic
} // namespace eez