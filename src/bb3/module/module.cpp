/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <eez/conf-internal.h>

#include <stdarg.h>
#include <eez/flow/flow.h>
#include <eez/flow/flow_defs_v3.h>

#include <bb3/assets.h>
#include <bb3/debug_log.h>

#include <bb3/firmware.h>
#include <bb3/hmi.h>
#include <bb3/profile.h>
#include <bb3/persist_conf.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/io_pins.h>
#include <bb3/power_channels.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/slot_types.h>
#include <bb3/trigger.h>
#include <bb3/function-generator/function_generator.h>

#include <bb3/scpi/scpi.h>
#include <bb3/scpi/registry.h>

#include <bb3/flow/flow.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>

#include <bb3-module.h>

#include "module.h"
#include "module-bridge.h"
#include "module-bridge-local.h"
#include "dib-bridge-spi.h"
#include "dib-bridge-usb.h"
#include "module-metadata.h"
#include "module-comm.h"
#include "module-channel.h"
#include "module-scpi-client.h"

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#include <chrono>
#include <thread>

namespace eez {

namespace gui {
}

namespace modules {

void reportModuleError(int slotIndex, const char *format, ...) {
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    fprintf(stderr, "module in slot %d: %s\n", slotIndex + 1, message);

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        debug_log::message(debug_log::LEVEL_BASIC, "module", "error", slotIndex, "%s", message);
    }
}

int syncCnt;

// how long to wait for SYNC_ACK from all the modules before sync pulse
static const uint32_t SYNC_ACK_TIMEOUT_MS = 100;

// minimum sync pulse duration
static const uint32_t SYNC_PULSE_MS = 1;

// after a flow error, how long to wait for the sync that follows *RST, then
// the slot is put in error anyway
static const uint32_t FLOW_ERROR_SYNC_TIMEOUT_MS = 1000;

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

Module::Module() {
    assets = nullptr;

    channels = nullptr;
    numChannels = 0;

    moduleFieldsSize = 0;
    moduleFields = nullptr;
    moduleFieldsDirty = nullptr;
}

void Module::setEnabled(bool value) {
    enabled = value;
    persist_conf::setSlotEnabled(slotIndex, value);
}

TestResult Module::getTestResult() {
    return enabled ? testResult : TEST_SKIPPED;
}

void Module::setTestResult(TestResult testResult) {
    this->testResult = testResult;
}

int Module::getNumSubchannels() {
    return numPowerChannels + numOtherChannels;
}

const char *Module::getPinoutFile() {
    return nullptr;
}

static ModuleBridge *getBridge(int slotIndex, const char *&bridgeName) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    bridgeName = "local";
    return &g_moduleBridgeLocal;
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    if (slotIndex == 0) {
        bridgeName = "USB";
        return &g_dibBridgeUSB;
    }
    bridgeName = "SPI";
    return &g_dibBridgeSPI;
#endif
}

void Module::boot() {
    if (moduleType == MODULE_TYPE_NONE) {
        return;
    }

    const char *bridgeName;
    comm.init(this, getBridge(slotIndex, bridgeName), nullptr);
    start();
}

