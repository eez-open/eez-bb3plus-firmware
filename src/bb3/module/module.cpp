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
#include <bb3/platform/platform.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/history/history.h>
#include <bb3/power_channels.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/tracking/tracking.h>
#include <bb3/coupling/coupling.h>
#include <bb3/slot_types.h>
#include <bb3/tasks.h>

#include <bb3/scpi/scpi.h>
#include <bb3/scpi/registry.h>

#include <bb3/flow/flow.h>

#include <bb3/push/push.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>

#include <bb3-protocol.h>

#include "module.h"
#include "module-gui.h"
#include "module-bridge.h"
#include "module-scpi-client.h"

#if defined(EEZ_PLATFORM_SIMULATOR)
#include "module-bridge-local.h"
#include "module-slot-change.h"
#elif defined(EEZ_PLATFORM_CM5_RASPI)
#include "dib-bridge-spi.h"
#include "dib-bridge-usb.h"
#endif

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include <eez/gui/gui.h>

#if defined(__linux__)
#include <pthread.h>
#endif

namespace eez {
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

// the sequence number of the SYNC record, one more after each pulse
static uint32_t g_syncSeq;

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
    moduleFieldsCount = 0;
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

static ModuleBridge *getBridge(int slotIndex, const char *&bridgeName) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    bridgeName = "local";
    return &g_moduleBridgeLocal;
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    // SPI is the link of the DIB modules ("Links" in docs/module_protocol.md).
    // Test code, disabled: the module in slot 1 is reached over USB CDC. This
    // stays until there is a setting for the link of a slot.
    // if (slotIndex == 0) {
    //     bridgeName = "USB";
    //     return &g_dibBridgeUSB;
    // }
    bridgeName = "SPI";
    return &g_dibBridgeSPI;
#endif
}

// The module fields buffer and the dirty flags of the metadata, the values
// zero. The counts are 0 if an allocation failed.
static void allocModuleFields(Metadata *metadata, uint8_t *&fields, bool *&dirty, unsigned &size, unsigned &count) {
    size = 0;
    for (uint32_t i = 0; i < metadata->moduleFields.count; i++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[i];
        if (moduleField->offset + moduleField->size > size) {
            size = moduleField->offset + moduleField->size;
        }
    }
    count = metadata->moduleFields.count;

    fields = (uint8_t *)alloc(size > 0 ? size : 1, 0x2ab157c8);
    dirty = (bool *)alloc(count > 0 ? count * sizeof(bool) : 1, 0x5d3e81a4);
    if (!fields || !dirty) {
        size = 0;
        count = 0;
    }
    if (fields) {
        memset(fields, 0, size);
    }
    if (dirty) {
        memset(dirty, 0, count * sizeof(bool));
    }
}

void Module::boot() {
    if (moduleType == MODULE_TYPE_NONE) {
        return;
    }

    const char *bridgeName;
    comm.init(this, getBridge(slotIndex, bridgeName));
    start();
}

// id of the page with the name in the assets of a module, EEZ_PAGE_ID_NONE if
// none
static int findPageId(Assets *assets, const char *name) {
    Metadata *metadata = modules::getMetadata(assets);
    if (metadata) {
        for (uint32_t i = 0; i < metadata->pageNames.count; i++) {
            const char *pageName = metadata->pageNames[i];
            if (pageName && strcmp(pageName, name) == 0) {
                return (int)i + 1;
            }
        }
    }
    return EEZ_PAGE_ID_NONE;
}

// The pages every module has (BB3_MODULE_REQUIRED_PAGES in EEZ Studio, which
// doesn't build a module without them), with the end of the event text
// "Slot <n>: <module name> ..." of a module that lacks the page.
static const struct {
    const char *name;
    const char *failure;
} REQUIRED_PAGES[] = {
    { "slot_view_vert", "has no page slot_view_vert" },
    { "slot_view_horz", "has no page slot_view_horz" },
    { "slot_settings", "has no page slot_settings" }
};

// nullptr, or why a module with these assets can't be started
static const char *findMissingPage(Assets *assets) {
    for (auto &page : REQUIRED_PAGES) {
        if (findPageId(assets, page.name) == EEZ_PAGE_ID_NONE) {
            return page.failure;
        }
    }
    return nullptr;
}

// For a module that has not responded so far: from boot() (main thread,
// before the control, background and SCPI threads start) and from resync()
// (GUI thread, while the other threads run). It waits for the module, with the blocking exchanges of
// ModuleComm (the assets and the SCPI queries at boot). That is safe while the
// other threads run: tick() and the client thread don't touch the module until
// started is set, which is the last thing set, so nobody sees it half done.
void Module::start() {
    const char *bridgeName;
    ModuleBridge *bridge = getBridge(slotIndex, bridgeName);

    // bridge context stays from the previous try, the bridge has no way to
    // close it and it can't open its devices twice
    if (!comm.bridgeContext && bridge->is_firmware_installed(slotIndex, moduleType)) {
        comm.bridgeContext = bridge->init(slotIndex, moduleType);
    }

    Assets *moduleAssets = nullptr;
    AssetsRead read;
    if (comm.bridgeContext) {
        if (comm.slotInError) {
            comm.resync();
        }
        moduleAssets = comm.readAssets(read);
    }

    firmwareUpdateNeeded = read.isUpdateNeeded();
    setIdentity();

    // the channels and the serial number, from the module
    ScpiResult catalog;
    ScpiResult serialNumberResult;
    int serialNumberErr = SCPI_ERROR_HARDWARE_MISSING;
    const char *failure = nullptr;
    if (moduleAssets) {
        failure = queryAtStart(catalog, serialNumberResult, serialNumberErr);
        if (!failure) {
            failure = findMissingPage(moduleAssets);
        }
        if (failure) {
            // Not started with no channels: its outputs would be shown but
            // every command for them would fail (-224). Not started without a
            // page BB3+ shows for every module.
            free(moduleAssets);
            moduleAssets = nullptr;
        }
    } else if (comm.bridgeContext && !platform::isSafeMode()) {
        failure = getAssetsFailure(read);
    }

    // the slot is in error, Resync starts the module again
    startFailed = failure != nullptr;
    if (failure) {
        char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
        snprintf(text, sizeof(text), "Slot %d: %s %s", slotIndex + 1, moduleName, failure);
        event_queue::pushModuleEvent(event_queue::EVENT_TYPE_ERROR, text);
    }

    if (moduleAssets) {
        Metadata *metadata = modules::getMetadata(moduleAssets);

        // the profiles and the data logging tell the modules apart by this
        if (metadata->moduleType != MODULE_TYPE_NONE) {
            moduleType = metadata->moduleType;
        }

        // (moduleRevision is of the firmware, see setIdentity)
        firmwareMajorVersion = (uint8_t)(metadata->firmwareVersion >> 8);
        firmwareMinorVersion = (uint8_t)(metadata->firmwareVersion & 0xFF);

        allocModuleFields(metadata, moduleFields, moduleFieldsDirty, moduleFieldsSize, moduleFieldsCount);
        moduleFieldsKnown.assign(moduleFieldsCount, false);

        moduleName = (const char *)metadata->moduleName;
        moduleBrand = (const char *)metadata->moduleBrand;

        uint32_t numModuleChannels = (uint32_t)catalog.count();

        std::string serialNumberText;
        if (!serialNumberErr && serialNumberResult.getText(0, serialNumberText)) {
            stringCopy(serialNumber, sizeof(serialNumber), serialNumberText.c_str());
        } else {
            serialNumber[0] = 0;
        }

        channels = (ModuleChannel **)alloc(numModuleChannels * sizeof(ModuleChannel *), 0x12acde1f);

        for (uint32_t i = 0; i < numModuleChannels; i++) {
            int type = BB3_CHANNEL_TYPE_POWER;
            catalog.getInt(i, type);
            channels[i] = new ModuleChannel((bb3_channel_type_t)type, slotIndex, i);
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

        labels_and_colors::onModuleChannelsCreated(slotIndex);

        fieldStreams.init(this, slotIndex, metadata);
        traces.init(slotIndex, metadata);

        moduleAssets->reserved = slotIndex;

        assets = moduleAssets;
        comm.assetsCrc32 = read.crc32;

        registerScpiCommands();

        initProfileVariables();

        eez::flow::start(assets);

        setTestResult(comm.slotInError ? TEST_FAILED : TEST_OK);
        started = true;

        client.start(this);

        if (g_isBooted) {
            // at boot it is done by resetState(); not with resetConfiguration(),
            // in the GUI thread it would wait for the module
            postReset(this);
        }
    } else if (startFailed) {
        // PAGE_ID_SLOT_ERROR with Resync
        setTestResult(TEST_FAILED);
    } else {
        // not an error slot, so it shows PAGE_ID_SLOT_NO_FIRMWARE
        setTestResult(TEST_SKIPPED);
        if (firmwareUpdateNeeded) {
            char text[96];
            snprintf(text, sizeof(text), "Slot %d: %s needs a firmware update", slotIndex + 1, moduleName);
            event_queue::pushModuleEvent(event_queue::EVENT_TYPE_ERROR, text);
        }
    }

    startCount++;

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        logBoot(bridgeName, comm.bridgeContext != nullptr);
        if (assets && DebugLogEnabled(debug_log::LEVEL_MODULE)) {
            logAssetsMetadata();
            logChannels();
        }
    }
}

