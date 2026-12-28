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

#include <eez/conf-internal.h>

#include <stdio.h>
#include <string.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#if defined(__linux__)
#include <pthread.h>
#endif

#include <eez/core/os.h>
#include <eez/core/util.h>
#include <eez/gui/thread.h>

#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/persist_conf.h>
#include <bb3/profile.h>
#include <bb3/system.h>
#include <bb3/trigger.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/gui/app_context.h>
#include <bb3/module/module.h>
#include <bb3/platform/firmware_upload.h>
#include <bb3/platform/platform.h>

#include <bb3-protocol.h>

#include <bb3/system_update/firmware_image.h>
#include <bb3/system_update/system_update.h>

namespace eez {
namespace system_update {

// how long to wait for the control thread to stop the link of a module
static const uint32_t STOP_LINK_TIMEOUT_MS = 2000;
// how long to wait for data logging to stop
static const uint32_t DLOG_ABORT_TIMEOUT_MS = 2000;
// how long the updated module has to start its firmware and send its assets
static const uint32_t MODULE_START_TIMEOUT_MS = 15000;
// how long to wait for the modules to connect again (ModuleClient) before
// profile 0 is recalled
static const uint32_t MODULES_CONNECT_TIMEOUT_MS = 5000;
// how long the sync after the reset of the modules can take
static const uint32_t SYNC_TIMEOUT_MS = 1000;

static std::mutex g_mutex;
static Status g_status;
static std::atomic<bool> g_running{false};

std::string getTargetName(int target) {
    char text[64];

    if (target == TARGET_SYSMCU) {
        int major;
        int minor;
        if (!platform::getSysmcuVersion(major, minor)) {
            return "SYSMCU";
        }
        snprintf(text, sizeof(text), "SYSMCU %d.%d", major, minor);
        return text;
    }

    Module *module = target >= 0 && target < NUM_SLOTS ? g_slots[target] : nullptr;
    FirmwareInfo info;
    if (module && module->moduleType != MODULE_TYPE_NONE && (module->isStarted() || module->comm.getFirmwareInfo(info))) {
        snprintf(text, sizeof(text), "Slot %d: %s", target + 1, module->moduleName);
    } else {
        snprintf(text, sizeof(text), "Slot %d", target + 1);
    }
    return text;
}

const char *getFileName(const char *filePath) {
    const char *fileName = filePath;
    for (const char *p = filePath; *p; p++) {
        if (*p == '/' || *p == '\\') {
            fileName = p + 1;
        }
    }
    return fileName;
}

Status getStatus() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status;
}

bool isRunning() {
    return g_running;
}

void clear() {
    if (g_running) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status = Status();
}

static void setStep(const char *step) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.step = step;
        g_status.progress = -1;
    }
    DebugLogInfo(debug_log::LEVEL_BASIC, "update", "%s", step);
}

static void setProgress(uint32_t done, uint32_t total) {
    int progress = total > 0 ? (int)((uint64_t)done * 100 / total) : 100;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status.progress = progress;
}

static void finish(State state, const std::string &message, FinishAction finishAction = FINISH_ACTION_NONE) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.state = state;
        g_status.step = message;
        g_status.progress = -1;
        g_status.finishAction = finishAction;
    }

    if (state == STATE_FAILED) {
        debug_log::report("error", "update", -1, "%s", message.c_str());
    } else {
        DebugLogInfo(debug_log::LEVEL_BASIC, "update", "%s", message.c_str());
    }

    g_running = false;
}