// Called from boot() and from resync(), in the GUI thread, for a module that
// has not responded so far. Then the other threads are running and this can
// take a while, because it waits for the module: tick() doesn't touch the module
// until started is set, and channels and assets are the last things set, so
// nobody sees them half done.
void Module::start() {
    const char *bridgeName;
    ModuleBridge *bridge = getBridge(slotIndex, bridgeName);

    // bridge context stays from the previous try, the bridge has no way to
    // close it and it can't open its devices twice
    if (!comm.bridgeContext && bridge->is_firmware_installed(slotIndex, moduleType)) {
        comm.bridgeContext = bridge->init(slotIndex, moduleType);
    }

    Assets *moduleAssets = nullptr;
    if (comm.bridgeContext) {
        if (comm.slotInError) {
            comm.resync();
        }
        moduleAssets = comm.readAssets();
    }

    if (moduleAssets) {
        Metadata *metadata = (Metadata *)(void *)moduleAssets->metadata;

        // the profiles and the data logging tell the modules apart by this
        if (metadata->moduleType != MODULE_TYPE_NONE) {
            moduleType = metadata->moduleType;
        }

        firmwareMajorVersion = (uint8_t)(metadata->firmwareVersion >> 8);
        firmwareMinorVersion = (uint8_t)(metadata->firmwareVersion & 0xFF);
        firmwareVersionAcquired = true;

        moduleFieldsSize = 0;
        for (uint32_t i = 0; i < metadata->moduleFields.count; i++) {
            moduleFieldsSize += metadata->moduleFields[i]->size;
        }

        moduleFields = (uint8_t *)alloc(moduleFieldsSize, 0x2ab157c8);
        moduleFieldsDirty = (bool *)alloc(metadata->moduleFields.count * sizeof(bool), 0x5d3e81a4);
        if (moduleFieldsDirty) {
            memset(moduleFieldsDirty, 0, metadata->moduleFields.count * sizeof(bool));
        }

        moduleName = (const char *)metadata->moduleName;
        moduleBrand = (const char *)metadata->moduleBrand;

        // the module channels, from the module: a module without the
        // command has no channels
        ScpiResult catalog;
        int err = queryAtBoot(comm, metadata, "SYST:CHAN:CAT?", catalog);
        if (err && err != SCPI_ERROR_HARDWARE_MISSING) {
            comm.reportError("error", "SYSTem:CHANnel:CATalog? failed, error %d", err);
            catalog.items.clear();
        }

        // a type BB3+ doesn't know: the same as a failed query, the module
        // channel indexes don't allow to leave a channel out
        for (size_t i = 0; i < catalog.count(); i++) {
            int type;
            if (!catalog.getInt(i, type) || type < MODULE_CHANNEL_TYPE_POWER || type > MODULE_CHANNEL_TYPE_TEMPERATURE) {
                comm.reportError("error", "SYSTem:CHANnel:CATalog? invalid type of the channel %d", (int)i + 1);
                catalog.items.clear();
            }
        }

        uint32_t numModuleChannels = (uint32_t)catalog.count();

        channels = (ModuleChannel **)alloc(numModuleChannels * sizeof(ModuleChannel *), 0x12acde1f);

        for (uint32_t i = 0; i < numModuleChannels; i++) {
            int type = MODULE_CHANNEL_TYPE_POWER;
            catalog.getInt(i, type);
            channels[i] = new ModuleChannel((ModuleChannelType)type, slotIndex, i);
        }

        for (uint32_t i = 0; i < numModuleChannels; i++) {
            uint8_t typeIndex = 0;
            uint8_t typeCount = 0;
            for (uint32_t j = 0; j < numModuleChannels; j++) {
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

        numChannels = numModuleChannels;

        for (uint32_t i = 0; i < numChannels; i++) {
            if (power_channels::onChannelCreated(channels[i])) {
                numPowerChannels++;
            }
        }
        numOtherChannels = (uint8_t)(numChannels - numPowerChannels);

        labels_and_colors::onModuleChannelsCreated(slotIndex);

        fieldStreams.init(this, metadata);

        moduleAssets->reserved = slotIndex;

        assets = moduleAssets;

        registerScpiCommands();

        initProfileVariables();

        eez::flow::start(assets);

        firmwareInstalled = true;
        setTestResult(comm.slotInError ? TEST_FAILED : TEST_OK);
        started = true;

        client.start(this);

        if (g_isBooted) {
            // at boot it is done by resetState(); not with resetConfiguration(),
            // in the GUI thread it would wait for the module
            client.post([this] {
                resetModule();
            });
        }
    } else {
        // not an error slot, so it shows PAGE_ID_SLOT_NO_FIRMWARE
        setTestResult(TEST_SKIPPED);
    }

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        logBoot(bridgeName, comm.bridgeContext != nullptr);
        if (assets && DebugLogEnabled(debug_log::LEVEL_MODULE)) {
            logAssetsMetadata();
            logChannels();
        }
    }
}

void Module::registerScpiCommands() {
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (metadata->scpiCommands.count > 0) {
        scpiTransport.maxMessageSize = metadata->scpiMaxMessageSize;
        eez::scpi::registerModuleCommands(slotIndex, metadata);
    }
}

ModuleScpiTransport *getScpiTransport(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return nullptr;
    }
    // module commands are registered only by Module::boot
    Module *module = getModule(slotIndex);
    if (!module || !module->assets || !module->comm.bridgeContext || module->comm.slotInError) {
        return nullptr;
    }
    return &module->scpiTransport;
}

void Module::resync() {
    if (moduleType == MODULE_TYPE_NONE) {
        return;
    }

    // called from the GUI thread
    if (!firmwareInstalled) {
#if defined(EEZ_PLATFORM_SIMULATOR)
        // firmware is programmed by changing the module type in slot_types.txt
        readSlotModuleType(slotIndex, moduleType);
#endif
        start();
        return;
    }

    // the reset is done in tick() (control thread)
    if (comm.bridgeContext) {
        comm.resyncRequested = true;
    }
}

ModuleChannel *Module::findChannel(int subchannelIndex) {
    for (unsigned i = 0; i < numChannels; i++) {
        if (channels[i]->channelAddress.subchannelIndex == subchannelIndex) {
            return channels[i];
        }
    }
    return nullptr;
}

bool Module::isValidSubchannelIndex(int subchannelIndex) {
    return findChannel(subchannelIndex) != nullptr;
}

int Module::getSubchannelIndexFromRelativeChannelIndex(int relativeChannelIndex) {
    if (relativeChannelIndex >= 0 && relativeChannelIndex < (int)numChannels) {
        return channels[relativeChannelIndex]->channelAddress.subchannelIndex;
    }
    return relativeChannelIndex;
}

void Module::initChannels() {
    if (!enabled || !firmwareInstalled) {
        return;
    }
    setTestResult(comm.slotInError || flowError ? TEST_FAILED : TEST_OK);
}