// SYSTem:CHANnel:CATalog? and SYSTem:SNO? (runtime commands), before the
// module is started. Returns nullptr, or why the module can't be started (the
// end of the event text "Slot <n>: <module name> ..."). A module without a
// unique ID has no serial number (serialNumberErr is not 0).
const char *Module::queryAtStart(ScpiResult &catalog, ScpiResult &serialNumberResult, int &serialNumberErr) {
    int err = queryAtBoot(comm, BB3_RUNTIME_COMMAND_CHANNEL_CATALOG, catalog);
    if (err) {
        comm.reportError("error", "SYSTem:CHANnel:CATalog? failed, error %d", err);
        return err == SCPI_ERROR_HARDWARE_ERROR ? "doesn't respond" : "sent no channels";
    }

    // a type BB3+ doesn't know: the module channel indexes don't allow to
    // leave a channel out
    for (size_t i = 0; i < catalog.count(); i++) {
        int type;
        if (!catalog.getInt(i, type) || type < BB3_CHANNEL_TYPE_POWER || type > BB3_CHANNEL_TYPE_TEMPERATURE) {
            comm.reportError("error", "SYSTem:CHANnel:CATalog? invalid type of the channel %d", (int)i + 1);
            return "has an unknown channel";
        }
    }

    // an error answer only leaves the serial number out
    serialNumberErr = queryAtBoot(comm, BB3_RUNTIME_COMMAND_SNO, serialNumberResult);
    if (serialNumberErr && serialNumberErr != SCPI_ERROR_HARDWARE_MISSING) {
        comm.reportError("error", "SYSTem:SNO? failed, error %d", serialNumberErr);
        if (serialNumberErr == SCPI_ERROR_HARDWARE_ERROR) {
            return "doesn't respond";
        }
    }

    return nullptr;
}

// The bridge found the firmware, but readAssets gave no assets. Returns why the
// module can't be started (the end of the event text "Slot <n>: <module name>
// ..."), nullptr for a firmware for another BB3+ (firmwareUpdateNeeded): the
// slot shows "Update needed".
const char *Module::getAssetsFailure(const AssetsRead &read) {
    if (firmwareUpdateNeeded) {
        return nullptr;
    }
    if (!read.received) {
        // the description comes in the first frame of the assets
        return read.hasFirmwareInfo ? "sent no assets" : "doesn't respond";
    }
    // loadExternalAssets failed
    return "sent invalid assets";
}

void Module::setIdentity() {
    system_update::FirmwareInfo info;
    if (!comm.getFirmwareInfo(info)) {
        return;
    }

    // the profiles tell the modules apart by the type
    if (info.moduleType != MODULE_TYPE_NONE) {
        moduleType = info.moduleType;
    }
    // not the one of the assets: a module can have a firmware image for each
    // hardware revision, all with the same assets
    moduleRevision = info.moduleRevision;
    firmwareMajorVersion = (uint8_t)(info.firmwareVersion >> 8);
    firmwareMinorVersion = (uint8_t)(info.firmwareVersion & 0xFF);
    stringCopy(moduleNameBuffer, sizeof(moduleNameBuffer), info.name.c_str());
    moduleName = moduleNameBuffer;
    stringCopy(moduleBrandBuffer, sizeof(moduleBrandBuffer), info.brand.c_str());
    moduleBrand = moduleBrandBuffer;

    // also for a module that is not started
    labels_and_colors::onModuleNameChanged(slotIndex);
}

bool isFirmwareUpdateNeeded() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = g_slots[slotIndex];
        if (module && module->enabled && module->firmwareUpdateNeeded) {
            return true;
        }
    }
    return false;
}

void Module::registerScpiCommands() {
    Metadata *metadata = getMetadata();
    // also without commands of its own: every module answers the runtime
    // commands (INITiate, *STB?, ...)
    scpiTransport.maxMessageSize = metadata->scpiMaxMessageSize;
    if (metadata->scpiCommands.count > 0) {
        eez::scpi::registerModuleCommands(slotIndex, metadata);
    } else {
        // the module had commands before a reload
        eez::scpi::unregisterModuleCommands(slotIndex);
    }
}

ModuleScpiTransport *getScpiTransport(int slotIndex) {
    // the module commands are registered in Module::start and again in
    // Module::tick after a resync of the slot in error
    Module *module = getModule(slotIndex);
    if (!module || !module->canTalk()) {
        return nullptr;
    }
    return &module->scpiTransport;
}

void Module::resync(bool checkAssets) {
    if (moduleType == MODULE_TYPE_NONE) {
        return;
    }

    // the firmware is updated (or a reload check runs), resumeLink resyncs
    if (linkStopRequested || linkStopped || reloadCheckRunning) {
        return;
    }

    // called from the GUI thread
    if (!started) {
#if defined(EEZ_PLATFORM_SIMULATOR)
        // firmware is programmed by changing the module type in slot_types.txt
        uint16_t storedModuleType;
        if (readSlotModuleType(slotIndex, storedModuleType) && modules::isPlaceFree(slotIndex, storedModuleType)) {
            moduleType = storedModuleType;
        }
#endif
        start();
        return;
    }

    // a module in error can have another firmware now (e.g. flashed over SWD):
    // its assets are checked first, then it is resynced
    if (checkAssets && comm.slotInError && comm.bridgeContext) {
        startReloadCheck(false);
        return;
    }

    // the reset is done in tick() (control thread)
    if (comm.bridgeContext) {
        comm.resyncRequested = true;
    }
}

void Module::initChannels() {
    if (!enabled || !started) {
        return;
    }
    setTestResult(comm.slotInError || flowError ? TEST_FAILED : TEST_OK);
}