static uint32_t readWord(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

// The image starts with the vector table of the application: the initial
// stack pointer in RAM and the reset handler in the image. Catches a wrong
// file, e.g. a module firmware for SYSMCU.
static bool checkImage(int target, const FirmwareImage &image, std::string &error) {
    if (target == TARGET_SYSMCU) {
        // the exact file contents is uploaded
        const uint8_t *data = image.fileData();
        uint32_t length = image.length;
        if (length < 8 || length > platform::firmware_upload::SYSMCU_APP_MAX_SIZE) {
            error = "The file is not a SYSMCU firmware (invalid size)";
            return false;
        }
        uint32_t stackPointer = readWord(data);
        uint32_t resetHandler = readWord(data + 4) & ~1U;
        uint32_t appStart = platform::firmware_upload::SYSMCU_APP_ADDRESS;
        if (stackPointer < 0x20000000 || stackPointer > 0x20009000 ||
            resetHandler < appStart || resetHandler >= appStart + platform::firmware_upload::SYSMCU_APP_MAX_SIZE) {
            error = "The file is not a SYSMCU firmware";
            return false;
        }
        return true;
    }

    if (image.base != FLASH_START_ADDRESS || image.size() < 8) {
        error = "The file is not a module firmware (it doesn't start at 0x08000000)";
        return false;
    }
    uint32_t stackPointer = readWord(image.data.data());
    uint32_t resetHandler = readWord(image.data.data() + 4) & ~1U;
    if ((stackPointer & 0xF0000000) != 0x20000000 || resetHandler < image.base || resetHandler >= image.base + image.size()) {
        error = "The file is not a module firmware";
        return false;
    }
    return true;
}

// The description of the firmware, if the image has one, must fit the target.
static bool checkInfo(int target, const FirmwareImage &image, std::string &description, std::string &error) {
    FirmwareInfo info;
    if (!findFirmwareInfo(image, info)) {
        description = "no description";
        return true;
    }

    description = info.getDescription();

    if (target == TARGET_SYSMCU) {
        if (info.target != BB3_FIRMWARE_TARGET_SYSMCU) {
            error = "The file is the firmware of " + info.name + ", not of SYSMCU";
            return false;
        }
        return true;
    }

    if (info.target != BB3_FIRMWARE_TARGET_MODULE) {
        error = "The file is the firmware of " + info.name + ", not of a module";
        return false;
    }

    // a new module has no firmware yet, or one of another type (the firmware
    // for another MCU is refused by the upload, also in the developer mode)
    if (persist_conf::devConf.developerMode) {
        return true;
    }

    FirmwareInfo moduleInfo;
    if (g_slots[target]->comm.getFirmwareInfo(moduleInfo)) {
        if (moduleInfo.moduleType != info.moduleType) {
            error = "The file is the firmware of " + info.name + ", the module is " + moduleInfo.name;
            return false;
        }
        if (moduleInfo.moduleRevision != info.moduleRevision) {
            error = "The file is the firmware of " + info.name + " " + getRevisionText(info.moduleRevision) +
                ", the module is " + getRevisionText(moduleInfo.moduleRevision);
            return false;
        }
    }

    if (info.metadataVersion != modules::MODULE_METADATA_VERSION) {
        error = "The firmware is for another version of BB3+";
        return false;
    }

    return true;
}

static bool loadFile(int target, const char *filePath, bool isHostPath, FirmwareImage &image, std::string &description, std::string &error) {
    uint32_t binAddress = target == TARGET_SYSMCU ? platform::firmware_upload::SYSMCU_APP_ADDRESS : FLASH_START_ADDRESS;
    return loadFirmwareImage(filePath, binAddress, image, error, isHostPath) &&
        checkInfo(target, image, description, error) &&
        checkImage(target, image, error);
}

bool checkFile(int target, const char *filePath, bool isHostPath, std::string &description, std::string &error) {
    FirmwareImage image;
    return loadFile(target, filePath, isHostPath, image, description, error);
}

static void waitUntil(std::function<bool()> condition, uint32_t timeoutMs) {
    uint32_t startTime = millis();
    while (!condition() && millis() - startTime < timeoutMs) {
        sleepMs(10);
    }
}

// Step 2: all outputs off, trigger and data logging aborted, *RST and the
// sync after it (e.g. the DCP405+ applies the output state at the sync
// pulse), as after a flow error of a module.
static void resetModules() {
    modules::allOutputsOff();

    trigger::abort();

    dlog_record::abort();
    waitUntil([] { return dlog_record::isIdle(); }, DLOG_ABORT_TIMEOUT_MS);

    bool slots[NUM_SLOTS] = {};
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = g_slots[slotIndex];
        if (module->moduleType != MODULE_TYPE_NONE && module->canTalk()) {
            module->resetConfiguration();
            slots[slotIndex] = true;
        }
    }

    modules::requestSync(slots);
    modules::waitSync(slots, SYNC_TIMEOUT_MS);
}