void Module::tick() {
    if (!started) {
        return;
    }

    if (comm.resyncRequested.exchange(false) && comm.slotInError) {
        // if communication fails again the slot is declared in error again
        comm.resync();
        inhibitSent = 0xFF;
        dateTimeRequested = true;
        fieldStreams.resetSentState();
        setTestResult(TEST_OK);
        flowError = false;
        if (assets) {
            registerScpiCommands();
        }
    }

    if (flowErrorResetDone.exchange(false) && flowError && !comm.slotInError) {
        comm.setSlotInError();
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

int Module::findPage(const char *name, int fallbackPageId) {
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
int Module::getSlotView() {
    if (moduleType == MODULE_TYPE_NONE) {
        return PAGE_ID_SLOT_NOT_INSTALLED;
    }

    if (!firmwareInstalled) {
        return PAGE_ID_SLOT_NO_FIRMWARE;
    }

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

int Module::getSlotSettingsPageId() {
    return findPage("slot_settings", 3);
}

int Module::getLabelsAndColorsPageId() {
    if (moduleType == MODULE_TYPE_NONE) {
        return PAGE_ID_NONE;
    }

    if (getTestResult() == TEST_OK) {
        int pageId = findPage("slot_labels_and_colors", EEZ_PAGE_ID_NONE);
        if (pageId != EEZ_PAGE_ID_NONE) {
            return pageId;
        }
    }
    return PAGE_ID_SLOT_LABELS_AND_COLORS;
}

// *RST: the module gets *RST and BB3+ reads its state again
void Module::resetConfiguration() {
    if (!started) {
        return;
    }

    client.run([this] {
        resetModule();
    });
}

void Module::resetModule() {
    ScpiClient(slotIndex).command("*RST");
    client.refreshFuncgen();
}

////////////////////////////////////////////////////////////////////////////////
// Flow error

int findModuleSlot(Assets *assets) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && module->assets == assets) {
            return slotIndex;
        }
    }
    return -1;
}

bool onFlowError(Assets *assets, const char *errorMessage) {
    int slotIndex = findModuleSlot(assets);
    if (slotIndex == -1) {
        return false;
    }
    g_slots[slotIndex]->onFlowError(errorMessage);
    return true;
}

void stopFlowsAfterError() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && module->flowStopPending) {
            module->stopFlowAfterError();
        }
    }
}

// In the GUI thread, also while rendering (the expression of a widget): the
// slot view shows the slot error from now on and the flow executes nothing
// more. The pages and the flow states are removed in stopFlowAfterError, then
// the module is reset (resetAfterFlowError).
void Module::onFlowError(const char *errorMessage) {
    if (flowError) {
        return;
    }

    stringCopy(flowErrorMessage, sizeof(flowErrorMessage), errorMessage);
    // some messages end with a new line
    size_t length = strlen(flowErrorMessage);
    while (length > 0 && (flowErrorMessage[length - 1] == '\n' || flowErrorMessage[length - 1] == '\r')) {
        flowErrorMessage[--length] = 0;
    }

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        debug_log::Record record(debug_log::LEVEL_BASIC, "module");
        record.severity("error");
        record.slot(slotIndex);
        record.str("type", "flow");
        record.str("msg", flowErrorMessage);
        record.write();
    }

    setTestResult(TEST_FAILED);
    flow::setExternalFlowError(assets);
    flowStopPending = true;
    flowError = true;
}

void Module::stopFlowAfterError() {
    flowStopPending = false;

    // the module pages on the stack would create the flow states again, the
    // slot settings page has resync
    auto &appContext = gui::g_deviceAppContext;
    if (!appContext.removeExternalPagesFromTheStack(assets)) {
        hmi::selectSlot(slotIndex);
        appContext.showPage(PAGE_ID_SLOT_SETTINGS);
    }

    flow::stopExternalFlow(assets);

    char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
    snprintf(text, sizeof(text), "Slot %d flow error: ", slotIndex + 1);
    stringAppendString(text, sizeof(text), flowErrorMessage);
    event_queue::pushModuleEvent(event_queue::EVENT_TYPE_ERROR, text, slotIndex, -1);

    client.post([this] {
        resetAfterFlowError();
    });
}

// The module thread: *RST, so nothing the stopped flow set stays active, e.g.
// an output it turned on. The module fields queued before go out before it.
// Then sync, the DCP405+ applies the output enable at the sync pulse, and
// tick() puts the slot in error.
void Module::resetAfterFlowError() {
    int err = ScpiClient(slotIndex).command("*RST");
    if (err) {
        comm.reportError("error", "*RST after the flow error failed, error %d", err);
    }

    bool slots[NUM_SLOTS] = {};
    slots[slotIndex] = true;
    requestSync(slots);
    waitSync(slots, FLOW_ERROR_SYNC_TIMEOUT_MS);

    flowErrorResetDone = true;
}

////////////////////////////////////////////////////////////////////////////////
// Sync requests, inhibit, all outputs off

static std::atomic<int> g_syncGroupDepth{0};
static std::atomic<bool> g_inhibited{false};

void beginSyncGroup() {
    ++g_syncGroupDepth;
}

void endSyncGroup(const bool *targetSlots) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && targetSlots[slotIndex]) {
            module->syncRequestSeq++;
        }
    }
    --g_syncGroupDepth;
}

void setInhibited(bool inhibited) {
    g_inhibited = inhibited;
}

void allOutputsOff(bool onlyPowerChannels) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && (!onlyPowerChannels || module->numPowerChannels > 0)) {
            module->allOutputsOffPending = true;
        }
    }
}