void Module::tick() {
    if (linkStopRequested) {
        doStopLink();
        return;
    }

    if (!started || linkStopped) {
        return;
    }

    if (comm.resyncRequested.exchange(false) && comm.slotInError) {
        // if communication fails again the slot is declared in error again
        comm.resync();
        clearPendingActions();
        inhibitSent = 0xFF;
        couplingRoleSent = 0xFF;
        couplingTypeSent = 0xFF;
        dateTimeRequested = true;
        fieldStreams.resetSentState();
        setTestResult(TEST_OK);
        if (flowError.exchange(false) && assets) {
            flowRestartPending = true;
        }
        if (assets) {
            registerScpiCommands();
        }
    }

    if (flowErrorResetDone.exchange(false) && flowError && !comm.slotInError) {
        comm.setSlotInError();
    }

    // exchange frames continuously, even without queued records, so the
    // module can send its records (with variable frame size bridge only
    // received frames are handled if there are no queued records)
    if (comm.bridgeContext) {
        comm.tick();
        comm.checkUnansweredRequests();
        comm.updateRxRates();
    }

    // the status and the events the client thread received
    client.tick();
}

// Control thread: after the exchange in progress the slot is put in error and
// the devices of the link are closed. A module that was not started
// exchanges nothing, but its bridge can have the devices open.
void Module::doStopLink() {
    if (started) {
        if (!comm.finishExchange()) {
            client.tick();
            return;
        }
        if (!comm.slotInError) {
            comm.setSlotInError();
        }
    }

    if (comm.bridge && comm.bridge->close && comm.bridgeContext) {
        comm.bridge->close(comm.bridgeContext);
    }

    linkStopped = true;
    linkStopRequested = false;
}