// Step 3
static bool stopModules(std::string &error) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (!g_slots[slotIndex]->stopLink(STOP_LINK_TIMEOUT_MS)) {
            char text[64];
            snprintf(text, sizeof(text), "Cannot stop the communication with slot %d", slotIndex + 1);
            error = text;
            return false;
        }
    }
    return true;
}

// Step 5 for the updated module, after the upload: started (it had firmware
// before) or not. Returns FINISH_ACTION_RESTART if the module now has other
// channels or another type (other assets are reloaded). message is set if
// something went wrong.
static FinishAction startUpdatedModule(int slotIndex, std::string &message) {
    Module *module = g_slots[slotIndex];

    if (module->moduleType == MODULE_TYPE_NONE) {
        // a slot that was empty for BB3+ (developer mode): its module is made
        // at the boot
        return FINISH_ACTION_RESTART;
    }

    if (!module->isStarted()) {
        // Module::start, as the Resync of the slot settings page, in the GUI
        // thread (the module flows start there). Until the new firmware answers.
        module->resumeLink();
        uint32_t startTime = millis();
        do {
            uint32_t startCount = module->startCount;
            gui::sendMessageToGuiThread(gui::GUI_QUEUE_MESSAGE_TYPE_MODULE_RESYNC, slotIndex);
            waitUntil([module, startCount] { return module->startCount != startCount; }, MODULE_START_TIMEOUT_MS);
            if (module->isStarted()) {
                return FINISH_ACTION_NONE;
            }
            if (module->firmwareUpdateNeeded) {
                message = "it is for another version of BB3+";
                return FINISH_ACTION_NONE;
            }
            FirmwareInfo info;
            if (platform::isSafeMode() && module->comm.getFirmwareInfo(info)) {
                return FINISH_ACTION_RESTART;
            }
            sleepMs(500);
        } while (millis() - startTime < MODULE_START_TIMEOUT_MS);
        message = "the module doesn't respond";
        return FINISH_ACTION_NONE;
    }

    // The module is in error and the control thread doesn't talk to it, so
    // the assets can be read here. Other assets are loaded by the GUI thread
    // (the new pages, fields and SCPI commands without a restart), as long as
    // the module has the same channels.
    switch (module->reloadIfAssetsChanged(false, MODULE_START_TIMEOUT_MS)) {
    case Module::RELOAD_RESTART_NEEDED:
        // the link stays stopped: the module fields of the new firmware
        // don't match the ones BB3+ knows
        return FINISH_ACTION_RESTART;

    case Module::RELOAD_NO_RESPONSE:
        // the resync puts it in error again, Resync can be tried later
        module->resumeLink();
        message = "the module doesn't respond";
        return FINISH_ACTION_NONE;

    default:
        module->resumeLink();
        return FINISH_ACTION_NONE;
    }
}

// Steps 5 (the modules that were not updated) and 6
static void resumeModules(int updatedSlotIndex, bool recallProfile0) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (slotIndex != updatedSlotIndex) {
            g_slots[slotIndex]->resumeLink();
        }
    }

    if (!recallProfile0) {
        return;
    }

    // The module jobs of the recall fail while the module is not connected:
    // wait for the resync (Module::tick) and the connect of the client
    // thread. A module in error after the resync isn't waited for.
    waitUntil([] {
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            Module *module = g_slots[slotIndex];
            if (!module->isStarted() || module->linkStopped) {
                continue;
            }
            if (module->comm.resyncRequested || (!module->comm.slotInError && !module->client.isConnected())) {
                return false;
            }
        }
        return true;
    }, MODULES_CONNECT_TIMEOUT_MS);

    setStep("Recalling profile 0");
    // as the auto recall at the power up
    int recallOptions = 0;
    if (persist_conf::isForceDisablingAllOutputsOnPowerUpEnabled()) {
        recallOptions |= profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT;
    }
    int err;
    if (!profile::recallFromLocation(0, recallOptions, false, &err)) {
        debug_log::report("error", "update", -1, "Recall of profile 0 failed, error %d", err);
    }
}