// called from tick(), when no sync is in progress
static void sendRequestedSync() {
    if (g_syncGroupDepth > 0) {
        return;
    }

    bool slots[NUM_SLOTS];
    bool any = false;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        slots[slotIndex] = false;
        if (module) {
            uint32_t seq = module->syncRequestSeq;
            if (seq != module->syncSentSeq) {
                module->syncSentSeq = seq;
                slots[slotIndex] = true;
                any = true;
            }
        }
    }

    if (any) {
        sendSync(slots);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Profile (D7): the persistent module fields and the persistent global
// variables of the module flows (the labels and colors are kept by
// labels-and-colors.h)

struct ModuleProfileParameters {
    uint8_t numFields;
    uint8_t numVariables;
    // slots taken by the fields
    uint16_t numFieldSlots;
    // numFields persistent module fields (a field takes 1 or 2 slots, see
    // profileFieldSlots), then numVariables persistent global variables
    // (Module::profileVariables), one slot each
    uint32_t fieldValues[(MAX_SLOT_PARAMETERS_SIZE - 8) / 4];
};

enum {
    PROFILE_VARIABLE_TYPE_INTEGER,
    PROFILE_VARIABLE_TYPE_FLOAT,
    // only the position field of struct:$ScrollbarState
    PROFILE_VARIABLE_TYPE_SCROLLBAR_POSITION
};

static const size_t PROFILE_PROPERTY_NAME_MAX_LENGTH = 100;

static bool isProfileField(ModuleFieldMetadata *moduleField) {
    return (moduleField->flags & MODULE_FIELD_FLAG_PERSISTENT) && moduleField->size >= 1 && moduleField->size <= 2 * sizeof(uint32_t);
}

// slots (uint32_t) of ModuleProfileParameters::fieldValues a field takes
static int profileFieldSlots(ModuleFieldMetadata *moduleField) {
    return (moduleField->size + sizeof(uint32_t) - 1) / sizeof(uint32_t);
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
static bool writeFieldProperty(profile::WriteContext &ctx, const char *name, uint16_t valueType, const uint8_t *raw) {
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
static bool readFieldProperty(profile::ReadContext &ctx, const char *name, uint16_t valueType, uint8_t *raw) {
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

void Module::initProfileVariables() {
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
        if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
            debug_log::message(debug_log::LEVEL_MODULE, "module", nullptr, slotIndex, "persistent variable %s", getProfileVariableName(numProfileVariables, name, sizeof(name)));
        }

        numProfileVariables++;
    }
}

// the variable name in the profile file, for the scrollbar state
// "<variable>.position"
const char *Module::getProfileVariableName(int profileVariableIndex, char *name, size_t nameSize) {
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

uint32_t Module::getProfileVariableValue(int profileVariableIndex) {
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

// Called from the control thread while the module flows run in the GUI thread: the
// values are plain integers and floats, the scrollbar position is changed in
// place (as DATA_OPERATION_YT_DATA_SET_POSITION does).
void Module::setProfileVariableValue(int profileVariableIndex, uint32_t raw) {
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

static_assert(sizeof(ModuleProfileParameters) <= MAX_SLOT_PARAMETERS_SIZE, "ModuleProfileParameters too large");

static const int MAX_PROFILE_FIELDS = sizeof(ModuleProfileParameters::fieldValues) / sizeof(uint32_t);

void Module::resetProfileToDefaults(uint8_t *buffer) {
    auto parameters = (ModuleProfileParameters *)buffer;
    parameters->numFields = 0;
    parameters->numVariables = 0;
    parameters->numFieldSlots = 0;
}

void Module::getProfileParameters(uint8_t *buffer) {
    auto parameters = (ModuleProfileParameters *)buffer;
    parameters->numFields = 0;
    parameters->numVariables = 0;
    parameters->numFieldSlots = 0;

    if (!assets || !moduleFields) {
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    {
        std::lock_guard<std::mutex> lock(moduleFieldsMutex);
        for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
            ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
            if (isProfileField(moduleField) && parameters->numFieldSlots + profileFieldSlots(moduleField) <= MAX_PROFILE_FIELDS) {
                uint32_t *slots = &parameters->fieldValues[parameters->numFieldSlots];
                memset(slots, 0, profileFieldSlots(moduleField) * sizeof(uint32_t));
                memcpy(slots, moduleFields + moduleField->offset, moduleField->size);
                parameters->numFieldSlots += profileFieldSlots(moduleField);
                parameters->numFields++;
            }
        }
    }

    for (unsigned i = 0; i < numProfileVariables && parameters->numFieldSlots + parameters->numVariables < MAX_PROFILE_FIELDS; i++) {
        parameters->fieldValues[parameters->numFieldSlots + parameters->numVariables++] = getProfileVariableValue(i);
    }
}

void Module::setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions) {
    auto parameters = (ModuleProfileParameters *)buffer;

    if (mismatch || !assets || !moduleFields || !moduleFieldsDirty) {
        return;
    }

    for (unsigned i = 0; i < parameters->numVariables && i < numProfileVariables && parameters->numFieldSlots + i < MAX_PROFILE_FIELDS; i++) {
        setProfileVariableValue(i, parameters->fieldValues[parameters->numFieldSlots + i]);
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    std::lock_guard<std::mutex> lock(moduleFieldsMutex);
    int profileFieldIndex = 0;
    int slot = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
        if (isProfileField(moduleField)) {
            memcpy(moduleFields + moduleField->offset, &parameters->fieldValues[slot], moduleField->size);
            moduleFieldsDirty[fieldIndex] = true;
            slot += profileFieldSlots(moduleField);
            profileFieldIndex++;
        }
    }
}

bool Module::writeProfileProperties(profile::WriteContext &ctx, const uint8_t *buffer) {
    auto parameters = (const ModuleProfileParameters *)buffer;

    if (!assets) {
        return true;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    int profileFieldIndex = 0;
    int slot = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
        if (isProfileField(moduleField)) {
            if (!writeFieldProperty(ctx, (const char *)moduleField->name, moduleField->valueType, (const uint8_t *)&parameters->fieldValues[slot])) {
                return false;
            }
            slot += profileFieldSlots(moduleField);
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

bool Module::readProfileProperties(profile::ReadContext &ctx, uint8_t *buffer) {
    auto parameters = (ModuleProfileParameters *)buffer;

    if (!assets) {
        return false;
    }

    // The fields and the variables not in the file get the current value. All
    // the fields are added first, the variables are stored after them.
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    {
        std::lock_guard<std::mutex> lock(moduleFieldsMutex);
        int profileFieldIndex = 0;
        int slot = 0;
        for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
            ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
            if (!isProfileField(moduleField)) {
                continue;
            }
            if (slot + profileFieldSlots(moduleField) > MAX_PROFILE_FIELDS) {
                break;
            }
            if (profileFieldIndex >= parameters->numFields) {
                uint32_t *slots = &parameters->fieldValues[slot];
                memset(slots, 0, profileFieldSlots(moduleField) * sizeof(uint32_t));
                memcpy(slots, moduleFields + moduleField->offset, moduleField->size);
                parameters->numFields = profileFieldIndex + 1;
                parameters->numFieldSlots = slot + profileFieldSlots(moduleField);
            }
            slot += profileFieldSlots(moduleField);
            profileFieldIndex++;
        }
    }

    for (unsigned i = parameters->numVariables; i < numProfileVariables && parameters->numFieldSlots + i < MAX_PROFILE_FIELDS; i++) {
        parameters->fieldValues[parameters->numFieldSlots + i] = getProfileVariableValue(i);
        parameters->numVariables = i + 1;
    }

    int profileFieldIndex = 0;
    int slot = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
        if (!isProfileField(moduleField)) {
            continue;
        }

        if (readFieldProperty(ctx, (const char *)moduleField->name, moduleField->valueType, (uint8_t *)&parameters->fieldValues[slot])) {
            return true;
        }

        slot += profileFieldSlots(moduleField);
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

// BB3+ local time for the module runtime (bb3_datetime_now, e.g. for the
// calibration date). The module counts on from the value, so it is sent only
// after a connect or resync, when the BB3+ clock changed (the time the module
// counts differs) and every hour.
void Module::queueDateTime() {
    static const uint32_t CHECK_PERIOD_MS = 1000;
    static const uint32_t RESEND_PERIOD_MS = 60 * 60 * 1000;
    static const int32_t MAX_DIFFERENCE = 2;

    uint32_t ms = millis();
    bool requested = dateTimeRequested.exchange(false);
    if (!requested && ms - dateTimeCheckMs < CHECK_PERIOD_MS) {
        return;
    }
    dateTimeCheckMs = ms;

    uint32_t now = datetime::now();
    uint32_t elapsedMs = ms - dateTimeSentMs;
    int32_t difference = (int32_t)(now - (dateTimeSent + elapsedMs / 1000));
    if (requested || elapsedMs >= RESEND_PERIOD_MS || difference > MAX_DIFFERENCE || difference < -MAX_DIFFERENCE) {
        dateTimeSent = now;
        dateTimeSentMs = ms;
        comm.queueField(BB3_FIELD_TAG_DATETIME, nullptr, &now, sizeof(now));
    }
}

void Module::queueFields() {
    uint8_t inhibited = g_inhibited ? 1 : 0;
    if (inhibited != inhibitSent) {
        inhibitSent = inhibited;
        comm.queueField(BB3_FIELD_TAG_INHIBIT, nullptr, &inhibited, sizeof(inhibited));
    }

    if (allOutputsOffPending.exchange(false)) {
        comm.queueField(BB3_FIELD_TAG_ALL_OUTPUTS_OFF, nullptr, nullptr, 0);
    }

    queueDateTime();

    if (assets) {
        fieldStreams.queueFields();
    }

    // the module fields before the SCPI request: the module applies the
    // fields set before a command (e.g. a profile recall, then OUTP OFF)
    // before the command
    queueModuleFields();

    scpiTransport.queueChunk(comm);
}

void Module::queueModuleFields() {
    if (!assets || !moduleFields || !moduleFieldsDirty) {
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

        // copy the value under the lock and queue it outside of it, because
        // queueField can call ModuleComm::tick which calls queueFields again
        uint8_t value[sizeof(uint64_t)];
        {
            std::lock_guard<std::mutex> lock(moduleFieldsMutex);
            if (!moduleFieldsDirty[fieldIndex] || moduleField->size > sizeof(value) || moduleField->direction == MODULE_FIELD_DIRECTION_OUTPUT) {
                continue;
            }
            moduleFieldsDirty[fieldIndex] = false;
            memcpy(value, moduleFields + moduleField->offset, moduleField->size);
        }

        comm.queueField(BB3_MODULE_FIELD_TAG(fieldIndex), nullptr, value, moduleField->size);
    }
}

int Module::findModuleField(const char *name) {
    if (!assets) {
        return -1;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
        const char *fieldName = (const char *)metadata->moduleFields[fieldIndex]->name;
        if (fieldName && strcmp(fieldName, name) == 0) {
            return (int)fieldIndex;
        }
    }

    return -1;
}

Value Module::getModuleField(int fieldIndex) {
    if (!assets) {
        modules::reportModuleError(slotIndex, "getModuleField: no assets");
        return Value();
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->moduleFields.count) {
        modules::reportModuleError(slotIndex, "getModuleField: invalid field index %d (num module fields: %d)",
            fieldIndex, (int)metadata->moduleFields.count);
        return Value();
    }

    ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

    if (isSupportedFieldType(moduleField->valueType) && moduleField->size <= sizeof(uint64_t)) {
        uint8_t raw[sizeof(uint64_t)];
        {
            std::lock_guard<std::mutex> lock(moduleFieldsMutex);
            memcpy(raw, moduleFields + moduleField->offset, moduleField->size);
        }
        return rawToValue(moduleField->valueType, moduleField->unit, raw);
    }

    modules::reportModuleError(slotIndex, "getModuleField: field %d (%s), unsupported value type %d",
        fieldIndex, (const char *)moduleField->name, (int)moduleField->valueType);
    return Value();
}

Value Module::getModuleFieldValue(ModuleFieldMetadata *moduleField, const uint8_t *raw) {
    return rawToValue(moduleField->valueType, moduleField->unit, raw);
}

void Module::setModuleField(int fieldIndex, const Value &sourceValue) {
    if (!assets) {
        modules::reportModuleError(slotIndex, "setModuleField: no assets");
        return;
    }

    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->moduleFields.count) {
        modules::reportModuleError(slotIndex, "setModuleField: invalid field index %d (num module fields: %d)",
            fieldIndex, (int)metadata->moduleFields.count);
        return;
    }

    ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

    if (moduleField->direction == MODULE_FIELD_DIRECTION_OUTPUT) {
        modules::reportModuleError(slotIndex, "setModuleField: field %d (%s) is an output field (set by the module only)",
            fieldIndex, (const char *)moduleField->name);
        return;
    }

    uint8_t raw[sizeof(uint64_t)];
    if (moduleField->size <= sizeof(raw) && valueToRaw(moduleField->valueType, sourceValue, raw)) {
        std::lock_guard<std::mutex> lock(moduleFieldsMutex);
        memcpy(moduleFields + moduleField->offset, raw, moduleField->size);
        moduleFieldsDirty[fieldIndex] = true;
        return;
    }

    modules::reportModuleError(slotIndex, "setModuleField: field %d (%s), unsupported value type %d",
        fieldIndex, (const char *)moduleField->name, (int)moduleField->valueType);
}

void Module::onModuleFieldReceived(uint16_t tag, uint8_t *value, uint32_t value_length) {
    if (!assets) {
        modules::reportModuleError(slotIndex, "onModuleFieldReceived: no assets");
        return;
    }

    int fieldIndex = tag - BB3_MODULE_FIELD_TAG_START;
    Metadata *metadata = (Metadata *)(void *)assets->metadata;
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->moduleFields.count) {
        modules::reportModuleError(slotIndex, "onModuleFieldReceived: invalid tag %d, field index %d (num module fields: %d)",
            (int)tag, fieldIndex, (int)metadata->moduleFields.count);
        return;
    }

    ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

    if (moduleField->size != value_length) {
        modules::reportModuleError(slotIndex, "onModuleFieldReceived: field %d (%s), invalid value length %u (expected %u)",
            fieldIndex, (const char *)moduleField->name, (unsigned)value_length, (unsigned)moduleField->size);
        return;
    }

    if (isSupportedFieldType(moduleField->valueType)) {
        std::lock_guard<std::mutex> lock(moduleFieldsMutex);
        // value set by setModuleField and not yet sent wins over the received one
        if (!moduleFieldsDirty[fieldIndex]) {
            memcpy(moduleFields + moduleField->offset, value, value_length);
        }
        return;
    }

    modules::reportModuleError(slotIndex, "onModuleFieldReceived: field %d (%s), unsupported value type %d",
        fieldIndex, (const char *)moduleField->name, (int)moduleField->valueType);
}

////////////////////////////////////////////////////////////////////////////////
// Debug log

static const char *getString(const char *text) {
    return text ? text : "";
}

// LEVEL_BASIC: module boot result
void Module::logBoot(const char *bridgeName, bool moduleAvailable) {
    debug_log::Record record(debug_log::LEVEL_BASIC, "module");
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
        record.num("channels", numChannels);
    } else {
        record.str("msg", moduleAvailable ? "No assets received from the module" : "Module not available");
    }
    record.str("bridge", bridgeName);
    record.num("frameSize", comm.bridge->FRAME_SIZE);
    record.boolean("variableFrameSize", comm.bridge->VARIABLE_FRAME_SIZE);
    record.write();
}

void Module::logMetadataLine(const char *format, ...) {
    debug_log::Record record(debug_log::LEVEL_MODULE, "module");
    record.slot(slotIndex);
    record.str("type", "metadata");
    va_list args;
    va_start(args, format);
    record.vmsg(format, args);
    va_end(args);
    record.write();
}

// LEVEL_MODULE: assets metadata as text, a record per line
void Module::logAssetsMetadata() {
    Metadata *metadata = (Metadata *)(void *)assets->metadata;

    logMetadataLine("Version: %04x", (int)metadata->version);
    logMetadataLine("Module type: %04x", (int)metadata->moduleType);
    logMetadataLine("Module revision: %04x", (int)metadata->moduleRevision);
    logMetadataLine("Firmware version: %04x", (int)metadata->firmwareVersion);
    logMetadataLine("Module name: %s", getString(metadata->moduleName));
    logMetadataLine("Module brand: %s", getString(metadata->moduleBrand));

    logMetadataLine("Module fields: %d", (int)metadata->moduleFields.count);
    for (uint32_t i = 0; i < metadata->moduleFields.count; i++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[i];
        const char *direction =
            moduleField->direction == MODULE_FIELD_DIRECTION_INPUT ? "INPUT" :
            moduleField->direction == MODULE_FIELD_DIRECTION_OUTPUT ? "OUTPUT" :
            moduleField->direction == MODULE_FIELD_DIRECTION_INPUT_OUTPUT ? "INPUT_OUTPUT" :
            "UNKNOWN";
        logMetadataLine("  %s: tag=%u, value_type=%d, direction=%s, flags=0x%x, offset=%u, size=%u, unit=%d, max_sample_rate=%g",
            getString(moduleField->name),
            (unsigned)BB3_MODULE_FIELD_TAG(i),
            (int)moduleField->valueType,
            direction,
            (unsigned)moduleField->flags,
            (unsigned)moduleField->offset,
            (unsigned)moduleField->size,
            (int)moduleField->unit,
            (double)moduleField->maxSampleRate);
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

// LEVEL_MODULE: the module channels, from SYSTem:CHANnel:CATalog?
void Module::logChannels() {
    logMetadataLine("Channels: %d", (int)numChannels);
    for (unsigned i = 0; i < numChannels; i++) {
        ModuleChannelType channelType = channels[i]->channelType;
        const char *type =
            channelType == MODULE_CHANNEL_TYPE_POWER ? "POWER" :
            channelType == MODULE_CHANNEL_TYPE_DIGITAL_INPUT ? "DIGITAL_INPUT" :
            channelType == MODULE_CHANNEL_TYPE_DIGITAL_OUTPUT ? "DIGITAL_OUTPUT" :
            channelType == MODULE_CHANNEL_TYPE_ANALOG_INPUT ? "ANALOG_INPUT" :
            channelType == MODULE_CHANNEL_TYPE_ANALOG_OUTPUT ? "ANALOG_OUTPUT" :
            channelType == MODULE_CHANNEL_TYPE_PWM_SOURCE ? "PWM_SOURCE" :
            channelType == MODULE_CHANNEL_TYPE_RELAY ? "RELAY" :
            channelType == MODULE_CHANNEL_TYPE_ROUTE ? "ROUTE" :
            "TEMPERATURE";
        logMetadataLine("  @n%02d: %s", (int)(i + 1), type);
    }
}

////////////////////////////////////////////////////////////////////////////////

Module *createModule(uint16_t moduleType) {
    Module *module = new Module();
    module->moduleType = moduleType;
    if (moduleType == MODULE_TYPE_NONE) {
        module->testResult = TEST_SKIPPED;
    } else {
        module->moduleName = "Unknown";
        module->moduleBrand = "Envox";
        module->testResult = TEST_OK;
    }
    return module;
}

////////////////////////////////////////////////////////////////////////////////

// The DIB sync line is shared by all the DIB hardware modules. The modules
// apply the commands marked "apply on sync" (e.g. OUTP) on the sync pulse, see
// bb3/scpi/dispatch.cpp.

#if defined(EEZ_PLATFORM_CM5_RASPI)

#define DIB_SYNC_GPIO_CHIP "/dev/gpiochip0"
#define DIB_SYNC_GPIO_OFFSET 27U

static int g_dibSyncFd = -1;
static bool g_dibSyncErrorReported = false;

static void reportDibSyncError(const char *operation) {
    // report only the first of consecutive errors
    if (!g_dibSyncErrorReported) {
        debug_log::report("error", "module", -1, "sync line: %s %s:%u failed: %s", operation, DIB_SYNC_GPIO_CHIP, DIB_SYNC_GPIO_OFFSET, strerror(errno));
        g_dibSyncErrorReported = true;
    }
}

// Requests sync line as output, initially low.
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

Module *getModule(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return nullptr;
    }
    Module *module = g_slots[slotIndex];
    return module && module->moduleType != MODULE_TYPE_NONE ? module : nullptr;
}

// Sync is done in steps from tick(), so the control thread doesn't wait for
// the modules: SYNC field is queued to the modules and, after all of them
// acknowledged it (or after SYNC_ACK_TIMEOUT_MS), SYNC pulse is set and
// cleared after SYNC_PULSE_MS.
enum SyncState {
    SYNC_IDLE,
    SYNC_WAIT_ACK,
    SYNC_PULSE
};

static SyncState g_syncState = SYNC_IDLE;
static bool g_syncSlots[NUM_SLOTS];
static uint32_t g_syncStateTime;

static void setSyncPulse(bool value) {
#if defined(EEZ_PLATFORM_CM5_RASPI)
    writeDibSync(value);
#endif

    // the modules without the sync line (simulator), the line is shared
    // by all the modules
    if (value) {
        for (int i = 0; i < NUM_SLOTS; i++) {
            Module *module = getModule(i);
            if (module && module->comm.bridge && module->comm.bridge->sync_pulse && module->comm.bridgeContext) {
                module->comm.bridge->sync_pulse(module->comm.bridgeContext);
            }
        }
    }
}

void sendSync(bool *sendSyncToSlots) {
    // SYNC pulse of the previous sync must be done first
    while (g_syncState != SYNC_IDLE) {
        for (int i = 0; i < NUM_SLOTS; i++) {
            Module *module = getModule(i);
            if (module && g_syncSlots[i]) {
                module->comm.tick();
            }
        }
        tick();
        std::this_thread::yield();
    }

    // Fields queued before SYNC pulse must be processed by the modules before
    // the pulse. Modules in sendSyncToSlots get SYNC after the queued
    // fields and must acknowledge it.
    uint32_t seq = (uint32_t)syncCnt;
    for (int i = 0; i < NUM_SLOTS; i++) {
        Module *module = getModule(i);
        g_syncSlots[i] = module && sendSyncToSlots[i];
        if (g_syncSlots[i]) {
            module->comm.sendSyncField(seq);
        }
    }

    g_syncState = SYNC_WAIT_ACK;
    g_syncStateTime = millis();
}

void tick() {
    if (g_syncState == SYNC_IDLE) {
        sendRequestedSync();
    }

    if (g_syncState == SYNC_WAIT_ACK) {
        // modules in error will not acknowledge it
        bool allAcked = true;
        for (int i = 0; i < NUM_SLOTS; i++) {
            Module *module = getModule(i);
            if (module && g_syncSlots[i] && !module->comm.slotInError && !module->comm.isSyncAckReceived()) {
                allAcked = false;
            }
        }

        if (!allAcked) {
            if (millis() - g_syncStateTime < SYNC_ACK_TIMEOUT_MS) {
                return;
            }
            for (int i = 0; i < NUM_SLOTS; i++) {
                Module *module = getModule(i);
                if (module && g_syncSlots[i] && !module->comm.slotInError && !module->comm.isSyncAckReceived()) {
                    modules::reportModuleError(i, "SYNC_ACK %u timeout", (unsigned)syncCnt);
                }
            }
        }

        setSyncPulse(true);
        g_syncState = SYNC_PULSE;
        g_syncStateTime = millis();
    } else if (g_syncState == SYNC_PULSE) {
        // millis() has 1 ms resolution, > makes the pulse at least SYNC_PULSE_MS long
        if (millis() - g_syncStateTime <= SYNC_PULSE_MS) {
            return;
        }

        setSyncPulse(false);
        for (int i = 0; i < NUM_SLOTS; i++) {
            Module *module = getModule(i);
            if (module && g_syncSlots[i]) {
                module->syncDoneSeq = module->syncSentSeq;
            }
        }
        syncCnt++;
        g_syncState = SYNC_IDLE;
    }
}

Value getModuleField(uint32_t moduleFieldId) {
    uint16_t slotIndex = moduleFieldId >> 16;
    Module *module = (Module *)g_slots[slotIndex];
    uint16_t fieldIndex = moduleFieldId & 0xFFFF;
    return module->getModuleField(fieldIndex);
}

void setModuleField(uint32_t moduleFieldId, const Value &sourceValue) {
    uint16_t slotIndex = moduleFieldId >> 16;
    Module *module = (Module *)g_slots[slotIndex];
    uint16_t fieldIndex = moduleFieldId & 0xFFFF;
    module->setModuleField(fieldIndex, sourceValue);
}

bool isSyncIdle() {
    return g_syncState == SYNC_IDLE && g_syncGroupDepth == 0;
}

bool waitSync(const bool *slots, uint32_t timeoutMs) {
    uint32_t requestSeqs[NUM_SLOTS];
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        requestSeqs[slotIndex] = module ? module->syncRequestSeq.load() : 0;
    }

    uint32_t startTime = millis();
    while (true) {
        bool done = true;
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            Module *module = getModule(slotIndex);
            if (module && slots[slotIndex] && (int32_t)(module->syncDoneSeq - requestSeqs[slotIndex]) < 0) {
                done = false;
            }
        }
        if (done) {
            return true;
        }
        if (millis() - startTime >= timeoutMs) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void requestSync(const bool *slots) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && slots[slotIndex]) {
            module->syncRequestSeq++;
        }
    }
}

bool getModuleFieldYtHistory(uint32_t moduleFieldId, uint32_t endPosition, float *values, uint32_t count, uint32_t &position, float &period) {
    uint16_t slotIndex = moduleFieldId >> 16;
    Module *module = slotIndex < NUM_SLOTS ? getModule(slotIndex) : nullptr;
    if (!module) {
        return false;
    }
    uint16_t fieldIndex = moduleFieldId & 0xFFFF;
    return module->fieldStreams.getYtHistory(fieldIndex, endPosition, values, count, position, period);
}

} // namespace modules

////////////////////////////////////////////////////////////////////////////////

// the slots until the modules are created at boot
static Module g_noModule;

Module *g_slots[NUM_SLOTS] = { &g_noModule, &g_noModule, &g_noModule, &g_noModule, &g_noModule };

void getModuleSerialInfo(uint8_t slotIndex, char *serialStr) {
    uint32_t idw0 = g_slots[slotIndex]->idw0;
    uint32_t idw1 = g_slots[slotIndex]->idw1;
    uint32_t idw2 = g_slots[slotIndex]->idw2;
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
#if 1
    if (err) {
        *err = SCPI_ERROR_EXECUTION_ERROR;
    }
    return false;
#else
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

    g_slots[slotIndex]->idw0 = idw0;
    g_slots[slotIndex]->idw1 = idw1;
    g_slots[slotIndex]->idw2 = idw2;
    persist_conf::saveSerialNo(slotIndex);

    return true;
#endif
}

} // namespace eez