bool Module::stopLink(uint32_t timeoutMs) {
    if (moduleType == MODULE_TYPE_NONE) {
        return true;
    }

    linkStopRequested = true;
    wakeUpControlThread();

    uint32_t startTime = millis();
    while (!linkStopped) {
        if (millis() - startTime >= timeoutMs) {
            linkStopRequested = false;
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

void Module::resumeLink() {
    if (!linkStopped) {
        return;
    }

    linkStopped = false;

    // Module::tick resyncs a started module, the slot is in error
    if (started) {
        comm.resyncRequested = true;
        wakeUpControlThread();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Reload

// how long the control thread has to stop the link of the module
static const uint32_t RELOAD_STOP_LINK_TIMEOUT_MS = 2000;
// how long the GUI thread has to replace the assets
static const uint32_t RELOAD_GUI_TIMEOUT_MS = 10000;
// What a reload replaced is freed no sooner than this: a thread can have taken
// the metadata (or a buffer) of the module just before the reload.
static const uint32_t RETIRED_FREE_DELAY_MS = 10000;

struct RetiredModuleData {
    // the module taken out of its slot (Module::retire), nullptr for a reload
    Module *module;
    Assets *assets;
    uint8_t *moduleFields;
    bool *moduleFieldsDirty;
    FieldStream *streams;
    Module::ProfileVariable *profileVariables;
    // the SCPI tables of the contexts that haven't switched to the new one yet
    std::weak_ptr<const scpi::ModuleScpi> scpi;
    uint32_t time;
};

// GUI thread
static std::vector<RetiredModuleData> g_retiredModuleData;

Module::ReloadResult Module::reloadIfAssetsChanged(bool force, uint32_t retryTimeoutMs) {
    Assets *newAssets = nullptr;
    AssetsRead read;
    uint32_t startTime = millis();
    for (;;) {
        newAssets = comm.readAssets(read);
        if (read.received || read.isUpdateNeeded() || millis() - startTime >= retryTimeoutMs) {
            break;
        }
        sleepMs(500);
    }

    // a firmware for another BB3+ (no assets)
    if (read.isUpdateNeeded()) {
        return RELOAD_RESTART_NEEDED;
    }

    if (!read.received) {
        return RELOAD_NO_RESPONSE;
    }

    // comm.assetsCrc32 is the one of the assets in use until reload()
    uint32_t newCrc32 = read.crc32;
    if (newCrc32 == comm.assetsCrc32 && !force) {
        if (newAssets) {
            free(newAssets);
        }
        return RELOAD_SAME;
    }

    // the safe mode, assets that can't be loaded
    if (!newAssets) {
        return RELOAD_RESTART_NEEDED;
    }

    // the restart reports the page the new assets lack
    if (findMissingPage(newAssets)) {
        free(newAssets);
        return RELOAD_RESTART_NEEDED;
    }

    // the same type and the same channels: the power channel indexes, the
    // labels and colors and the profiles stay
    Metadata *metadata = modules::getMetadata(newAssets);
    bool sameModule = metadata->moduleType == MODULE_TYPE_NONE || metadata->moduleType == moduleType;
    if (sameModule) {
        ScpiResult catalog;
        int err = queryAtBoot(comm, BB3_RUNTIME_COMMAND_CHANNEL_CATALOG, catalog);
        if (err) {
            free(newAssets);
            return RELOAD_NO_RESPONSE;
        }
        sameModule = catalog.count() == numChannels;
        for (size_t i = 0; sameModule && i < catalog.count(); i++) {
            int type;
            sameModule = catalog.getInt(i, type) && type == (int)channels[i]->channelType;
        }
    }
    if (!sameModule) {
        free(newAssets);
        return RELOAD_RESTART_NEEDED;
    }

    uint32_t startCountBefore = startCount;
    {
        std::lock_guard<std::mutex> lock(reloadMutex);
        reloadAssets = newAssets;
        reloadAssetsCrc32 = newCrc32;
        reloadPending = true;
    }

    startTime = millis();
    while (startCount == startCountBefore) {
        if (millis() - startTime >= RELOAD_GUI_TIMEOUT_MS) {
            // taken back if the GUI thread hasn't started the reload
            std::lock_guard<std::mutex> lock(reloadMutex);
            if (reloadPending) {
                reloadPending = false;
                reloadAssets = nullptr;
                free(newAssets);
                comm.reportError("error", "Reload: the GUI thread didn't replace the assets");
                return RELOAD_RESTART_NEEDED;
            }
        }
        sleepMs(5);
    }

    return RELOAD_DONE;
}

bool Module::startReloadCheck(bool force) {
    if (reloadCheckRunning.exchange(true)) {
        return false;
    }

    std::thread([this, force] {
#if defined(__linux__)
        // shown by profilers, debuggers and top -H
        pthread_setname_np(pthread_self(), "module-reload");
#endif
        ReloadResult result = RELOAD_NO_RESPONSE;
        if (stopLink(RELOAD_STOP_LINK_TIMEOUT_MS)) {
            result = reloadIfAssetsChanged(force, 0);
        }

        if (result == RELOAD_RESTART_NEEDED) {
            // the link stays stopped: the module fields of the new firmware
            // don't match the ones BB3+ knows
            char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
            snprintf(text, sizeof(text), "Slot %d: restart BB3+ to use the new firmware", slotIndex + 1);
            event_queue::pushModuleEvent(event_queue::EVENT_TYPE_WARNING, text);
        } else {
            if (result == RELOAD_DONE) {
                char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
                snprintf(text, sizeof(text), "Slot %d: pages and settings of the new firmware loaded", slotIndex + 1);
                event_queue::pushModuleEvent(event_queue::EVENT_TYPE_INFO, text);
            }
            if (linkStopped) {
                resumeLink();
            } else {
                // the link didn't stop: only the resync
                comm.resyncRequested = true;
                wakeUpControlThread();
            }
        }

        reloadCheckRunning = false;
    }).detach();

    return true;
}

void Module::reload() {
    Assets *newAssets;
    uint32_t newCrc32;
    {
        std::lock_guard<std::mutex> lock(reloadMutex);
        newAssets = reloadAssets;
        newCrc32 = reloadAssetsCrc32;
        reloadAssets = nullptr;
        reloadPending = false;
    }
    if (!newAssets) {
        return;
    }

    Metadata *metadata = modules::getMetadata(newAssets);
    Assets *oldAssets = assets;
    Metadata *oldMetadata = getMetadata();

    RetiredModuleData retired = {};
    retired.assets = oldAssets;
    retired.scpi = scpi::getModuleScpi(slotIndex);
    retired.time = millis();

    // the other threads see a module that is not started until the end
    started = false;

    // the queued actions are of the old assets
    clearPendingActions();

    // The pages of the old assets and their flow states (deleted at the next
    // flow tick). The settings page of the module is replaced by the one of the
    // new assets (DeviceAppContext::tickSlotSettingsPage).
    gui::g_deviceAppContext.closeExternalPages(oldAssets);
    flow::stop(oldAssets);
    forgetExternalAssets(oldAssets);

    // The new module fields, with the values of the old fields of the same
    // name, type and size until the module sends them (it sends all the
    // fields after the assets).
    uint8_t *newFields;
    bool *newDirty;
    unsigned newSize;
    unsigned newCount;
    allocModuleFields(metadata, newFields, newDirty, newSize, newCount);
    {
        std::lock_guard<std::mutex> lock(moduleFieldsMutex);
        if (oldMetadata && newFields) {
            for (unsigned i = 0; i < newCount; i++) {
                ModuleFieldMetadata *newField = metadata->moduleFields[i];
                for (uint32_t j = 0; j < oldMetadata->moduleFields.count; j++) {
                    ModuleFieldMetadata *oldField = oldMetadata->moduleFields[j];
                    if (oldField->valueType == newField->valueType && oldField->size == newField->size &&
                        strcmp((const char *)oldField->name, (const char *)newField->name) == 0) {
                        const uint8_t *oldValue = fieldValueLocked((int)j, oldField);
                        if (oldValue) {
                            memcpy(newFields + newField->offset, oldValue, newField->size);
                        }
                        break;
                    }
                }
            }
        }

        retired.moduleFields = moduleFields;
        retired.moduleFieldsDirty = moduleFieldsDirty;
        moduleFields = newFields;
        moduleFieldsDirty = newDirty;
        moduleFieldsSize = newSize;
        moduleFieldsCount = newCount;
        moduleFieldsKnown.assign(newCount, false);
        assets = newAssets;
    }

    retired.streams = fieldStreams.init(this, slotIndex, metadata);
    traces.init(slotIndex, metadata);

    retired.profileVariables = profileVariables;
    profileVariables = nullptr;
    numProfileVariables = 0;

    // the one of the firmware as in setIdentity, the description came with the
    // new assets
    system_update::FirmwareInfo info;
    if (comm.getFirmwareInfo(info)) {
        moduleRevision = info.moduleRevision;
    }
    firmwareMajorVersion = (uint8_t)(metadata->firmwareVersion >> 8);
    firmwareMinorVersion = (uint8_t)(metadata->firmwareVersion & 0xFF);
    moduleName = (const char *)metadata->moduleName;
    moduleBrand = (const char *)metadata->moduleBrand;

    newAssets->reserved = slotIndex;
    comm.assetsCrc32 = newCrc32;

    registerScpiCommands();
    initProfileVariables();
    eez::flow::start(assets);

    // the widget states of the slot views are of the old pages
    gui::refreshScreen();

    push::onModuleReloaded(slotIndex);

    g_retiredModuleData.push_back(retired);

    started = true;
    startCount++;

    DebugLogInfo(debug_log::LEVEL_BASIC, "module", "slot %d: assets reloaded, firmware %d.%d", slotIndex + 1,
        (int)firmwareMajorVersion, (int)firmwareMinorVersion);
    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        logAssetsMetadata();
    }
}

void Module::retire() {
    started = false;
    startCount++;

    clearPendingActions();
    eez::scpi::unregisterModuleCommands(slotIndex);

    if (assets) {
        gui::g_deviceAppContext.closeExternalPages(assets);
        flow::stop(assets);
        forgetExternalAssets(assets);
    }
    push::onModuleReloaded(slotIndex);

    RetiredModuleData retired = {};
    retired.module = this;
    retired.assets = assets;
    retired.moduleFields = moduleFields;
    retired.moduleFieldsDirty = moduleFieldsDirty;
    retired.streams = fieldStreams.release();
    retired.profileVariables = profileVariables;
    retired.time = millis();
    g_retiredModuleData.push_back(retired);
}

void reloadPendingModules() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && module->reloadPending) {
            module->reload();
        }
    }
}

void freeRetiredModuleData() {
    for (size_t i = 0; i < g_retiredModuleData.size();) {
        RetiredModuleData &retired = g_retiredModuleData[i];
        if (millis() - retired.time < RETIRED_FREE_DELAY_MS || !retired.scpi.expired() ||
            (retired.assets && isAssetsUsedByFlowState(retired.assets))) {
            i++;
            continue;
        }

        if (retired.module) {
            retired.module->comm.free();
        }
        if (retired.assets) {
            free(retired.assets);
        }
        if (retired.moduleFields) {
            free(retired.moduleFields);
        }
        if (retired.moduleFieldsDirty) {
            free(retired.moduleFieldsDirty);
        }
        if (retired.streams) {
            free(retired.streams);
        }
        if (retired.profileVariables) {
            free(retired.profileVariables);
        }
        DebugLogInfo(debug_log::LEVEL_BASIC, "module",
                     retired.module ? "the data of the removed module are freed"
                                    : "the assets replaced by a reload are freed");

        g_retiredModuleData.erase(g_retiredModuleData.begin() + i);
    }
}

int Module::findPage(const char *name) {
    if (!assets) {
        return EEZ_PAGE_ID_NONE;
    }

    int pageId = findPageId(assets, name);
    return pageId != EEZ_PAGE_ID_NONE ? getExternalAssetsPageId(assets, pageId) : EEZ_PAGE_ID_NONE;
}

// Module pages: slot_view_vert (vertical layouts), slot_view_horz (horizontal
// layouts), slot_view_max (max layout, slot_view_vert if not defined) and
// slot_settings. A started module has the ones of REQUIRED_PAGES.
int Module::getSlotView() {
    if (moduleType == MODULE_TYPE_NONE) {
        return PAGE_ID_SLOT_NOT_INSTALLED;
    }

    if (!started) {
        return PAGE_ID_SLOT_NO_FIRMWARE;
    }

    // the follower of a coupling: the module's slot_view_coupled or "Coupled
    // with CHn"
    if (coupling::isFollower(slotIndex)) {
        int pageId = findPage("slot_view_coupled");
        return pageId != EEZ_PAGE_ID_NONE ? pageId : PAGE_ID_SLOT_COUPLED;
    }

    if (persist_conf::getSlotViewConfigurationLayout() == SLOT_VIEW_CONFIGURATION_LAYOUT_MAX) {
        int pageId = findPage("slot_view_max");
        if (pageId != EEZ_PAGE_ID_NONE) {
            return pageId;
        }
        return findPage("slot_view_vert");
    }

    if (persist_conf::isVerticalSlotViewConfiguration()) {
        return findPage("slot_view_vert");
    }

    return findPage("slot_view_horz");
}

int Module::getSlotSettingsPageId() {
    return findPage("slot_settings");
}

int Module::getLabelsAndColorsPageId() {
    if (moduleType == MODULE_TYPE_NONE) {
        return EEZ_PAGE_ID_NONE;
    }

    if (getTestResult() == TEST_OK) {
        int pageId = findPage("slot_labels_and_colors");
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

    if (isControlThread()) {
        postReset(this);
    } else {
        resetModule();
    }
}

void Module::resetModule() {
    ScpiClient(slotIndex).command(BB3_RUNTIME_COMMAND_RST);
    client.requestRefresh();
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

void updateFlowsAfterError() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (!module) {
            continue;
        }
        if (module->flowStopPending) {
            module->stopFlowAfterError();
        }
        if (module->flowRestartPending.exchange(false) && module->assets) {
            flow::start(module->assets);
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

    // The open module pages would create the flow states again. Its settings
    // page is replaced by the slot settings page, which has resync.
    gui::g_deviceAppContext.closeExternalPages(assets);

    flow::stop(assets);

    char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
    snprintf(text, sizeof(text), "Slot %d flow error: ", slotIndex + 1);
    stringAppendString(text, sizeof(text), flowErrorMessage);
    event_queue::pushModuleEvent(event_queue::EVENT_TYPE_ERROR, text);

    client.post([this] {
        resetAfterFlowError();
    });
}

// The module thread: *RST, so nothing the stopped flow set stays active, e.g.
// an output it turned on. The module fields queued before go out before it.
// Then sync, the DCP405+ applies the output enable at the sync pulse, and
// tick() puts the slot in error.
void Module::resetAfterFlowError() {
    int err = ScpiClient(slotIndex).command(BB3_RUNTIME_COMMAND_RST);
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

static void startSync(const bool *slots);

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
        // the leader and the follower of a coupling apply their changes at the
        // same pulse
        coupling::addPartnerSlots(slots);
        startSync(slots);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Profile: the persistent module fields and the persistent global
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
    return (moduleField->flags & BB3_FIELD_FLAG_PERSISTENT) && moduleField->size >= 1 && moduleField->size <= 2 * sizeof(uint32_t);
}

// slots (uint32_t) of ModuleProfileParameters::fieldValues a field takes
static int profileFieldSlots(ModuleFieldMetadata *moduleField) {
    return (moduleField->size + sizeof(uint32_t) - 1) / sizeof(uint32_t);
}

// Value of a field from its raw bytes (little endian, of the field type); a
// float field with a resolution gets its decimals (FLOAT_OPTIONS_FIXED_DECIMALS)
static Value rawToValue(uint16_t valueType, uint16_t unit, float resolution, const uint8_t *raw) {
    uint16_t options = resolution > 0 ? FLOAT_OPTIONS_SET_NUM_FIXED_DECIMALS(getPrecisionDecimals(resolution)) : 0;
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
    case VALUE_TYPE_FLOAT: { float v; memcpy(&v, raw, sizeof(v)); return Value(v, (Unit)unit, options); }
    case VALUE_TYPE_DOUBLE: { double v; memcpy(&v, raw, sizeof(v)); Value value(v, VALUE_TYPE_DOUBLE); value.unit = (uint8_t)unit; value.options = options; return value; }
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
    Value value = rawToValue(valueType, UNIT_NONE, 0, raw);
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
// place (as DATA_OPERATION_SCROLL_SET_POSITION does).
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

    Metadata *metadata = getMetadata();
    {
        std::lock_guard<std::mutex> lock(moduleFieldsMutex);
        for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
            ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
            if (isProfileField(moduleField) && parameters->numFieldSlots + profileFieldSlots(moduleField) <= MAX_PROFILE_FIELDS) {
                uint32_t *slots = &parameters->fieldValues[parameters->numFieldSlots];
                memset(slots, 0, profileFieldSlots(moduleField) * sizeof(uint32_t));
                const uint8_t *value = fieldValueLocked((int)fieldIndex, moduleField);
                if (value) {
                    memcpy(slots, value, moduleField->size);
                }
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

    Metadata *metadata = getMetadata();
    std::lock_guard<std::mutex> lock(moduleFieldsMutex);
    int profileFieldIndex = 0;
    int slot = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count && profileFieldIndex < parameters->numFields; fieldIndex++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
        if (isProfileField(moduleField)) {
            uint8_t *value = fieldValueLocked((int)fieldIndex, moduleField);
            if (value) {
                memcpy(value, &parameters->fieldValues[slot], moduleField->size);
                moduleFieldsDirty[fieldIndex] = true;
            }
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

    Metadata *metadata = getMetadata();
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
    Metadata *metadata = getMetadata();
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
                const uint8_t *value = fieldValueLocked((int)fieldIndex, moduleField);
                if (value) {
                    memcpy(slots, value, moduleField->size);
                }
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
        comm.queueRecord(BB3_RECORD_TAG_DATETIME, &now, sizeof(now));
    }
}

void Module::queueFields() {
    uint8_t inhibited = g_inhibited ? 1 : 0;
    if (inhibited != inhibitSent) {
        inhibitSent = inhibited;
        comm.queueRecord(BB3_RECORD_TAG_INHIBIT, &inhibited, sizeof(inhibited));
    }

    if (allOutputsOffPending.exchange(false)) {
        comm.queueRecord(BB3_RECORD_TAG_ALL_OUTPUTS_OFF, nullptr, 0);
    }

    uint8_t coupling[2] = { couplingRole, couplingType };
    if (coupling[0] != couplingRoleSent || coupling[1] != couplingTypeSent) {
        couplingRoleSent = coupling[0];
        couplingTypeSent = coupling[1];
        couplingRoleAck = 0xFF;
        comm.queueRecord(BB3_RECORD_TAG_COUPLING, coupling, sizeof(coupling));
    }

    queueDateTime();

    if (assets) {
        fieldStreams.queueFields();
    }

    // The module actions queued until now, before the module fields: a field
    // the page set before the action is dirty by now (or already sent), so
    // the module applies it before it runs the action.
    PendingAction actions[MAX_PENDING_ACTIONS];
    unsigned numActions;
    {
        std::lock_guard<std::mutex> lock(actionsMutex);
        numActions = numPendingActions;
        memcpy(actions, pendingActions, numActions * sizeof(PendingAction));
        numPendingActions = 0;
    }

    // the module fields before the SCPI request: the module applies the
    // fields set before a command (e.g. a profile recall, then OUTP OFF)
    // before the command
    queueModuleFields();

    for (unsigned i = 0; i < numActions; i++) {
        uint8_t record[BB3_ACTION_RECORD_SIZE];
        memcpy(record, &actions[i].action, sizeof(uint16_t));
        memcpy(record + sizeof(uint16_t), &actions[i].index, sizeof(int32_t));
        comm.queueRecord(BB3_RECORD_TAG_ACTION, record, sizeof(record));
    }

    scpiTransport.queueChunk(comm);
}

void Module::queueAction(uint16_t action, int32_t index) {
    if (!canTalk()) {
        return;
    }

    bool queued = false;
    {
        std::lock_guard<std::mutex> lock(actionsMutex);
        if (numPendingActions < MAX_PENDING_ACTIONS) {
            pendingActions[numPendingActions].action = action;
            pendingActions[numPendingActions].index = index;
            numPendingActions++;
            queued = true;
        }
    }

    Metadata *metadata = getMetadata();
    const char *name = metadata && action < metadata->actionNames.count ? (const char *)metadata->actionNames[action] : "?";
    if (!queued) {
        reportModuleError(slotIndex, "module action %s not sent: %u actions are waiting", name, MAX_PENDING_ACTIONS);
        return;
    }
    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        debug_log::message(debug_log::LEVEL_MODULE, "module", "info", slotIndex, "action %s, index %d", name, (int)index);
    }

    wakeUpControlThread();
}

void Module::clearPendingActions() {
    std::lock_guard<std::mutex> lock(actionsMutex);
    numPendingActions = 0;
}

void Module::queueModuleFields() {
    if (!assets || !moduleFields || !moduleFieldsDirty) {
        return;
    }

    Metadata *metadata = getMetadata();
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

        // copy the value under the lock and queue it outside of it: queueRecord
        // can wait for the frames in the queue to be sent (closeFrame calls
        // ModuleComm::tick), and a module field received there
        // (onModuleFieldReceived) locks the mutex too
        uint8_t value[sizeof(uint64_t)];
        {
            std::lock_guard<std::mutex> lock(moduleFieldsMutex);
            const uint8_t *fieldValue = fieldValueLocked((int)fieldIndex, moduleField);
            if (!fieldValue || !moduleFieldsDirty[fieldIndex] || moduleField->size > sizeof(value)) {
                continue;
            }
            moduleFieldsDirty[fieldIndex] = false;
            memcpy(value, fieldValue, moduleField->size);
        }

        comm.queueRecord(BB3_RECORD_TAG_MODULE_FIELD(fieldIndex), value, moduleField->size);
    }
}

int Module::findModuleField(const char *name) {
    if (!assets) {
        return -1;
    }

    Metadata *metadata = getMetadata();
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

    Metadata *metadata = getMetadata();
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->moduleFields.count) {
        modules::reportModuleError(slotIndex, "getModuleField: invalid field index %d (num module fields: %d)",
            fieldIndex, (int)metadata->moduleFields.count);
        return Value();
    }

    ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

    if (isSupportedFieldType(moduleField->valueType) && moduleField->size <= sizeof(uint64_t)) {
        uint8_t raw[sizeof(uint64_t)] = {};
        {
            std::lock_guard<std::mutex> lock(moduleFieldsMutex);
            const uint8_t *value = fieldValueLocked(fieldIndex, moduleField);
            if (value) {
                memcpy(raw, value, moduleField->size);
            }
        }
        return rawToValue(moduleField->valueType, moduleField->unit, moduleField->resolution, raw);
    }

    modules::reportModuleError(slotIndex, "getModuleField: field %d (%s), unsupported value type %d",
        fieldIndex, (const char *)moduleField->name, (int)moduleField->valueType);
    return Value();
}

Value Module::getModuleFieldValue(ModuleFieldMetadata *moduleField, const uint8_t *raw) {
    return rawToValue(moduleField->valueType, moduleField->unit, moduleField->resolution, raw);
}

float Module::getFieldStreamsFieldValue(int fieldIndex) {
    return getModuleField(fieldIndex).toFloat();
}

bool Module::isModuleFieldKnown(int fieldIndex) {
    std::lock_guard<std::mutex> lock(moduleFieldsMutex);
    return fieldIndex >= 0 && (size_t)fieldIndex < moduleFieldsKnown.size() && moduleFieldsKnown[fieldIndex];
}

void Module::requestFieldStream(uint16_t fieldIndex, uint8_t generation, float period) {
    bb3_field_stream_record_t record;
    record.field_index = fieldIndex;
    record.generation = generation;
    record.reserved = 0;
    record.period = period;
    comm.queueRecord(BB3_RECORD_TAG_FIELD_STREAM, &record, sizeof(record));
    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        debug_log::message(debug_log::LEVEL_MODULE, "module", nullptr, slotIndex, "stream of %s, period %g s",
                           (const char *)getMetadata()->moduleFields[fieldIndex]->name, period);
    }
}

void Module::setModuleField(int fieldIndex, const Value &sourceValue) {
    if (!assets) {
        modules::reportModuleError(slotIndex, "setModuleField: no assets");
        return;
    }

    Metadata *metadata = getMetadata();
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->moduleFields.count) {
        modules::reportModuleError(slotIndex, "setModuleField: invalid field index %d (num module fields: %d)",
            fieldIndex, (int)metadata->moduleFields.count);
        return;
    }

    ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

    uint8_t raw[sizeof(uint64_t)];
    if (moduleField->size <= sizeof(raw) && valueToRaw(moduleField->valueType, sourceValue, raw)) {
        {
            std::lock_guard<std::mutex> lock(moduleFieldsMutex);
            uint8_t *value = fieldValueLocked(fieldIndex, moduleField);
            if (!value) {
                return;
            }
            memcpy(value, raw, moduleField->size);
            moduleFieldsDirty[fieldIndex] = true;
            moduleFieldsKnown[fieldIndex] = true;
        }
        history::onModuleField(slotIndex, fieldIndex);
        // the module sends back only a value it changes: a coupling field set
        // here goes to the partner here
        if (getCouplingDirection(moduleField) == COUPLING_WRITE) {
            copyCouplingField(moduleField, raw, moduleField->size);
        }
        return;
    }

    modules::reportModuleError(slotIndex, "setModuleField: field %d (%s), unsupported value type %d",
        fieldIndex, (const char *)moduleField->name, (int)moduleField->valueType);
}

