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
#include <eez/flow/flow_defs_v3.h>

#include <bb3/assets.h>
#include <bb3/debug_log.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/trigger.h>
#include <bb3/function_generator.h>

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
#include "dib-funcgen-scpi.h"
#include "dib-scpi-client.h"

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
#include <chrono>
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
    const char *bridgeName;
#if defined(EEZ_PLATFORM_SIMULATOR)
    bridge = &g_dibBridgeLocal;
    bridgeName = "local";
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    if (slotIndex == 0) {
        bridge = &g_dibBridgeUSB;
        bridgeName = "USB";
    } else {
        bridge = &g_dibBridgeSPI;
        bridgeName = "SPI";
    }
#else
    bridge = &g_dibBridgeSPI;
    bridgeName = "SPI";
#endif
    void *bridgeContext = bridge->init(slotIndex, moduleType);
    comm.init(this, bridge, bridgeContext);
    if (bridgeContext) {
        assets = comm.readAssets();
    }

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        logBoot(bridgeName, bridgeContext != nullptr);
        if (assets && DebugLogEnabled(debug_log::LEVEL_DIB)) {
            logAssetsMetadata();
        }
    }

    if (assets) {
        Metadata *metadata = (Metadata *)(void *)assets->metadata;

        firmwareMajorVersion = (uint8_t)(metadata->firmwareVersion >> 8);
        firmwareMinorVersion = (uint8_t)(metadata->firmwareVersion & 0xFF);
        firmwareVersionAcquired = true;

        customFieldsSize = 0;
        for (uint32_t i = 0; i < metadata->customFields.count; i++) {
            customFieldsSize += metadata->customFields[i]->size;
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

            DibChannelType channelType = (DibChannelType)channelMetadata->type;
            if (
                channelType > DIB_CHANNEL_TYPE_TEMPERATURE &&
                channelType != DIB_CHANNEL_TYPE_USER
            ) {
                channelType = DIB_CHANNEL_TYPE_USER;
            }

            DibChannel *channel = new DibChannel(channelType, slotIndex, i);

            if (channelType == DIB_CHANNEL_TYPE_POWER && psu::CH_NUM < CH_MAX) {
                numPowerChannels++;
                addPowerChannel(channel);
            }

            channels[i] = channel;
        }

        for (uint32_t i = 0; i < numChannels; i++) {
            uint8_t typeIndex = 0;
            uint8_t typeCount = 0;
            for (uint32_t j = 0; j < numChannels; j++) {
                if (channels[j]->channelType == channels[i]->channelType) {
                    if (j < i) {
                        typeIndex++;
                    }
                    typeCount++;
                }
            }
            channels[i]->typeIndex = typeIndex;
            channels[i]->typeCount = typeCount;
        }
        numOtherChannels = (uint8_t)(numChannels - numPowerChannels);

        fieldStreams.init(this, metadata);

        assets->reserved = slotIndex;

        registerScpiCommands();

        initProfileVariables();

        eez::flow::start(assets);

        client.start(this);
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

DibChannel *GenericModule::findPowerChannel(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    return channel && channel->powerChannelIndex != -1 ? channel : nullptr;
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
    setTestResult(comm.slotInError ? TEST_FAILED : TEST_OK);
}

void GenericModule::tick() {
    if (comm.resyncRequested.exchange(false) && comm.slotInError) {
        // if communication fails again the slot is declared in error again
        comm.resync();
        inhibitSent = 0xFF;
        fieldStreams.resetSentState();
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

    // the status and the events the client thread received
    client.tick();
}

void GenericModule::onPowerDown() {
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

// *RST: the labels of the non-power channels are cleared, the module gets
// *RST and BB3+ reads its state again
void GenericModule::resetConfiguration() {
    Module::resetConfiguration();
    for (unsigned i = 0; i < numChannels; i++) {
        if (channels[i]->channelType != DIB_CHANNEL_TYPE_POWER) {
            memset(channels[i]->label, 0, sizeof(channels[i]->label));
            memset(channels[i]->pinLabels, 0, sizeof(channels[i]->pinLabels));
        }
    }
    client.run([this] {
        ScpiClient(slotIndex).command("*RST");
        client.refreshFuncgen();
    });
}

////////////////////////////////////////////////////////////////////////////////
// DIB SYNC requests, inhibit, all outputs off

static std::atomic<int> g_dibSyncGroupDepth{0};
static std::atomic<bool> g_inhibited{false};

void beginDibSyncGroup() {
    ++g_dibSyncGroupDepth;
}

void endDibSyncGroup(const bool *targetSlots) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        if (module && targetSlots[slotIndex]) {
            module->dibSyncRequestSeq++;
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
        slots[slotIndex] = false;
        if (module) {
            uint32_t seq = module->dibSyncRequestSeq;
            if (seq != module->dibSyncSentSeq) {
                module->dibSyncSentSeq = seq;
                slots[slotIndex] = true;
                any = true;
            }
        }
    }

    if (any) {
        sendDibSync(slots);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Profile (D7): label, color, the persistent custom fields and the persistent
// global variables of the module flows

static const int MAX_PROFILE_POWER_CHANNELS = 2;
// labels of the non-power channels and of the pins of the digital channels
static const int MAX_PROFILE_CHANNEL_LABELS = 16;
static const int MAX_PROFILE_PIN_LABELS = 2 * NUM_DIGITAL_PINS;

struct GenericModuleProfileLabels {
    char powerChannelLabels[MAX_PROFILE_POWER_CHANNELS][power_channels::CHANNEL_LABEL_MAX_LENGTH + 1];
    uint8_t powerChannelColors[MAX_PROFILE_POWER_CHANNELS];
    char channelLabels[MAX_PROFILE_CHANNEL_LABELS][CHANNEL_LABEL_MAX_LENGTH + 1];
    char pinLabels[MAX_PROFILE_PIN_LABELS][CHANNEL_LABEL_MAX_LENGTH + 1];
};

struct GenericModuleProfileParameters : public Module::ProfileParameters, public GenericModuleProfileLabels {
    uint8_t numFields;
    uint8_t numVariables;
    // slots taken by the fields
    uint16_t numFieldSlots;
    // numFields persistent custom fields (a field takes 1 or 2 slots, see
    // profileFieldSlots), then numVariables persistent global variables
    // (GenericModule::profileVariables), one slot each
    uint32_t fieldValues[(MAX_SLOT_PARAMETERS_SIZE - sizeof(Module::ProfileParameters) - sizeof(GenericModuleProfileLabels) - 8) / 4];
};

enum {
    PROFILE_VARIABLE_TYPE_INTEGER,
    PROFILE_VARIABLE_TYPE_FLOAT,
    // only the position field of struct:$ScrollbarState
    PROFILE_VARIABLE_TYPE_SCROLLBAR_POSITION
};

static const size_t PROFILE_PROPERTY_NAME_MAX_LENGTH = 100;

static bool isProfileField(DibCustomFieldsMetadata *customField) {
    return (customField->flags & DIB_FIELD_FLAG_PERSISTENT) && customField->size >= 1 && customField->size <= 2 * sizeof(uint32_t);
}

// slots (uint32_t) of GenericModuleProfileParameters::fieldValues a field takes
static int profileFieldSlots(DibCustomFieldsMetadata *customField) {
    return (customField->size + sizeof(uint32_t) - 1) / sizeof(uint32_t);
}

// Value of a field from its raw bytes (little endian, of the field type)
static Value rawToValue(uint16_t valueType, uint16_t unit, const uint8_t *raw) {
    switch (valueType) {
    case VALUE_TYPE_BOOLEAN: return Value((int)(raw[0] != 0), VALUE_TYPE_BOOLEAN);
    case VALUE_TYPE_INT8: { int8_t v; memcpy(&v, raw, sizeof(v)); return Value(v, VALUE_TYPE_INT8); }
    case VALUE_TYPE_UINT8: { uint8_t v; memcpy(&v, raw, sizeof(v)); return Value(v, VALUE_TYPE_UINT8); }
    case VALUE_TYPE_INT16: { int16_t v; memcpy(&v, raw, sizeof(v)); return Value(v, VALUE_TYPE_INT16); }
    case VALUE_TYPE_UINT16: { uint16_t v; memcpy(&v, raw, sizeof(v)); return Value(v, VALUE_TYPE_UINT16); }
    case VALUE_TYPE_INT32: { int32_t v; memcpy(&v, raw, sizeof(v)); return Value((int)v, VALUE_TYPE_INT32); }
    case VALUE_TYPE_UINT32: { uint32_t v; memcpy(&v, raw, sizeof(v)); return Value(v, VALUE_TYPE_UINT32); }
    case VALUE_TYPE_INT64: { int64_t v; memcpy(&v, raw, sizeof(v)); return Value(v, VALUE_TYPE_INT64); }
    case VALUE_TYPE_UINT64: { uint64_t v; memcpy(&v, raw, sizeof(v)); return Value(v, VALUE_TYPE_UINT64); }
    case VALUE_TYPE_FLOAT: { float v; memcpy(&v, raw, sizeof(v)); return Value(v, (Unit)unit); }
    case VALUE_TYPE_DOUBLE: { double v; memcpy(&v, raw, sizeof(v)); Value value(v, VALUE_TYPE_DOUBLE); value.unit = (uint8_t)unit; return value; }
    }
    return Value();
}

// Raw bytes of the field type from a value, false if the type is not supported
static bool valueToRaw(uint16_t valueType, const Value &value, uint8_t *raw) {
    switch (valueType) {
    case VALUE_TYPE_BOOLEAN: raw[0] = value.toBool() ? 1 : 0; return true;
    case VALUE_TYPE_INT8: { int8_t v = (int8_t)value.toInt32(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_UINT8: { uint8_t v = (uint8_t)value.toInt32(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_INT16: { int16_t v = (int16_t)value.toInt32(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_UINT16: { uint16_t v = (uint16_t)value.toInt32(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_INT32: { int32_t v = value.toInt32(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_UINT32: { uint32_t v = (uint32_t)value.toInt64(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_INT64: { int64_t v = value.toInt64(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_UINT64: { uint64_t v = (uint64_t)value.toInt64(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_FLOAT: { float v = value.toFloat(); memcpy(raw, &v, sizeof(v)); return true; }
    case VALUE_TYPE_DOUBLE: { double v = value.toDouble(); memcpy(raw, &v, sizeof(v)); return true; }
    }
    return false;
}

static bool isSupportedFieldType(uint16_t valueType) {
    return valueType == VALUE_TYPE_BOOLEAN || (valueType >= VALUE_TYPE_INT8 && valueType <= VALUE_TYPE_DOUBLE);
}

// the field value as a profile property (text), by its type
static bool writeFieldProperty(psu::profile::WriteContext &ctx, const char *name, uint16_t valueType, const uint8_t *raw) {
    Value value = rawToValue(valueType, UNIT_NONE, raw);
    switch (valueType) {
    case VALUE_TYPE_UINT32: return ctx.property(name, (unsigned int)value.getUInt32());
    case VALUE_TYPE_INT64: return ctx.property(name, value.getInt64());
    case VALUE_TYPE_UINT64: return ctx.property(name, value.getUInt64());
    case VALUE_TYPE_FLOAT: return ctx.property(name, value.getFloat());
    case VALUE_TYPE_DOUBLE: return ctx.property(name, value.getDouble());
    default: return ctx.property(name, (int)value.toInt32());
    }
}

// true if the property is the one being read (as ReadContext::property)
static bool readFieldProperty(psu::profile::ReadContext &ctx, const char *name, uint16_t valueType, uint8_t *raw) {
    switch (valueType) {
    case VALUE_TYPE_UINT32: { unsigned int v; if (!ctx.property(name, v)) return false; valueToRaw(valueType, Value((uint32_t)v, VALUE_TYPE_UINT32), raw); return true; }
    case VALUE_TYPE_INT64: { int64_t v; if (!ctx.property(name, v)) return false; valueToRaw(valueType, Value(v, VALUE_TYPE_INT64), raw); return true; }
    case VALUE_TYPE_UINT64: { uint64_t v; if (!ctx.property(name, v)) return false; valueToRaw(valueType, Value(v, VALUE_TYPE_UINT64), raw); return true; }
    case VALUE_TYPE_FLOAT: { float v; if (!ctx.property(name, v)) return false; valueToRaw(valueType, Value(v, VALUE_TYPE_FLOAT), raw); return true; }
    case VALUE_TYPE_DOUBLE: { double v; if (!ctx.property(name, v)) return false; valueToRaw(valueType, Value(v, VALUE_TYPE_DOUBLE), raw); return true; }
    default: { int v; if (!ctx.property(name, v)) return false; valueToRaw(valueType, Value(v, VALUE_TYPE_INT32), raw); return true; }
    }
}

static bool isScrollbarState(const Value &value) {
    if (!value.isArray()) {
        return false;
    }
    auto array = value.getArray();
    return array->arrayType == flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE &&
        array->arraySize == flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_NUM_FIELDS;
}

void GenericModule::initProfileVariables() {
    if (!assets->flowDefinition) {
        return;
    }

    auto &globalVariables = assets->flowDefinition->globalVariables;
    if (globalVariables.count == 0) {
        return;
    }

    profileVariables = (ProfileVariable *)alloc(globalVariables.count * sizeof(ProfileVariable), 0x6f2a91c3);
    if (!profileVariables) {
        return;
    }

    for (uint32_t i = 0; i < globalVariables.count; i++) {
        Value *value = globalVariables[i];
        if (!(value->options & VALUE_OPTIONS_PERSISTENT)) {
            continue;
        }

        uint8_t type;
        if (value->type == VALUE_TYPE_INT32) {
            type = PROFILE_VARIABLE_TYPE_INTEGER;
        } else if (value->type == VALUE_TYPE_FLOAT) {
            type = PROFILE_VARIABLE_TYPE_FLOAT;
        } else if (isScrollbarState(*value)) {
            type = PROFILE_VARIABLE_TYPE_SCROLLBAR_POSITION;
        } else {
            continue;
        }

        profileVariables[numProfileVariables].globalVariableIndex = (uint16_t)i;
        profileVariables[numProfileVariables].type = type;

        char name[PROFILE_PROPERTY_NAME_MAX_LENGTH];
        printf("Persistent variable: %s\n", getProfileVariableName(numProfileVariables, name, sizeof(name)));

        numProfileVariables++;
    }
}

// the variable name in the profile file, for the scrollbar state
// "<variable>.position"
const char *GenericModule::getProfileVariableName(int profileVariableIndex, char *name, size_t nameSize) {
    auto &profileVariable = profileVariables[profileVariableIndex];
    const char *variableName = profileVariable.globalVariableIndex < assets->variableNames.count ?
        assets->variableNames[profileVariable.globalVariableIndex] : nullptr;
    if (!variableName) {
        snprintf(name, nameSize, "variable%d", (int)profileVariable.globalVariableIndex + 1);
    } else if (profileVariable.type == PROFILE_VARIABLE_TYPE_SCROLLBAR_POSITION) {
        snprintf(name, nameSize, "%s.position", variableName);
    } else {
        snprintf(name, nameSize, "%s", variableName);
    }
    return name;
}

uint32_t GenericModule::getProfileVariableValue(int profileVariableIndex) {
    auto &profileVariable = profileVariables[profileVariableIndex];
    const Value &value = *assets->flowDefinition->globalVariables[profileVariable.globalVariableIndex];

    uint32_t raw = 0;
    if (profileVariable.type == PROFILE_VARIABLE_TYPE_FLOAT) {
        float floatValue = value.toFloat();
        memcpy(&raw, &floatValue, sizeof(raw));
    } else {
        int32_t intValue = 0;
        if (profileVariable.type == PROFILE_VARIABLE_TYPE_INTEGER) {
            intValue = value.toInt32();
        } else if (isScrollbarState(value)) {
            intValue = value.getArray()->values[flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION].getInt();
        }
        memcpy(&raw, &intValue, sizeof(raw));
    }
    return raw;
}

// Called from the PSU thread while the module flows run in the GUI thread: the
// values are plain integers and floats, the scrollbar position is changed in
// place (as DATA_OPERATION_YT_DATA_SET_POSITION does).
void GenericModule::setProfileVariableValue(int profileVariableIndex, uint32_t raw) {
    auto &profileVariable = profileVariables[profileVariableIndex];
    Value &value = *assets->flowDefinition->globalVariables[profileVariable.globalVariableIndex];

    if (profileVariable.type == PROFILE_VARIABLE_TYPE_FLOAT) {
        float floatValue;
        memcpy(&floatValue, &raw, sizeof(floatValue));
        value = Value(floatValue, VALUE_TYPE_FLOAT);
        return;
    }

    int32_t intValue;
    memcpy(&intValue, &raw, sizeof(intValue));

    if (profileVariable.type == PROFILE_VARIABLE_TYPE_INTEGER) {
        value = Value((int)intValue, VALUE_TYPE_INT32);
    } else if (isScrollbarState(value)) {
        auto array = value.getArray();
        int numItems = array->values[flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_NUM_ITEMS].getInt();
        int itemsPerPage = array->values[flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_ITEMS_PER_PAGE].getInt();
        if (intValue > numItems - itemsPerPage) {
            intValue = numItems - itemsPerPage;
        }
        if (intValue < 0) {
            intValue = 0;
        }
        array->values[flow::defs_v3::SYSTEM_STRUCTURE_SCROLLBAR_STATE_FIELD_POSITION] = Value((int)intValue, VALUE_TYPE_INT32);
    }
}

// Labels of the channels (by the profile index) in the profile: the non-power
// channels in order, the pins of the digital channels in order.
template <typename Callback>
static void forEachProfileLabel(DibChannel **channels, unsigned numChannels, Callback callback) {
    int channelLabelIndex = 0;
    int pinLabelIndex = 0;
    for (unsigned i = 0; i < numChannels; i++) {
        DibChannel *channel = channels[i];
        if (channel->channelType == DIB_CHANNEL_TYPE_POWER) {
            continue;
        }
        if (channelLabelIndex < MAX_PROFILE_CHANNEL_LABELS) {
            callback(channel->label, channelLabelIndex++, false);
        }
        if (channel->hasPins()) {
            for (int pin = 0; pin < NUM_DIGITAL_PINS && pinLabelIndex < MAX_PROFILE_PIN_LABELS; pin++) {
                callback(channel->pinLabels[pin], pinLabelIndex++, true);
            }
        }
    }
}

static_assert(sizeof(GenericModuleProfileParameters) <= MAX_SLOT_PARAMETERS_SIZE, "GenericModuleProfileParameters too large");

static const int MAX_PROFILE_FIELDS = sizeof(GenericModuleProfileParameters::fieldValues) / sizeof(uint32_t);

void GenericModule::resetProfileToDefaults(uint8_t *buffer) {
    Module::resetProfileToDefaults(buffer);
    auto parameters = (GenericModuleProfileParameters *)buffer;
    memset((GenericModuleProfileLabels *)parameters, 0, sizeof(GenericModuleProfileLabels));
    parameters->numFields = 0;
    parameters->numVariables = 0;
    parameters->numFieldSlots = 0;
}

void GenericModule::getProfileParameters(uint8_t *buffer) {
    Module::getProfileParameters(buffer);
    auto parameters = (GenericModuleProfileParameters *)buffer;
    parameters->numFields = 0;
    parameters->numVariables = 0;
    parameters->numFieldSlots = 0;

    memset((GenericModuleProfileLabels *)parameters, 0, sizeof(GenericModuleProfileLabels));
    forEachProfileLabel(channels, numChannels, [&](char *label, int index, bool isPin) {
        memcpy(isPin ? parameters->pinLabels[index] : parameters->channelLabels[index], label, CHANNEL_LABEL_MAX_LENGTH + 1);
    });
    int powerChannelIndex = 0;
    for (unsigned i = 0; i < numChannels && powerChannelIndex < MAX_PROFILE_POWER_CHANNELS; i++) {
        if (channels[i]->powerChannelIndex != -1) {
            DibChannel *powerChannel = channels[i];
            memcpy(parameters->powerChannelLabels[powerChannelIndex], powerChannel->powerLabel, sizeof(powerChannel->powerLabel));
            parameters->powerChannelColors[powerChannelIndex] = powerChannel->color;
            powerChannelIndex++;
        }
    }

    if (!assets || !customFields) {
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    {
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
            DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
            if (isProfileField(customField) && parameters->numFieldSlots + profileFieldSlots(customField) <= MAX_PROFILE_FIELDS) {
                uint32_t *slots = &parameters->fieldValues[parameters->numFieldSlots];
                memset(slots, 0, profileFieldSlots(customField) * sizeof(uint32_t));
                memcpy(slots, customFields + customField->offset, customField->size);
                parameters->numFieldSlots += profileFieldSlots(customField);
                parameters->numFields++;
            }
        }
    }

    for (unsigned i = 0; i < numProfileVariables && parameters->numFieldSlots + parameters->numVariables < MAX_PROFILE_FIELDS; i++) {
        parameters->fieldValues[parameters->numFieldSlots + parameters->numVariables++] = getProfileVariableValue(i);
    }
}

void GenericModule::setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions) {
    Module::setProfileParameters(buffer, mismatch, recallOptions);
    auto parameters = (GenericModuleProfileParameters *)buffer;

    if (mismatch || !assets || !customFields || !customFieldsDirty) {
        return;
    }

    int powerChannelIndex = 0;
    for (unsigned i = 0; i < numChannels && powerChannelIndex < MAX_PROFILE_POWER_CHANNELS; i++) {
        if (channels[i]->powerChannelIndex != -1) {
            DibChannel *powerChannel = channels[i];
            memcpy(powerChannel->powerLabel, parameters->powerChannelLabels[powerChannelIndex], sizeof(powerChannel->powerLabel));
            powerChannel->powerLabel[sizeof(powerChannel->powerLabel) - 1] = 0;
            powerChannel->color = parameters->powerChannelColors[powerChannelIndex];
            powerChannelIndex++;
        }
    }

    forEachProfileLabel(channels, numChannels, [&](char *label, int index, bool isPin) {
        memcpy(label, isPin ? parameters->pinLabels[index] : parameters->channelLabels[index], CHANNEL_LABEL_MAX_LENGTH + 1);
        label[CHANNEL_LABEL_MAX_LENGTH] = 0;
    });

    for (unsigned i = 0; i < parameters->numVariables && i < numProfileVariables && parameters->numFieldSlots + i < MAX_PROFILE_FIELDS; i++) {
        setProfileVariableValue(i, parameters->fieldValues[parameters->numFieldSlots + i]);
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    std::lock_guard<std::mutex> lock(customFieldsMutex);
    int profileFieldIndex = 0;
    int slot = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if (isProfileField(customField)) {
            memcpy(customFields + customField->offset, &parameters->fieldValues[slot], customField->size);
            customFieldsDirty[fieldIndex] = true;
            slot += profileFieldSlots(customField);
            profileFieldIndex++;
        }
    }

    if (recallOptions & psu::profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT) {
        // after the restored fields: the custom fields are put in the frames
        // before the SCPI request (queueFields), the module applies them
        // first
        for (unsigned i = 0; i < numChannels; i++) {
            if (channels[i]->powerChannelIndex != -1) {
                ChannelAddress channelAddress = channels[i]->channelAddress;
                client.post([channelAddress] {
                    ScpiClient(channelAddress).command("OUTP", { false });
                });
            }
        }
    }
}

bool GenericModule::writeProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer) {
    if (!Module::writeProfileProperties(ctx, buffer)) {
        return false;
    }

    auto parameters = (const GenericModuleProfileParameters *)buffer;

    for (int i = 0; i < MAX_PROFILE_POWER_CHANNELS; i++) {
        char name[32];
        snprintf(name, sizeof(name), "powerChannelLabel%d", i + 1);
        WRITE_PROPERTY(name, parameters->powerChannelLabels[i]);
        snprintf(name, sizeof(name), "powerChannelColor%d", i + 1);
        WRITE_PROPERTY(name, (unsigned int)parameters->powerChannelColors[i]);
    }

    for (int i = 0; i < MAX_PROFILE_CHANNEL_LABELS; i++) {
        if (parameters->channelLabels[i][0]) {
            char name[32];
            snprintf(name, sizeof(name), "channelLabel%d", i + 1);
            WRITE_PROPERTY(name, parameters->channelLabels[i]);
        }
    }

    for (int i = 0; i < MAX_PROFILE_PIN_LABELS; i++) {
        if (parameters->pinLabels[i][0]) {
            char name[32];
            snprintf(name, sizeof(name), "pinLabel%d", i + 1);
            WRITE_PROPERTY(name, parameters->pinLabels[i]);
        }
    }

    if (!assets) {
        return true;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    int profileFieldIndex = 0;
    int slot = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if (isProfileField(customField)) {
            if (!writeFieldProperty(ctx, (const char *)customField->name, customField->valueType, (const uint8_t *)&parameters->fieldValues[slot])) {
                return false;
            }
            slot += profileFieldSlots(customField);
            profileFieldIndex++;
        }
    }

    for (unsigned i = 0; i < parameters->numVariables && i < numProfileVariables && parameters->numFieldSlots + i < MAX_PROFILE_FIELDS; i++) {
        uint32_t raw = parameters->fieldValues[parameters->numFieldSlots + i];
        char name[PROFILE_PROPERTY_NAME_MAX_LENGTH];
        getProfileVariableName(i, name, sizeof(name));
        if (profileVariables[i].type == PROFILE_VARIABLE_TYPE_FLOAT) {
            float value;
            memcpy(&value, &raw, sizeof(value));
            WRITE_PROPERTY(name, value);
        } else {
            int value;
            memcpy(&value, &raw, sizeof(value));
            WRITE_PROPERTY(name, value);
        }
    }

    return true;
}

bool GenericModule::readProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer) {
    if (Module::readProfileProperties(ctx, buffer)) {
        return true;
    }

    auto parameters = (GenericModuleProfileParameters *)buffer;

    for (int i = 0; i < MAX_PROFILE_POWER_CHANNELS; i++) {
        char name[32];
        snprintf(name, sizeof(name), "powerChannelLabel%d", i + 1);
        if (ctx.property(name, parameters->powerChannelLabels[i], sizeof(parameters->powerChannelLabels[i]))) {
            return true;
        }
        snprintf(name, sizeof(name), "powerChannelColor%d", i + 1);
        if (ctx.property(name, parameters->powerChannelColors[i])) {
            return true;
        }
    }

    for (int i = 0; i < MAX_PROFILE_CHANNEL_LABELS; i++) {
        char name[32];
        snprintf(name, sizeof(name), "channelLabel%d", i + 1);
        if (ctx.property(name, parameters->channelLabels[i], sizeof(parameters->channelLabels[i]))) {
            return true;
        }
    }

    for (int i = 0; i < MAX_PROFILE_PIN_LABELS; i++) {
        char name[32];
        snprintf(name, sizeof(name), "pinLabel%d", i + 1);
        if (ctx.property(name, parameters->pinLabels[i], sizeof(parameters->pinLabels[i]))) {
            return true;
        }
    }

    if (!assets) {
        return false;
    }

    // The fields and the variables not in the file get the current value. All
    // the fields are added first, the variables are stored after them.
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    {
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        int profileFieldIndex = 0;
        int slot = 0;
        for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
            DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
            if (!isProfileField(customField)) {
                continue;
            }
            if (slot + profileFieldSlots(customField) > MAX_PROFILE_FIELDS) {
                break;
            }
            if (profileFieldIndex >= parameters->numFields) {
                uint32_t *slots = &parameters->fieldValues[slot];
                memset(slots, 0, profileFieldSlots(customField) * sizeof(uint32_t));
                memcpy(slots, customFields + customField->offset, customField->size);
                parameters->numFields = profileFieldIndex + 1;
                parameters->numFieldSlots = slot + profileFieldSlots(customField);
            }
            slot += profileFieldSlots(customField);
            profileFieldIndex++;
        }
    }

    for (unsigned i = parameters->numVariables; i < numProfileVariables && parameters->numFieldSlots + i < MAX_PROFILE_FIELDS; i++) {
        parameters->fieldValues[parameters->numFieldSlots + i] = getProfileVariableValue(i);
        parameters->numVariables = i + 1;
    }

    int profileFieldIndex = 0;
    int slot = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if (!isProfileField(customField)) {
            continue;
        }

        if (readFieldProperty(ctx, (const char *)customField->name, customField->valueType, (uint8_t *)&parameters->fieldValues[slot])) {
            return true;
        }

        slot += profileFieldSlots(customField);
        profileFieldIndex++;
    }

    for (unsigned i = 0; i < parameters->numVariables && i < numProfileVariables; i++) {
        char name[PROFILE_PROPERTY_NAME_MAX_LENGTH];
        getProfileVariableName(i, name, sizeof(name));
        uint32_t *raw = &parameters->fieldValues[parameters->numFieldSlots + i];
        if (profileVariables[i].type == PROFILE_VARIABLE_TYPE_FLOAT) {
            float value;
            if (ctx.property(name, value)) {
                memcpy(raw, &value, sizeof(value));
                return true;
            }
        } else {
            int value;
            if (ctx.property(name, value)) {
                memcpy(raw, &value, sizeof(value));
                return true;
            }
        }
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////
// Values of the non-power channels, for the data logging: the sampled field
// with the measurement of the channel, the range of the analog inputs from
// the module (DibChannel::rangeUpper)

int GenericModule::findMeasurementField(int subchannelIndex, uint8_t measurement) {
    if (!assets) {
        return -1;
    }
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if (
            (customField->flags & DIB_FIELD_FLAG_SAMPLED) &&
            customField->measurement == measurement &&
            customField->measurementChannel == subchannelIndex
        ) {
            return (int)fieldIndex;
        }
    }
    return -1;
}

Unit GenericModule::getAnalogInputUnit(int subchannelIndex) {
    int fieldIndex = findMeasurementField(subchannelIndex, BB3P_MEASUREMENT_ANALOG);
    if (fieldIndex == -1) {
        return UNIT_UNKNOWN;
    }
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    return metadata->customFields[fieldIndex]->unit == UNIT_AMPER ? UNIT_AMPER : UNIT_VOLT;
}

// the newest YT value of the field, false if none
static bool getNewestYtValue(GenericModule *module, int fieldIndex, float &value) {
    uint32_t position;
    float period;
    if (fieldIndex == -1 || !module->fieldStreams.getYtHistory(fieldIndex, 0xFFFFFFFF, &value, 1, position, period)) {
        return false;
    }
    return !isNaN(value);
}

bool GenericModule::getMeasuredVoltage(int subchannelIndex, float &value, int *err) {
    if (getAnalogInputUnit(subchannelIndex) != UNIT_VOLT || !getNewestYtValue(this, findMeasurementField(subchannelIndex, BB3P_MEASUREMENT_ANALOG), value)) {
        return Module::getMeasuredVoltage(subchannelIndex, value, err);
    }
    return true;
}

bool GenericModule::getMeasuredCurrent(int subchannelIndex, float &value, int *err) {
    if (getAnalogInputUnit(subchannelIndex) != UNIT_AMPER || !getNewestYtValue(this, findMeasurementField(subchannelIndex, BB3P_MEASUREMENT_ANALOG), value)) {
        return Module::getMeasuredCurrent(subchannelIndex, value, err);
    }
    return true;
}

// the range of the analog input, -full scale .. full scale
float GenericModule::getVoltageMinValue(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    return channel && getAnalogInputUnit(subchannelIndex) == UNIT_VOLT ? -channel->rangeUpper : Module::getVoltageMinValue(subchannelIndex);
}

float GenericModule::getVoltageMaxValue(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    return channel && getAnalogInputUnit(subchannelIndex) == UNIT_VOLT ? channel->rangeUpper : Module::getVoltageMaxValue(subchannelIndex);
}

float GenericModule::getCurrentMinValue(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    return channel && getAnalogInputUnit(subchannelIndex) == UNIT_AMPER ? -channel->rangeUpper : Module::getCurrentMinValue(subchannelIndex);
}

float GenericModule::getCurrentMaxValue(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    return channel && getAnalogInputUnit(subchannelIndex) == UNIT_AMPER ? channel->rangeUpper : Module::getCurrentMaxValue(subchannelIndex);
}

bool GenericModule::getDigitalInputData(int subchannelIndex, uint8_t &data, int *err) {
    int fieldIndex = findMeasurementField(subchannelIndex, BB3P_MEASUREMENT_DIGITAL);
    if (fieldIndex == -1) {
        return Module::getDigitalInputData(subchannelIndex, data, err);
    }
    data = (uint8_t)getDibField(fieldIndex).getInt();
    return true;
}

void GenericModule::queueFields() {
    uint8_t inhibited = g_inhibited ? 1 : 0;
    if (inhibited != inhibitSent) {
        inhibitSent = inhibited;
        comm.queueField(BB3P_FIELD_TAG_INHIBIT, nullptr, &inhibited, sizeof(inhibited));
    }

    if (allOutputsOffPending.exchange(false)) {
        comm.queueField(BB3P_FIELD_TAG_ALL_OUTPUTS_OFF, nullptr, nullptr, 0);
    }

    if (assets) {
        fieldStreams.queueFields(this);
    }

    // the custom fields before the SCPI request: the module applies the
    // fields set before a command (e.g. a profile recall, then OUTP OFF)
    // before the command
    queueCustomFields();

    scpiTransport.queueChunk(comm);
}

void GenericModule::queueCustomFields() {
    if (!assets || !customFields || !customFieldsDirty) {
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];

        // copy the value under the lock and queue it outside of it, because
        // queueField can call DibComm::tick which calls queueFields again
        uint8_t value[sizeof(uint64_t)];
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

    if (isSupportedFieldType(customField->valueType) && customField->size <= sizeof(uint64_t)) {
        uint8_t raw[sizeof(uint64_t)];
        {
            std::lock_guard<std::mutex> lock(customFieldsMutex);
            memcpy(raw, customFields + customField->offset, customField->size);
        }
        return rawToValue(customField->valueType, customField->unit, raw);
    }

    printf("GenericModule::getDibField: slot %d, field %d (%s), unsupported value type %d\n",
        (int)slotIndex, fieldIndex, (const char *)customField->name, (int)customField->valueType);
    return Value();
}

Value GenericModule::getDibFieldValue(DibCustomFieldsMetadata *customField, const uint8_t *raw) {
    return rawToValue(customField->valueType, customField->unit, raw);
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

    uint8_t raw[sizeof(uint64_t)];
    if (customField->size <= sizeof(raw) && valueToRaw(customField->valueType, sourceValue, raw)) {
        std::lock_guard<std::mutex> lock(customFieldsMutex);
        memcpy(customFields + customField->offset, raw, customField->size);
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

    if (isSupportedFieldType(customField->valueType)) {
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

////////////////////////////////////////////////////////////////////////////////
// Debug log

static const char *getString(const char *text) {
    return text ? text : "";
}

// LEVEL_BASIC: module boot result
void GenericModule::logBoot(const char *bridgeName, bool moduleAvailable) {
    debug_log::Record record(debug_log::LEVEL_BASIC, "dib");
    if (!assets) {
        record.severity("error");
    }
    record.slot(slotIndex);
    record.str("type", "boot");
    if (assets) {
        Metadata *metadata = (Metadata *)(void *)assets->metadata;
        record.str("msg", "Module booted");
        record.str("moduleName", getString(metadata->moduleName));
        record.str("moduleBrand", getString(metadata->moduleBrand));
        record.num("moduleType", metadata->moduleType);
        record.num("moduleRevision", metadata->moduleRevision);
        char firmwareVersion[16];
        snprintf(firmwareVersion, sizeof(firmwareVersion), "%d.%d", metadata->firmwareVersion >> 8, metadata->firmwareVersion & 0xFF);
        record.str("firmwareVersion", firmwareVersion);
        record.num("channels", metadata->channels.count);
    } else {
        record.str("msg", moduleAvailable ? "No assets received from the module" : "Module not available");
    }
    record.str("bridge", bridgeName);
    record.num("frameSize", comm.bridge->FRAME_SIZE);
    record.boolean("variableFrameSize", comm.bridge->VARIABLE_FRAME_SIZE);
    record.write();
}

void GenericModule::logMetadataLine(const char *format, ...) {
    debug_log::Record record(debug_log::LEVEL_DIB, "dib");
    record.slot(slotIndex);
    record.str("type", "metadata");
    va_list args;
    va_start(args, format);
    record.vmsg(format, args);
    va_end(args);
    record.write();
}

// LEVEL_DIB: assets metadata as text, a record per line
void GenericModule::logAssetsMetadata() {
    Metadata *metadata = (Metadata *)(void *)assets->metadata;

    logMetadataLine("Version: %04x", (int)metadata->version);
    logMetadataLine("Module type: %04x", (int)metadata->moduleType);
    logMetadataLine("Module revision: %04x", (int)metadata->moduleRevision);
    logMetadataLine("Firmware version: %04x", (int)metadata->firmwareVersion);
    logMetadataLine("Module name: %s", getString(metadata->moduleName));
    logMetadataLine("Module brand: %s", getString(metadata->moduleBrand));

    logMetadataLine("Channels: %d", (int)metadata->channels.count);
    for (uint32_t i = 0; i < metadata->channels.count; i++) {
        logChannelMetadata(metadata->channels[i], i);
    }

    logMetadataLine("Custom fields: %d", (int)metadata->customFields.count);
    for (uint32_t i = 0; i < metadata->customFields.count; i++) {
        DibCustomFieldsMetadata *customField = metadata->customFields[i];
        const char *direction =
            customField->direction == DIB_FIELD_DIRECTION_INPUT ? "INPUT" :
            customField->direction == DIB_FIELD_DIRECTION_OUTPUT ? "OUTPUT" :
            customField->direction == DIB_FIELD_DIRECTION_INPUT_OUTPUT ? "INPUT_OUTPUT" :
            "UNKNOWN";
        logMetadataLine("  %s: tag=%u, value_type=%d, direction=%s, flags=0x%x, offset=%u, size=%u, unit=%d, max_sample_rate=%g",
            getString(customField->name),
            (unsigned)(BB3P_CUSTOM_FIELD_TAG_START + i),
            (int)customField->valueType,
            direction,
            (unsigned)customField->flags,
            (unsigned)customField->offset,
            (unsigned)customField->size,
            (int)customField->unit,
            (double)customField->maxSampleRate);
    }

    logMetadataLine("SCPI max message size: %u", (unsigned)metadata->scpiMaxMessageSize);

    logMetadataLine("SCPI commands: %d", (int)metadata->scpiCommands.count);
    for (uint32_t i = 0; i < metadata->scpiCommands.count; i++) {
        ScpiCommandMetadata *command = metadata->scpiCommands[i];

        std::string params;
        for (uint32_t j = 0; j < command->params.count; j++) {
            ScpiParamMetadata *param = command->params[j];
            char text[96];
            snprintf(text, sizeof(text), "%s(types=0x%x, flags=0x%x, unit=%u, special=0x%x, enum=%d)",
                j > 0 ? ", " : "",
                (unsigned)param->wireTypeMask, (unsigned)param->flags, (unsigned)param->unit,
                (unsigned)param->specialMask, param->enumIndex == SCPI_ENUM_INDEX_NONE ? -1 : (int)param->enumIndex);
            params += text;
        }

        std::string response;
        for (uint32_t j = 0; j < command->response.count; j++) {
            ScpiResponseItemMetadata *item = command->response[j];
            char text[80];
            snprintf(text, sizeof(text), "%s(types=0x%x, flags=0x%x, unit=%u, enum=%d)",
                j > 0 ? ", " : "",
                (unsigned)item->wireTypeMask, (unsigned)item->flags, (unsigned)item->unit,
                item->enumIndex == SCPI_ENUM_INDEX_NONE ? -1 : (int)item->enumIndex);
            response += text;
        }

        logMetadataLine("  %u %s: flags=0x%x, timeout_ms=%u, addressing=%u/%u, params=[%s], response=[%s]",
            (unsigned)i,
            getString(command->pattern),
            (unsigned)command->flags,
            (unsigned)command->timeoutMs,
            (unsigned)command->addressing.kind,
            (unsigned)command->addressing.index,
            params.c_str(),
            response.c_str());
    }

    logMetadataLine("SCPI enums: %d", (int)metadata->scpiEnums.count);
    for (uint32_t i = 0; i < metadata->scpiEnums.count; i++) {
        ScpiEnumMetadata *scpiEnum = metadata->scpiEnums[i];
        std::string members;
        for (uint32_t j = 0; j < scpiEnum->members.count; j++) {
            ScpiEnumMemberMetadata *member = scpiEnum->members[j];
            char text[64];
            snprintf(text, sizeof(text), "%s%s=%d", j > 0 ? ", " : "", getString(member->name), (int)member->value);
            members += text;
        }
        logMetadataLine("  %u: %s", (unsigned)i, members.c_str());
    }

    logMetadataLine("Pages: %d", (int)metadata->pageNames.count);
    for (uint32_t i = 0; i < metadata->pageNames.count; i++) {
        logMetadataLine("  %u: %s", (unsigned)(i + 1), getString(metadata->pageNames[i]));
    }

    logMetadataLine("YT rate field: %s", getString(metadata->ytRateField));
}

void GenericModule::logChannelMetadata(DibChannelMetadata *channelMetadata, int subchannelIndex) {
    logMetadataLine("Channel @n%02d", subchannelIndex + 1);

    if (channelMetadata->type == DIB_CHANNEL_TYPE_POWER) {
        logMetadataLine("  Type: POWER");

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
        logFlags("FEATURES", powerChannelMetadata->FEATURES, FEATURE_FLAGS);

        logMetadataLine("  U_MIN: %f", powerChannelMetadata->U_MIN);
        logMetadataLine("  U_DEF: %f", powerChannelMetadata->U_DEF);
        logMetadataLine("  U_MAX: %f", powerChannelMetadata->U_MAX);
        
        logMetadataLine("  U_MIN_STEP: %f", powerChannelMetadata->U_MIN_STEP);
        logMetadataLine("  U_DEF_STEP: %f", powerChannelMetadata->U_DEF_STEP);
        logMetadataLine("  U_MAX_STEP: %f", powerChannelMetadata->U_MAX_STEP);

        logMetadataLine("  I_MIN: %f", powerChannelMetadata->I_MIN);
        logMetadataLine("  I_DEF: %f", powerChannelMetadata->I_DEF);
        logMetadataLine("  I_MAX: %f", powerChannelMetadata->I_MAX);
        
        logMetadataLine("  I_MON_MIN: %f", powerChannelMetadata->I_MON_MIN);

        logMetadataLine("  I_MIN_STEP: %f", powerChannelMetadata->I_MIN_STEP);
        logMetadataLine("  I_DEF_STEP: %f", powerChannelMetadata->I_DEF_STEP);
        logMetadataLine("  I_MAX_STEP: %f", powerChannelMetadata->I_MAX_STEP);

        logMetadataLine("  I_LOW_RANGE_MAX: %f", powerChannelMetadata->I_LOW_RANGE_MAX);

        logFloatList("U_CAL_POINTS", powerChannelMetadata->U_CAL_POINTS);
        logMetadataLine("  U_CAL_I_SET: %f", powerChannelMetadata->U_CAL_I_SET);

        logFloatList("I_CAL_POINTS", powerChannelMetadata->I_CAL_POINTS);
        logMetadataLine("  I_CAL_U_SET: %f", powerChannelMetadata->I_CAL_U_SET);

        logFloatList("I_LOW_RANGE_CAL_POINTS", powerChannelMetadata->I_LOW_RANGE_CAL_POINTS);
        logMetadataLine("  I_LOW_RANGE_CAL_U_SET: %f", powerChannelMetadata->I_LOW_RANGE_CAL_U_SET);

        static const Flag PROTECTION_FLAGS[] = {
            { OVP_DEFAULT_STATE, "OVP" },
            { OCP_DEFAULT_STATE, "OCP" },
            { OPP_DEFAULT_STATE, "OPP" },
            { 0, nullptr }
        };
        logFlags("PROTECTION_DEFAULT_STATE", powerChannelMetadata->PROTECTION_DEFAULT_STATE, PROTECTION_FLAGS);

        logMetadataLine("  OVP_MIN_DELAY: %f", powerChannelMetadata->OVP_MIN_DELAY);
        logMetadataLine("  OVP_DEFAULT_DELAY: %f", powerChannelMetadata->OVP_DEFAULT_DELAY);
        logMetadataLine("  OVP_MAX_DELAY: %f", powerChannelMetadata->OVP_MAX_DELAY);

        logMetadataLine("  OCP_MIN_DELAY: %f", powerChannelMetadata->OCP_MIN_DELAY);
        logMetadataLine("  OCP_DEFAULT_DELAY: %f", powerChannelMetadata->OCP_DEFAULT_DELAY);
        logMetadataLine("  OCP_MAX_DELAY: %f", powerChannelMetadata->OCP_MAX_DELAY);

        logMetadataLine("  OPP_MIN_DELAY: %f", powerChannelMetadata->OPP_MIN_DELAY);
        logMetadataLine("  OPP_DEFAULT_DELAY: %f", powerChannelMetadata->OPP_DEFAULT_DELAY);
        logMetadataLine("  OPP_MAX_DELAY: %f", powerChannelMetadata->OPP_MAX_DELAY);
        logMetadataLine("  OPP_MIN_LEVEL: %f", powerChannelMetadata->OPP_MIN_LEVEL);
        logMetadataLine("  OPP_DEFAULT_LEVEL: %f", powerChannelMetadata->OPP_DEFAULT_LEVEL);

        logMetadataLine("  PTOT: %f", powerChannelMetadata->PTOT);

        logMetadataLine("  U_RESOLUTION: %f", powerChannelMetadata->U_RESOLUTION);
        logMetadataLine("  U_RESOLUTION_DURING_CALIBRATION: %f", powerChannelMetadata->U_RESOLUTION_DURING_CALIBRATION);
        logMetadataLine("  I_RESOLUTION: %f", powerChannelMetadata->I_RESOLUTION);
        logMetadataLine("  I_RESOLUTION_DURING_CALIBRATION: %f", powerChannelMetadata->I_RESOLUTION_DURING_CALIBRATION);
        logMetadataLine("  I_LOW_RESOLUTION: %f", powerChannelMetadata->I_LOW_RESOLUTION);
        logMetadataLine("  I_LOW_RESOLUTION_DURING_CALIBRATION: %f", powerChannelMetadata->I_LOW_RESOLUTION_DURING_CALIBRATION);
        logMetadataLine("  P_RESOLUTION: %f", powerChannelMetadata->P_RESOLUTION);

        logMetadataLine("  VOLTAGE_GND_OFFSET: %f", powerChannelMetadata->VOLTAGE_GND_OFFSET);
        logMetadataLine("  CURRENT_GND_OFFSET: %f", powerChannelMetadata->CURRENT_GND_OFFSET);

        logMetadataLine("  CALIBRATION_DATA_TOLERANCE_PERCENT: %f", powerChannelMetadata->CALIBRATION_DATA_TOLERANCE_PERCENT);
        logMetadataLine("  CALIBRATION_MID_TOLERANCE_PERCENT: %f", powerChannelMetadata->CALIBRATION_MID_TOLERANCE_PERCENT);

        logMetadataLine("  MON_REFRESH_RATE_MS: %u", (unsigned int)powerChannelMetadata->MON_REFRESH_RATE_MS);

        logMetadataLine("  U_RAMP_DURATION_MIN_VALUE: %f", powerChannelMetadata->U_RAMP_DURATION_MIN_VALUE);

        logMetadataLine("  OCP_TRIP_LEVEL_PERCENT: %f", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT);
        logMetadataLine("  OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE: %f", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE);
        logMetadataLine("  OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE: %f", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE);
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
        logMetadataLine("  Type: DIGITAL_INPUT");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT) {
        logMetadataLine("  Type: DIGITAL_OUTPUT");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_INPUT) {
        logMetadataLine("  Type: ANALOG_INPUT");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_OUTPUT) {
        logMetadataLine("  Type: ANALOG_OUTPUT");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_PWM_SOURCE) {
        logMetadataLine("  Type: PWM_SOURCE");

        PWMSourceChannelMetadata *pwmSourceChannelMetadata = (PWMSourceChannelMetadata *)channelMetadata;

        logMetadataLine("  MIN_FREQUENCY: %f", pwmSourceChannelMetadata->MIN_FREQUENCY);
        logMetadataLine("  MAX_FREQUENCY: %f", pwmSourceChannelMetadata->MAX_FREQUENCY);
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_RELAY) {
        logMetadataLine("  Type: RELAY");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ROUTE) {
        logMetadataLine("  Type: ROUTE");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_TEMPERATURE) {
        logMetadataLine("  Type: TEMPERATURE");
    } else if (channelMetadata->type == DIB_CHANNEL_TYPE_USER) {
        logMetadataLine("  Type: USER");
    } else {
        logMetadataLine("  Type: UNKNOWN");
    }
}

void GenericModule::logFlags(const char *name, uint32_t value, const Flag *flags) {
    std::string text;
    for (const Flag *flag = flags; flag->name; flag++) {
        if (value & flag->mask) {
            if (!text.empty()) {
                text += " | ";
            }
            text += flag->name;
        }
    }
    logMetadataLine("  %s: %s", name, text.c_str());
}

void GenericModule::logFloatList(const char *name, const ListOfFundamentalType<float> &list) {
    std::string text;
    for (uint32_t i = 0; i < list.count; i++) {
        char value[32];
        snprintf(value, sizeof(value), i > 0 ? ", %f" : "%f", list[i]);
        text += value;
    }
    logMetadataLine("  %s: %s", name, text.c_str());
}

////////////////////////////////////////////////////////////////////////////////
// Channel labels and colors

size_t GenericModule::getChannelLabelMaxLength(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channel) {
        return Module::getChannelLabelMaxLength(subchannelIndex);
    }
    if (channel->powerChannelIndex != -1) {
        return power_channels::CHANNEL_LABEL_MAX_LENGTH;
    }
    return CHANNEL_LABEL_MAX_LENGTH;
}

const char *GenericModule::getChannelLabel(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channel) {
        return Module::getChannelLabel(subchannelIndex);
    }
    if (channel->powerChannelIndex != -1) {
        return channel->powerLabel;
    }
    return channel->label;
}

const char *GenericModule::getDefaultChannelLabel(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channel) {
        return Module::getDefaultChannelLabel(subchannelIndex);
    }
    if (channel->powerChannelIndex != -1) {
        return power_channels::getDefaultLabel(channel->powerChannelIndex);
    }
    return channel->getDefaultLabel();
}

eez_err_t GenericModule::getChannelLabel(int subchannelIndex, const char *&label) {
    if (!findChannel(subchannelIndex)) {
        return Module::getChannelLabel(subchannelIndex, label);
    }
    label = getChannelLabel(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t GenericModule::setChannelLabel(int subchannelIndex, const char *label, int length) {
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channel) {
        return Module::setChannelLabel(subchannelIndex, label, length);
    }
    if (channel->powerChannelIndex != -1) {
        power_channels::setLabel(channel->powerChannelIndex, label, length);
        return SCPI_RES_OK;
    }
    if (length == -1) {
        length = (int)strlen(label);
    }
    if (length > (int)CHANNEL_LABEL_MAX_LENGTH) {
        length = CHANNEL_LABEL_MAX_LENGTH;
    }
    memcpy(channel->label, label, length);
    channel->label[length] = 0;
    return SCPI_RES_OK;
}

// pins of the digital channels (1 .. NUM_DIGITAL_PINS)
static DibChannel *findPinChannel(GenericModule *module, int subchannelIndex, int pin) {
    DibChannel *channel = module->findChannel(subchannelIndex);
    if (!channel || !channel->hasPins() || pin < 1 || pin > NUM_DIGITAL_PINS) {
        return nullptr;
    }
    return channel;
}

size_t GenericModule::getChannelPinLabelMaxLength(int subchannelIndex, int pin) {
    if (!findPinChannel(this, subchannelIndex, pin)) {
        return Module::getChannelPinLabelMaxLength(subchannelIndex, pin);
    }
    return CHANNEL_LABEL_MAX_LENGTH;
}

const char *GenericModule::getDefaultChannelPinLabel(int subchannelIndex, int pin) {
    DibChannel *channel = findPinChannel(this, subchannelIndex, pin);
    if (!channel) {
        return Module::getDefaultChannelPinLabel(subchannelIndex, pin);
    }
    return channel->getDefaultPinLabel(pin);
}

eez_err_t GenericModule::getChannelPinLabel(int subchannelIndex, int pin, const char *&label) {
    DibChannel *channel = findPinChannel(this, subchannelIndex, pin);
    if (!channel) {
        return Module::getChannelPinLabel(subchannelIndex, pin, label);
    }
    label = channel->pinLabels[pin - 1];
    return SCPI_RES_OK;
}

eez_err_t GenericModule::setChannelPinLabel(int subchannelIndex, int pin, const char *label, int length) {
    DibChannel *channel = findPinChannel(this, subchannelIndex, pin);
    if (!channel) {
        return Module::setChannelPinLabel(subchannelIndex, pin, label, length);
    }
    if (length == -1) {
        length = (int)strlen(label);
    }
    if (length > (int)CHANNEL_LABEL_MAX_LENGTH) {
        length = CHANNEL_LABEL_MAX_LENGTH;
    }
    memcpy(channel->pinLabels[pin - 1], label, length);
    channel->pinLabels[pin - 1][length] = 0;
    return SCPI_RES_OK;
}

uint8_t GenericModule::getChannelColor(int subchannelIndex) {
    auto powerChannel = findPowerChannel(subchannelIndex);
    if (!powerChannel) {
        return Module::getChannelColor(subchannelIndex);
    }
    return powerChannel->color;
}

eez_err_t GenericModule::getChannelColor(int subchannelIndex, uint8_t &color) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelColor(subchannelIndex, color);
    }
    color = getChannelColor(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t GenericModule::setChannelColor(int subchannelIndex, uint8_t color) {
    auto powerChannel = findPowerChannel(subchannelIndex);
    if (!powerChannel) {
        return Module::setChannelColor(subchannelIndex, color);
    }
    powerChannel->color = color;
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Data logging resources: U, I and P of the power channels, the channels
// with a sampled field of their measurement (the analog inputs and the pins
// of the digital inputs)

int GenericModule::getNumDlogResources(int subchannelIndex) {
    if (findPowerChannel(subchannelIndex)) {
        // U, I and P
        return 3;
    }
    if (findMeasurementField(subchannelIndex, BB3P_MEASUREMENT_DIGITAL) != -1) {
        return NUM_DIGITAL_PINS;
    }
    if (getAnalogInputUnit(subchannelIndex) != UNIT_UNKNOWN) {
        return 1;
    }
    return Module::getNumDlogResources(subchannelIndex);
}

DlogResourceType GenericModule::getDlogResourceType(int subchannelIndex, int resourceIndex) {
    if (findPowerChannel(subchannelIndex)) {
        static const DlogResourceType g_resourceTypes[] = { DLOG_RESOURCE_TYPE_U, DLOG_RESOURCE_TYPE_I, DLOG_RESOURCE_TYPE_P };
        return g_resourceTypes[resourceIndex];
    }
    if (findMeasurementField(subchannelIndex, BB3P_MEASUREMENT_DIGITAL) != -1) {
        return (DlogResourceType)(DLOG_RESOURCE_TYPE_DIN0 + resourceIndex);
    }
    Unit unit = getAnalogInputUnit(subchannelIndex);
    if (unit != UNIT_UNKNOWN) {
        return unit == UNIT_AMPER ? DLOG_RESOURCE_TYPE_I : DLOG_RESOURCE_TYPE_U;
    }
    return Module::getDlogResourceType(subchannelIndex, resourceIndex);
}

static char g_resourceLabel[20];

const char *GenericModule::getDlogResourceLabel(int subchannelIndex, int resourceIndex) {
    DibChannel *powerChannel = findPowerChannel(subchannelIndex);
    if (powerChannel) {
        static const char *g_resourceTypeLabels[] = { "U", "I", "P" };
        snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", power_channels::getLabelOrDefault(powerChannel->powerChannelIndex), g_resourceTypeLabels[resourceIndex]);
        return g_resourceLabel;
    }

    DibChannel *channel = findChannel(subchannelIndex);
    bool isDigital = findMeasurementField(subchannelIndex, BB3P_MEASUREMENT_DIGITAL) != -1;
    if (!channel || (!isDigital && getAnalogInputUnit(subchannelIndex) == UNIT_UNKNOWN)) {
        return Module::getDlogResourceLabel(subchannelIndex, resourceIndex);
    }

    const char *label = *channel->label ? channel->label : channel->getDefaultLabel();
    if (isDigital) {
        snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %d", label, resourceIndex + 1);
    } else {
        snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s", label);
    }
    return g_resourceLabel;
}

////////////////////////////////////////////////////////////////////////////////
// Function generator resources, from the module catalog with the state the
// client thread last read (DibChannel::funcgenResources), changed with the
// module SCPI commands (FuncgenScpi)

bool GenericModule::getFuncgenResource(int subchannelIndex, int resourceIndex, FuncgenResource &resource) {
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channel) {
        return false;
    }
    std::lock_guard<std::mutex> lock(clientMutex);
    if (resourceIndex < 0 || resourceIndex >= (int)channel->funcgenResources.size()) {
        return false;
    }
    resource = channel->funcgenResources[resourceIndex];
    return true;
}

int GenericModule::getNumFunctionGeneratorResources(int subchannelIndex) {
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channel) {
        return Module::getNumFunctionGeneratorResources(subchannelIndex);
    }
    std::lock_guard<std::mutex> lock(clientMutex);
    return (int)channel->funcgenResources.size();
}

FunctionGeneratorResourceType GenericModule::getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) {
    FuncgenResource resource;
    if (!getFuncgenResource(subchannelIndex, resourceIndex, resource)) {
        return Module::getFunctionGeneratorResourceType(subchannelIndex, resourceIndex);
    }
    return resource.type;
}

bool GenericModule::getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) {
    FuncgenResource resource;
    if (!getFuncgenResource(subchannelIndex, resourceIndex, resource)) {
        return Module::getFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, triggerMode, err);
    }
    triggerMode = resource.triggerMode;
    return true;
}

bool GenericModule::setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) {
    FuncgenResource resource;
    if (!getFuncgenResource(subchannelIndex, resourceIndex, resource)) {
        return Module::setFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, triggerMode, err);
    }

    FuncgenScpi scpi(ChannelAddress(slotIndex, subchannelIndex), resourceIndex, resource.currentType);

    if (isPsuThread()) {
        // e.g. a profile recall, the PSU thread can't wait for the module
        client.post([this, scpi, subchannelIndex, resourceIndex, triggerMode] {
            scpi.setTriggerMode(triggerMode);
            client.readFuncgenResourceNow(subchannelIndex, resourceIndex);
        });
        return true;
    }

    int result = scpi.setTriggerMode(triggerMode);
    // the mode and the parameters the module has now
    client.readFuncgenResourceNow(subchannelIndex, resourceIndex);
    if (result) {
        if (err) {
            *err = result;
        }
        return false;
    }

    return true;
}

const char *GenericModule::getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) {
    FuncgenResource resource;
    DibChannel *channel = findChannel(subchannelIndex);
    if (!channel || !getFuncgenResource(subchannelIndex, resourceIndex, resource)) {
        return Module::getFunctionGeneratorResourceLabel(subchannelIndex, resourceIndex);
    }

    if (channel->powerChannelIndex != -1) {
        // e.g. "Ch1 U"
        snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", power_channels::getLabelOrDefault(channel->powerChannelIndex), resource.label);
    } else if (channel->hasPins() && resourceIndex < NUM_DIGITAL_PINS) {
        const char *label = channel->pinLabels[resourceIndex];
        snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s", *label ? label : channel->getDefaultPinLabel(resourceIndex + 1));
    } else {
        snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s", *channel->label ? channel->label : channel->getDefaultLabel());
    }
    return g_resourceLabel;
}

void GenericModule::getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
    FuncgenResource resource;
    if (!getFuncgenResource(subchannelIndex, resourceIndex, resource)) {
        Module::getFunctionGeneratorAmplitudeInfo(subchannelIndex, resourceIndex, resourceType, min, max, stepValues);
        return;
    }

    // AMPLitude? MIN and MAX in the current mode
    min = resource.amplitudeMin;
    max = resource.amplitudeMax;
    if (!(max > min)) {
        min = 0;
        max = 1.0f;
    }

    if (stepValues) {
        bool isCurrent = resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_I;
        static float voltageValues[] = { 0.005f, 0.025f, 0.1f, 0.5f, 1.0f };
        static float currentValues[] = { 0.0005f, 0.0025f, 0.01f, 0.05f, 0.1f };
        stepValues->values = isCurrent ? currentValues : voltageValues;
        stepValues->count = 5;
        stepValues->unit = resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL ? UNIT_NONE : isCurrent ? UNIT_AMPER : UNIT_VOLT;
        stepValues->encoderSettings.accelerationEnabled = true;
        stepValues->encoderSettings.range = max - min;
        stepValues->encoderSettings.step = stepValues->values[0];
    }
}

void GenericModule::getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues) {
    FuncgenResource resource;
    if (!getFuncgenResource(subchannelIndex, resourceIndex, resource)) {
        Module::getFunctionGeneratorFrequencyInfo(subchannelIndex, resourceIndex, min, max, stepValues);
        return;
    }

    // FREQuency? MIN and MAX
    min = resource.frequencyMin;
    max = resource.frequencyMax;
    if (!(max > min)) {
        min = 0.01f;
        max = 1000.0f;
    }

    if (stepValues) {
        static float values[] = { 0.01f, 0.1f, 1.0f, 10.0f, 100.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
        stepValues->unit = UNIT_HERTZ;
        stepValues->encoderSettings.accelerationEnabled = true;
        stepValues->encoderSettings.range = max;
        stepValues->encoderSettings.step = 0.01f;
    }
}

// the voltage or current function generator resource of the channel
// (SOURce:FUNCtion VOLTage|CURRent), -1 if none
static int findSourceModeResource(GenericModule *module, int subchannelIndex) {
    DibChannel *channel = module->findChannel(subchannelIndex);
    if (!channel) {
        return -1;
    }
    std::lock_guard<std::mutex> lock(module->clientMutex);
    for (size_t i = 0; i < channel->funcgenResources.size(); i++) {
        if (channel->funcgenResources[i].type == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            return (int)i;
        }
    }
    return -1;
}

bool GenericModule::getSourceMode(int subchannelIndex, SourceMode &mode, int *err) {
    FuncgenResource resource;
    int resourceIndex = findSourceModeResource(this, subchannelIndex);
    if (resourceIndex == -1 || !getFuncgenResource(subchannelIndex, resourceIndex, resource)) {
        return Module::getSourceMode(subchannelIndex, mode, err);
    }
    mode = resource.currentType == FUNCTION_GENERATOR_RESOURCE_TYPE_I ? SOURCE_MODE_CURRENT : SOURCE_MODE_VOLTAGE;
    return true;
}

bool GenericModule::setSourceMode(int subchannelIndex, SourceMode mode, int *err) {
    if (findSourceModeResource(this, subchannelIndex) == -1) {
        return Module::setSourceMode(subchannelIndex, mode, err);
    }

    ChannelAddress channelAddress(slotIndex, subchannelIndex);
    const char *function = mode == SOURCE_MODE_CURRENT ? "CURR" : "VOLT";
    if (isPsuThread()) {
        client.post([channelAddress, function] {
            ScpiClient(channelAddress).command("SOUR:FUNC", { function });
        });
    } else {
        int result = ScpiClient(channelAddress).command("SOUR:FUNC", { function });
        if (result) {
            if (err) {
                *err = result;
            }
            return false;
        }
    }

    // the waveform parameters and the limits of the new mode
    client.refreshFuncgen();
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Output and temperature of the power channels

bool GenericModule::outputEnable(int subchannelIndex, bool enable, int *err) {
    if (!findPowerChannel(subchannelIndex)) {
        return Module::outputEnable(subchannelIndex, enable, err);
    }

    ChannelAddress channelAddress(slotIndex, subchannelIndex);
    if (isPsuThread()) {
        client.post([channelAddress, enable] {
            ScpiClient(channelAddress).command("OUTP", { enable });
        });
        return true;
    }

    int result = ScpiClient(channelAddress).command("OUTP", { enable });
    if (result) {
        if (err) {
            *err = result;
        }
        return false;
    }
    return true;
}

bool GenericModule::isOutputEnabled(int subchannelIndex, bool &enabled, int *err) {
    DibChannel *powerChannel = findPowerChannel(subchannelIndex);
    if (!powerChannel) {
        return Module::isOutputEnabled(subchannelIndex, enabled, err);
    }
    enabled = powerChannel->isOutputEnabled();
    return true;
}

// the highest temperature of the power channels, for the fan control
float GenericModule::getMaxTemperature() {
    float maxTemperature = NAN;
    for (unsigned i = 0; i < numChannels; i++) {
        if (channels[i]->powerChannelIndex != -1) {
            float temperature = channels[i]->temperature;
            if (!isNaN(temperature) && (isNaN(maxTemperature) || temperature > maxTemperature)) {
                maxTemperature = temperature;
            }
        }
    }
    return isNaN(maxTemperature) ? Module::getMaxTemperature() : maxTemperature;
}

////////////////////////////////////////////////////////////////////////////////

Module *createModule(uint16_t moduleType) {
    GenericModule *module = new GenericModule();
    module->moduleType = moduleType;
    return module;
}

////////////////////////////////////////////////////////////////////////////////

// DIB SYNC line is shared by all DIB modules. The modules apply the commands
// marked "apply on DIB SYNC" (e.g. OUTP) on it, see bb3/scpi/dispatch.cpp.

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

GenericModule *getGenericModule(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return nullptr;
    }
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
#endif

    // the modules without the DIB SYNC line (simulator), the line is shared
    // by all the modules
    if (value) {
        for (int i = 0; i < NUM_SLOTS; i++) {
            GenericModule *module = getGenericModule(i);
            if (module && module->comm.bridge && module->comm.bridge->dib_sync_pulse && module->comm.bridgeContext) {
                module->comm.bridge->dib_sync_pulse(module->comm.bridgeContext);
            }
        }
    }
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
        for (int i = 0; i < NUM_SLOTS; i++) {
            GenericModule *module = getGenericModule(i);
            if (module && g_dibSyncSlots[i]) {
                module->dibSyncDoneSeq = module->dibSyncSentSeq;
            }
        }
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

int findMeasurementField(int slotIndex, int subchannelIndex, uint8_t measurement, float *maxSampleRate) {
    GenericModule *module = getGenericModule(slotIndex);
    if (!module || !module->assets) {
        return -1;
    }
    int fieldIndex = module->findMeasurementField(subchannelIndex, measurement);
    FieldStream *stream = fieldIndex != -1 ? module->fieldStreams.findStream(fieldIndex) : nullptr;
    if (!stream) {
        return -1;
    }
    if (maxSampleRate) {
        *maxSampleRate = stream->maxSampleRate;
    }
    return fieldIndex;
}

float getMaxSampleRate(int slotIndex) {
    GenericModule *module = getGenericModule(slotIndex);
    if (!module) {
        return 0;
    }
    float maxSampleRate = 0;
    for (unsigned i = 0; i < module->fieldStreams.numStreams; i++) {
        const FieldStream &stream = module->fieldStreams.streams[i];
        if (!stream.bits && stream.maxSampleRate > maxSampleRate) {
            maxSampleRate = stream.maxSampleRate;
        }
    }
    return maxSampleRate;
}

float startDlogFieldStream(int slotIndex, int fieldIndex, FieldStreamSink *sink, float period) {
    GenericModule *module = getGenericModule(slotIndex);
    if (!module) {
        return 0;
    }
    return module->fieldStreams.startDlog(module, fieldIndex, sink, period);
}

float getDlogFieldStreamPeriod(int slotIndex, int fieldIndex, float period) {
    GenericModule *module = getGenericModule(slotIndex);
    if (!module) {
        return 0;
    }
    return module->fieldStreams.getDlogPeriod(fieldIndex, period);
}

void stopDlogFieldStream(int slotIndex, int fieldIndex) {
    GenericModule *module = getGenericModule(slotIndex);
    if (module) {
        module->fieldStreams.stopDlog(fieldIndex);
    }
}

bool isDibSyncIdle() {
    return g_dibSyncState == DIB_SYNC_IDLE && g_dibSyncGroupDepth == 0;
}

bool waitDibSync(const bool *slots, uint32_t timeoutMs) {
    uint32_t requestSeqs[NUM_SLOTS];
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        requestSeqs[slotIndex] = module ? module->dibSyncRequestSeq.load() : 0;
    }

    uint32_t startTime = millis();
    while (true) {
        bool done = true;
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            GenericModule *module = getGenericModule(slotIndex);
            if (module && slots[slotIndex] && (int32_t)(module->dibSyncDoneSeq - requestSeqs[slotIndex]) < 0) {
                done = false;
            }
        }
        if (done) {
            return true;
        }
        if (millis() - startTime >= timeoutMs) {
            return false;
        }
#if !defined(EEZ_PLATFORM_STM32)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
#endif
    }
}

void requestDibSync(const bool *slots) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        if (module && slots[slotIndex]) {
            module->dibSyncRequestSeq++;
        }
    }
}

bool getDibFieldYtHistory(uint32_t dibFieldId, uint32_t endPosition, float *values, uint32_t count, uint32_t &position, float &period) {
    uint16_t slotIndex = dibFieldId >> 16;
    GenericModule *module = slotIndex < NUM_SLOTS ? getGenericModule(slotIndex) : nullptr;
    if (!module) {
        return false;
    }
    uint16_t fieldIndex = dibFieldId & 0xFFFF;
    return module->fieldStreams.getYtHistory(fieldIndex, endPosition, values, count, position, period);
}

} // namespace dib_generic
} // namespace eez