static void run(int target, std::string filePath, bool isHostPath) {
#if defined(__linux__)
    // shown by profilers, debuggers and top -H
    pthread_setname_np(pthread_self(), "system-update");
#endif

    // the file is read before anything is stopped
    setStep("Reading the file");
    FirmwareImage image;
    std::string error;
    std::string description;
    if (!loadFile(target, filePath.c_str(), isHostPath, image, description, error)) {
        finish(STATE_FAILED, error);
        return;
    }

    DebugLogInfo(debug_log::LEVEL_BASIC, "update", "%s: %s, %s, %u bytes at 0x%08X",
        getTargetName(target).c_str(), filePath.c_str(), description.c_str(), (unsigned)image.size(), (unsigned)image.base);

    // 1. profile 0, the auto save of the state is frozen until the end, so the
    // reset state doesn't replace it
    bool savedFreezeState = profile::getFreezeState();
    bool useProfile0 = persist_conf::isProfileAutoRecallEnabled() && persist_conf::getProfileAutoRecallLocation() == 0 && !platform::isSafeMode();
    profile::setFreezeState(true);
    // (not saved while a module needs an update, its settings would be lost)
    if (useProfile0 && !modules::isFirmwareUpdateNeeded()) {
        setStep("Saving profile 0");
        int err;
        if (!profile::saveProfile0(&err)) {
            profile::setFreezeState(savedFreezeState);
            char text[64];
            snprintf(text, sizeof(text), "Cannot save profile 0 (error %d)", err);
            finish(STATE_FAILED, text);
            return;
        }
    }

    // 2.
    setStep("Resetting the modules");
    resetModules();

    // 3.
    setStep("Stopping the communication with the modules");
    if (!stopModules(error)) {
        resumeModules(-1, useProfile0);
        profile::setFreezeState(savedFreezeState);
        finish(STATE_FAILED, error);
        return;
    }

    // 4.
    platform::firmware_upload::Listener listener;
    listener.onStep = setStep;
    listener.onProgress = setProgress;

    bool ok;
    if (target == TARGET_SYSMCU) {
        ok = platform::firmware_upload::uploadSysmcuFirmware(image.fileData(), image.length, listener, error);
        if (ok) {
            // The modules stay stopped and profile 0 stays frozen: it is
            // recalled by the auto recall after the power up.
            finish(STATE_SUCCEEDED, "The SYSMCU firmware is uploaded. Shut down BB3+ and turn it on again to install it.", FINISH_ACTION_SHUTDOWN);
            return;
        }
    } else {
        ok = platform::firmware_upload::uploadModuleFirmware(target, image, listener, error);
    }

    // 5.
    setStep("Starting the communication with the modules");
    FinishAction finishAction = FINISH_ACTION_NONE;
    std::string message;
    if (target != TARGET_SYSMCU) {
        finishAction = startUpdatedModule(target, message);
    }

    // 6.
    resumeModules(target, useProfile0);

    if (finishAction == FINISH_ACTION_RESTART) {
        // profile 0 stays frozen, so the state without the module isn't saved
        // to it, it is recalled after the restart
        finish(STATE_SUCCEEDED,
            platform::isSafeMode() ? "The firmware is uploaded. Restart BB3+ to leave the safe mode." :
                "The firmware is uploaded. Restart BB3+ to use it.",
            FINISH_ACTION_RESTART);
        return;
    }

    profile::setFreezeState(savedFreezeState);

    if (!ok) {
        finish(STATE_FAILED, error);
    } else if (!message.empty()) {
        finish(STATE_FAILED, "The firmware is uploaded, but " + message + ".");
    } else {
        finish(STATE_SUCCEEDED, "The firmware is uploaded.");
    }
}

bool start(int target, const char *filePath, bool isHostPath) {
    bool expected = false;
    if (!g_running.compare_exchange_strong(expected, true)) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status = Status();
        g_status.state = STATE_RUNNING;
        g_status.target = target;
        g_status.targetName = getTargetName(target);
        g_status.fileName = getFileName(filePath);
    }

    std::thread(run, target, std::string(filePath), isHostPath).detach();

    return true;
}

} // namespace system_update
} // namespace eez