void Module::onModuleFieldReceived(uint16_t tag, uint8_t *value, uint32_t valueLength) {
    if (!assets) {
        modules::reportModuleError(slotIndex, "onModuleFieldReceived: no assets");
        return;
    }

    int fieldIndex = tag - BB3_RECORD_TAG_MODULE_FIELD_START;
    Metadata *metadata = getMetadata();
    if (fieldIndex < 0 || fieldIndex >= (int)metadata->moduleFields.count) {
        modules::reportModuleError(slotIndex, "onModuleFieldReceived: invalid tag %d, field index %d (num module fields: %d)",
            (int)tag, fieldIndex, (int)metadata->moduleFields.count);
        return;
    }

    ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];

    if (moduleField->size != valueLength) {
        modules::reportModuleError(slotIndex, "onModuleFieldReceived: field %d (%s), invalid value length %u (expected %u)",
            fieldIndex, (const char *)moduleField->name, (unsigned)valueLength, (unsigned)moduleField->size);
        return;
    }

    if (isSupportedFieldType(moduleField->valueType)) {
        // a coupling field of a coupled pair: copied to the partner from the
        // module that writes it; what the other one sends back is not stored,
        // the copy BB3+ keeps is the value of the writer (the module can send
        // a value it had before it got the new one)
        CouplingDirection direction = getCouplingDirection(moduleField);
        if (direction == COUPLING_READ) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(moduleFieldsMutex);
            uint8_t *fieldValue = fieldValueLocked(fieldIndex, moduleField);
            // value set by setModuleField and not yet sent wins over the received one
            if (fieldValue && !moduleFieldsDirty[fieldIndex]) {
                memcpy(fieldValue, value, valueLength);
            }
            if (fieldValue) {
                moduleFieldsKnown[fieldIndex] = true;
            }
        }
        history::onModuleField(slotIndex, fieldIndex);
        if (direction == COUPLING_WRITE) {
            copyCouplingField(moduleField, value, valueLength);
        }
        return;
    }

    modules::reportModuleError(slotIndex, "onModuleFieldReceived: field %d (%s), unsupported value type %d",
        fieldIndex, (const char *)moduleField->name, (int)moduleField->valueType);
}

void Module::onTraceDataReceived(const uint8_t *value, uint32_t valueLength) {
    uint16_t shownFields[ModuleTraces::MAX_TRACE_FIELDS];
    unsigned numShown;
    uint32_t capture;
    if (!traces.onDataReceived(value, valueLength, shownFields, numShown, capture)) {
        return;
    }

    Metadata *metadata = getMetadata();
    std::lock_guard<std::mutex> lock(moduleFieldsMutex);
    for (unsigned i = 0; i < numShown; i++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[shownFields[i]];
        uint8_t *fieldValue = fieldValueLocked(shownFields[i], moduleField);
        if (fieldValue && moduleField->size == sizeof(capture)) {
            memcpy(fieldValue, &capture, sizeof(capture));
        }
    }
}

Module::CouplingDirection Module::getCouplingDirection(ModuleFieldMetadata *moduleField) {
    uint8_t couplingFlags = moduleField->flags & (BB3_FIELD_FLAG_COUPLING_FROM_LEADER | BB3_FIELD_FLAG_COUPLING_FROM_FOLLOWER);
    if (!couplingFlags || coupling::getPartnerSlot(slotIndex) < 0) {
        return COUPLING_NONE;
    }
    uint8_t role = couplingRole;
    bool writes =
        (role == BB3_COUPLING_ROLE_LEADER && (couplingFlags & BB3_FIELD_FLAG_COUPLING_FROM_LEADER)) ||
        (role == BB3_COUPLING_ROLE_FOLLOWER && (couplingFlags & BB3_FIELD_FLAG_COUPLING_FROM_FOLLOWER));
    return writes ? COUPLING_WRITE : COUPLING_READ;
}

// A coupling field received from the module of a pair that writes it goes to
// the field with the same name and type in the other module of the pair. It
// is put in the frames to the partner before a sync (sendSyncRecord queues
// the module fields before SYNC), and a sync requested by one of the pair goes
// to both (sendRequestedSync), so the partner has the value before the pulse.
void Module::copyCouplingField(ModuleFieldMetadata *moduleField, const uint8_t *value, uint32_t valueLength) {
    int partnerSlotIndex = coupling::getPartnerSlot(slotIndex);
    Module *partner = partnerSlotIndex >= 0 ? getModule(partnerSlotIndex) : nullptr;
    if (!partner || !partner->assets) {
        return;
    }

    int partnerFieldIndex = partner->findModuleField((const char *)moduleField->name);
    if (partnerFieldIndex < 0) {
        return;
    }
    ModuleFieldMetadata *partnerField = partner->getMetadata()->moduleFields[partnerFieldIndex];
    if (partnerField->flags != moduleField->flags || partnerField->valueType != moduleField->valueType || partnerField->size != valueLength) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(partner->moduleFieldsMutex);
        uint8_t *partnerValue = partner->fieldValueLocked(partnerFieldIndex, partnerField);
        if (!partnerValue || memcmp(partnerValue, value, valueLength) == 0) {
            return;
        }
        memcpy(partnerValue, value, valueLength);
        partner->moduleFieldsDirty[partnerFieldIndex] = true;
    }
    history::onModuleField(partnerSlotIndex, partnerFieldIndex);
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
        Metadata *metadata = getMetadata();
        record.str("msg", "Module booted");
        record.str("moduleName", getString(metadata->moduleName));
        record.str("moduleBrand", getString(metadata->moduleBrand));
        record.num("moduleType", metadata->moduleType);
        record.num("moduleRevision", metadata->moduleRevision);
        char firmwareVersion[16];
        snprintf(firmwareVersion, sizeof(firmwareVersion), "%d.%d", metadata->firmwareVersion >> 8, metadata->firmwareVersion & 0xFF);
        record.str("firmwareVersion", firmwareVersion);
        record.str("serialNumber", serialNumber);
        record.num("channels", numChannels);
    } else {
        record.str("msg", moduleAvailable ? "No assets received from the module" : "Module not available");
    }
    record.str("bridge", bridgeName);
    record.num("frameSize", comm.bridge->frameSize);
    record.boolean("variableFrameSize", comm.bridge->variableFrameSize);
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
    Metadata *metadata = getMetadata();

    logMetadataLine("Version: %04x", (int)metadata->version);
    logMetadataLine("Module type: %04x", (int)metadata->moduleType);
    logMetadataLine("Module revision: %04x", (int)metadata->moduleRevision);
    logMetadataLine("Firmware version: %04x", (int)metadata->firmwareVersion);
    logMetadataLine("Module name: %s", getString(metadata->moduleName));
    logMetadataLine("Module brand: %s", getString(metadata->moduleBrand));

    logMetadataLine("Module fields: %d", (int)metadata->moduleFields.count);
    for (uint32_t i = 0; i < metadata->moduleFields.count; i++) {
        ModuleFieldMetadata *moduleField = metadata->moduleFields[i];
        logMetadataLine("  %s: tag=%u, value_type=%d, flags=0x%x, offset=%u, size=%u, unit=%d, max_sample_rate=%g",
            getString(moduleField->name),
            (unsigned)BB3_RECORD_TAG_MODULE_FIELD(i),
            (int)moduleField->valueType,
            (unsigned)moduleField->flags,
            (unsigned)moduleField->offset,
            (unsigned)moduleField->size,
            (int)moduleField->unit,
            (double)moduleField->maxSampleRate);
        if (moduleField->flags & BB3_FIELD_FLAG_SAMPLED) {
            logMetadataLine("    label=%s, channel=%u, bits=%u, color=%u",
                getString(moduleField->label),
                (unsigned)moduleField->channel,
                (unsigned)moduleField->bits,
                (unsigned)moduleField->color);
        }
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

    logMetadataLine("Actions: %d", (int)metadata->actionNames.count);
    for (uint32_t i = 0; i < metadata->actionNames.count; i++) {
        logMetadataLine("  %u: %s", (unsigned)i, getString(metadata->actionNames[i]));
    }
}

// LEVEL_MODULE: the module channels, from SYSTem:CHANnel:CATalog?
void Module::logChannels() {
    logMetadataLine("Channels: %d", (int)numChannels);
    for (unsigned i = 0; i < numChannels; i++) {
        bb3_channel_type_t channelType = channels[i]->channelType;
        const char *type =
            channelType == BB3_CHANNEL_TYPE_POWER ? "POWER" :
            channelType == BB3_CHANNEL_TYPE_DIGITAL_INPUT ? "DIGITAL_INPUT" :
            channelType == BB3_CHANNEL_TYPE_DIGITAL_OUTPUT ? "DIGITAL_OUTPUT" :
            channelType == BB3_CHANNEL_TYPE_ANALOG_INPUT ? "ANALOG_INPUT" :
            channelType == BB3_CHANNEL_TYPE_ANALOG_OUTPUT ? "ANALOG_OUTPUT" :
            channelType == BB3_CHANNEL_TYPE_PWM_SOURCE ? "PWM_SOURCE" :
            channelType == BB3_CHANNEL_TYPE_RELAY ? "RELAY" :
            channelType == BB3_CHANNEL_TYPE_ROUTE ? "ROUTE" :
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
// the modules: SYNC record is queued to the modules and, after all of them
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

// the times of the last pulses (getSyncPulseTime), by the sequence number
struct SyncPulseTime {
    bool valid;
    uint32_t syncSeq;
    double time;
};
static const uint32_t NUM_SYNC_PULSE_TIMES = 64;
static SyncPulseTime g_syncPulseTimes[NUM_SYNC_PULSE_TIMES];

static void setSyncPulse(bool value) {
#if defined(EEZ_PLATFORM_CM5_RASPI)
    writeDibSync(value);
#endif

    // the modules without the sync line (simulator), the line is shared
    // by all the modules; the DIN sampler of BB3+ itself (bb3_fields.h)
    if (value) {
        SyncPulseTime &pulseTime = g_syncPulseTimes[g_syncSeq % NUM_SYNC_PULSE_TIMES];
        pulseTime.valid = true;
        pulseTime.syncSeq = g_syncSeq;
        pulseTime.time = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();

        platform::onDinSamplerSyncPulse(g_syncSeq);
        for (int i = 0; i < NUM_SLOTS; i++) {
            Module *module = getModule(i);
            if (module && module->comm.bridge && module->comm.bridge->sync_pulse && module->comm.bridgeContext) {
                module->comm.bridge->sync_pulse(module->comm.bridgeContext);
            }
        }
    }
}

// Only when g_syncState is SYNC_IDLE. tick() finishes it without waiting for the modules.
static void startSync(const bool *slots) {
    // Records queued before SYNC pulse must be processed by the modules before
    // the pulse. Modules in the slots get SYNC after the queued records and
    // must acknowledge it.
    for (int i = 0; i < NUM_SLOTS; i++) {
        Module *module = getModule(i);
        g_syncSlots[i] = module && slots[i];
        if (g_syncSlots[i]) {
            module->comm.sendSyncRecord(g_syncSeq);
        }
    }

    g_syncState = SYNC_WAIT_ACK;
    g_syncStateTime = millis();
}

// how long a module has to start after a reset
static const uint32_t MODULE_RESET_START_TIME_MS = 3000;
static bool g_resyncAfterReset;
static uint32_t g_modulesResetTime;

void onModulesReset() {
    for (int i = 0; i < NUM_SLOTS; i++) {
        Module *module = getModule(i);
        if (module && module->isStarted() && !module->linkStopped && !module->comm.slotInError) {
            module->comm.setSlotInError();
        }
    }
    g_resyncAfterReset = true;
    g_modulesResetTime = millis();
}

static void resyncAfterReset() {
    if (!g_resyncAfterReset || millis() - g_modulesResetTime < MODULE_RESET_START_TIME_MS) {
        return;
    }
    g_resyncAfterReset = false;
    for (int i = 0; i < NUM_SLOTS; i++) {
        Module *module = getModule(i);
        // not after a flow error, the user resyncs then
        if (module && module->isStarted() && !module->flowError) {
            module->resync();
        }
    }
}

void tick() {
    resyncAfterReset();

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
                    modules::reportModuleError(i, "SYNC_ACK %u timeout", (unsigned)g_syncSeq);
                    module->comm.onRequestUnanswered();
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
        g_syncSeq++;
        g_syncState = SYNC_IDLE;
    }
}

// The module field id of the flows: the slot index in the upper 16 bits, the
// field index in the lower. The module, nullptr if the slot is empty or out of
// range.
static Module *decodeModuleFieldId(uint32_t moduleFieldId, int &fieldIndex) {
    fieldIndex = (int)(moduleFieldId & 0xFFFF);
    return getModule((int)(moduleFieldId >> 16));
}

Value getModuleField(uint32_t moduleFieldId) {
    int fieldIndex;
    Module *module = decodeModuleFieldId(moduleFieldId, fieldIndex);
    return module ? module->getModuleField(fieldIndex) : Value();
}

void setModuleField(uint32_t moduleFieldId, const Value &sourceValue) {
    int fieldIndex;
    Module *module = decodeModuleFieldId(moduleFieldId, fieldIndex);
    // a field of a coupled pair can be refused, the output of split rails is
    // switched there, a field of a tracked power channel goes to the whole group
    if (module && coupling::onSetModuleField(module, fieldIndex, sourceValue) && tracking::onSetModuleField(module, fieldIndex, sourceValue)) {
        module->setModuleField(fieldIndex, sourceValue);
    }
}

bool getWidgetModuleField(const gui::WidgetCursor &widgetCursor, int16_t dataId, uint16_t &moduleType, const char *&fieldName) {
    uint32_t moduleFieldId;
    if (!flow::getModuleFieldId(widgetCursor, dataId, moduleFieldId)) {
        return false;
    }

    int fieldIndex;
    Module *module = decodeModuleFieldId(moduleFieldId, fieldIndex);
    Metadata *metadata = module ? module->getMetadata() : nullptr;
    if (!metadata || fieldIndex >= (int)metadata->moduleFields.count) {
        return false;
    }

    fieldName = (const char *)metadata->moduleFields[fieldIndex]->name;
    if (!fieldName || !*fieldName) {
        return false;
    }
    moduleType = module->moduleType;
    return true;
}

// The index of the list element in the event of a widget (the click event, the
// change event of a drop down list), -1 if none (a CallAction)
static int32_t getEventIndex(const Value &inputValue) {
    namespace defs = flow::defs_v3;
    if (!inputValue.isArray()) {
        return -1;
    }
    const ArrayValue *event = inputValue.getArray();
    int fieldIndex;
    if (event->arrayType == defs::SYSTEM_STRUCTURE_CLICK_EVENT) {
        fieldIndex = defs::SYSTEM_STRUCTURE_CLICK_EVENT_FIELD_INDEX;
    } else if (event->arrayType == defs::SYSTEM_STRUCTURE_DROP_DOWN_LIST_CHANGE_EVENT) {
        fieldIndex = defs::SYSTEM_STRUCTURE_DROP_DOWN_LIST_CHANGE_EVENT_FIELD_INDEX;
    } else {
        return -1;
    }
    return (uint32_t)fieldIndex < event->arraySize ? event->values[fieldIndex].getInt32() : -1;
}

bool executeModuleAction(Assets *assets, int nativeActionIndex, const Value &inputValue) {
    // a smaller index is a native action of BB3+
    if (nativeActionIndex < MODULE_ACTION_INDEX_FIRST) {
        return false;
    }
    int slotIndex = findModuleSlot(assets);
    if (slotIndex == -1) {
        return false;
    }

    Module *module = g_slots[slotIndex];
    Metadata *metadata = module->getMetadata();
    int action = nativeActionIndex - MODULE_ACTION_INDEX_FIRST;
    if (!metadata || action >= (int)metadata->actionNames.count) {
        reportModuleError(slotIndex, "module action %d: the module has %d actions", action,
            metadata ? (int)metadata->actionNames.count : 0);
        return true;
    }

    module->queueAction((uint16_t)action, getEventIndex(inputValue));
    return true;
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

bool getSyncPulseTime(uint32_t syncSeq, double &time) {
    const SyncPulseTime &pulseTime = g_syncPulseTimes[syncSeq % NUM_SYNC_PULSE_TIMES];
    if (!pulseTime.valid || pulseTime.syncSeq != syncSeq) {
        return false;
    }
    time = pulseTime.time;
    return true;
}

bool getModuleFieldYtHistory(uint32_t moduleFieldId, uint32_t endPosition, flow::YtHistoryValue *values, uint32_t count, uint32_t &position, float &period) {
    int fieldIndex;
    Module *module = decodeModuleFieldId(moduleFieldId, fieldIndex);
    if (!module) {
        return false;
    }
    return module->fieldStreams.getYtHistory(fieldIndex, endPosition, values, count, position, period);
}

bool getModuleTrace(uint32_t moduleFieldId, int16_t *points, uint16_t maxPoints, uint16_t &numPoints, uint32_t &capture) {
    int fieldIndex;
    Module *module = decodeModuleFieldId(moduleFieldId, fieldIndex);
    if (!module) {
        return false;
    }
    return module->traces.getTrace(fieldIndex, points, maxPoints, numPoints, capture);
}

} // namespace modules

////////////////////////////////////////////////////////////////////////////////

// the slots until the modules are created at boot
static Module g_noModule;

Module *g_slots[NUM_SLOTS] = { &g_noModule, &g_noModule, &g_noModule, &g_noModule, &g_noModule };

} // namespace eez
