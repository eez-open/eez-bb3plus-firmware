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

#if defined(EEZ_PLATFORM_SIMULATOR)

#include <stdio.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

#include <bb3/firmware.h>
#include <bb3/coupling/coupling.h>
#include <bb3/debug_log.h>
#include <bb3/event_queue.h>
#include <bb3/function-generator/function_generator.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/ontime.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/slot_types.h>
#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/trigger.h>

#include <bb3/gui/page_stacks.h>

#include <eez/gui/gui.h>

#include "module.h"
#include "module-bridge-local.h"
#include "module-scpi-client.h"
#include "module-slot-change.h"

namespace eez {
namespace modules {

static const uint32_t STOP_LINK_TIMEOUT_MS = 5000;

static std::mutex g_mutex;
static std::condition_variable g_changed;
struct SlotRequest {
    bool isSet = false;
    // what the slot has is not what is requested yet
    bool isPending = false;
    uint16_t moduleType = MODULE_TYPE_NONE;
};
static SlotRequest g_requests[NUM_SLOTS];
static bool g_isThreadRunning;
// the step for the GUI thread (runInGuiThread)
static std::function<void()> g_guiStep;

////////////////////////////////////////////////////////////////////////////////

bool isWideModule(uint16_t moduleType) {
    const ModuleLibraryInfo *library = findModuleLibrary(moduleType);
    return library && library->width == 2;
}

// a wide module takes the first two places, the next two or the last two
static bool isWideSlot(int slotIndex) {
    return SLOT_PLACES[slotIndex] % 2 == 0;
}

bool fitsInSlot(int slotIndex, uint16_t moduleType) {
    return isWideSlot(slotIndex) || !isWideModule(moduleType);
}

// the slot in the second place of a wide module in this slot, -1 if none
static int getCoveredSlot(int slotIndex) {
    int next = slotIndex + 1;
    return isWideSlot(slotIndex) && next < NUM_SLOTS && SLOT_PLACES[next] == SLOT_PLACES[slotIndex] + 1 ? next : -1;
}

int getCoveringSlot(int slotIndex) {
    int previous = slotIndex - 1;
    return previous >= 0 && getCoveredSlot(previous) == slotIndex && isWideModule(getSlotModuleType(previous)) ? previous : -1;
}

bool isPlaceFree(int slotIndex, uint16_t moduleType) {
    int coveredSlot = getCoveredSlot(slotIndex);
    return fitsInSlot(slotIndex, moduleType) && getCoveringSlot(slotIndex) == -1 &&
        (!isWideModule(moduleType) || coveredSlot == -1 || getSlotModuleType(coveredSlot) == MODULE_TYPE_NONE);
}

void checkStoredSlotModules() {
    uint16_t previousModuleType = MODULE_TYPE_NONE;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        uint16_t moduleType;
        if (!readSlotModuleType(slotIndex, moduleType)) {
            moduleType = MODULE_TYPE_NONE;
        }
        bool isCovered = slotIndex > 0 && getCoveredSlot(slotIndex - 1) == slotIndex && isWideModule(previousModuleType);
        if (moduleType != MODULE_TYPE_NONE && (isCovered || !fitsInSlot(slotIndex, moduleType))) {
            const ModuleLibraryInfo *library = findModuleLibrary(moduleType);
            char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
            snprintf(text, sizeof(text), "Slot %d: %s removed, %s", slotIndex + 1, library ? library->name.c_str() : "module",
                isCovered ? "the slot is covered" : "it doesn't fit");
            event_queue::pushModuleEvent(event_queue::EVENT_TYPE_WARNING, text);
            moduleType = MODULE_TYPE_NONE;
            writeSlotModuleType(slotIndex, moduleType);
        }
        previousModuleType = moduleType;
    }
}

////////////////////////////////////////////////////////////////////////////////

// waits until the step is done in the GUI thread
static void runInGuiThread(std::function<void()> step) {
    std::unique_lock<std::mutex> lock(g_mutex);
    g_guiStep = std::move(step);
    g_changed.wait(lock, [] { return !g_guiStep; });
}

void tickSlotChange() {
    std::function<void()> step;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        step = g_guiStep;
    }
    if (!step) {
        return;
    }
    step();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_guiStep = nullptr;
    }
    g_changed.notify_all();
}

// a module that is not started yet, in the slot
static Module *setSlotModule(int slotIndex, uint16_t moduleType) {
    Module *module = createModule(moduleType);
    module->slotIndex = (uint8_t)slotIndex;
    module->enabled = moduleType == MODULE_TYPE_NONE || persist_conf::isSlotEnabled(slotIndex);
    {
        ControlThreadLock lock;
        g_slots[slotIndex] = module;
    }
    labels_and_colors::onModuleNameChanged(slotIndex);
    return module;
}

static bool removeModule(int slotIndex) {
    Module *module = g_slots[slotIndex];

    while (module->reloadCheckRunning) {
        sleepMs(10);
    }

    if (!trigger::isIdle()) {
        trigger::abort();
    }
    if (coupling::isSlotCoupled(slotIndex)) {
        coupling::setType(coupling::TYPE_NONE);
    }

    char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
    snprintf(text, sizeof(text), "Slot %d: %s removed", slotIndex + 1, module->moduleName);

    if (!module->stopLink(STOP_LINK_TIMEOUT_MS)) {
        reportModuleError(slotIndex, "the module can't be removed: its link didn't stop");
        return false;
    }
    module->client.stop();

    runInGuiThread([slotIndex, module] {
        gui::closeSlotSettings(slotIndex);
        module->retire();
        {
            ControlThreadLock lock;
            power_channels::onModuleRemoved(slotIndex);
            setSlotModule(slotIndex, MODULE_TYPE_NONE);
            labels_and_colors::onModuleRemoved(slotIndex);
        }
        gui::refreshScreen();
    });

    forgetCommands(slotIndex);
    // no channels, no resources
    function_generator::readCatalog(slotIndex);

    ontime::Counter &counter = ontime::g_moduleCounters[slotIndex];
    counter.stop();
    persist_conf::writeTotalOnTime(counter.getType(), counter.getTotalTime());

    if (module->comm.bridge && module->comm.bridge->destroy && module->comm.bridgeContext) {
        module->comm.bridge->destroy(module->comm.bridgeContext);
        module->comm.bridgeContext = nullptr;
    }

    event_queue::pushModuleEvent(event_queue::EVENT_TYPE_INFO, text);
    return true;
}

static void insertModule(int slotIndex, uint16_t moduleType) {
    ontime::Counter &counter = ontime::g_moduleCounters[slotIndex];
    counter.init();
    if (g_powerIsUp) {
        counter.start();
    }

    // as Resync starts a module
    runInGuiThread([slotIndex, moduleType] {
        setSlotModule(slotIndex, moduleType)->boot();
        gui::refreshScreen();
    });

    Module *module = g_slots[slotIndex];
    if (module->isStarted()) {
        char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
        snprintf(text, sizeof(text), "Slot %d: %s inserted", slotIndex + 1, module->moduleName);
        event_queue::pushModuleEvent(event_queue::EVENT_TYPE_INFO, text);
    }
}

static void changeSlot(int slotIndex, uint16_t moduleType) {
    if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE && !removeModule(slotIndex)) {
        return;
    }
    if (moduleType != MODULE_TYPE_NONE) {
        insertModule(slotIndex, moduleType);
    }
}

static void threadMain() {
    while (!g_isBooted) {
        sleepMs(10);
    }

    for (;;) {
        int slotIndex = 0;
        uint16_t moduleType;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            // a slot that gets covered is emptied before the wide module is there
            while (slotIndex < NUM_SLOTS && !(g_requests[slotIndex].isPending && g_requests[slotIndex].moduleType == MODULE_TYPE_NONE)) {
                slotIndex++;
            }
            if (slotIndex == NUM_SLOTS) {
                slotIndex = 0;
                while (slotIndex < NUM_SLOTS && !g_requests[slotIndex].isPending) {
                    slotIndex++;
                }
            }
            if (slotIndex == NUM_SLOTS) {
                g_isThreadRunning = false;
                g_changed.notify_all();
                return;
            }
            moduleType = g_requests[slotIndex].moduleType;
        }

        changeSlot(slotIndex, moduleType);

        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_requests[slotIndex].moduleType == moduleType) {
            g_requests[slotIndex].isPending = false;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

static void requestSlotModule(int slotIndex, uint16_t moduleType) {
    if (getSlotModuleType(slotIndex) == moduleType) {
        return;
    }

    writeSlotModuleType(slotIndex, moduleType);

    std::lock_guard<std::mutex> lock(g_mutex);
    g_requests[slotIndex].isSet = true;
    g_requests[slotIndex].isPending = true;
    g_requests[slotIndex].moduleType = moduleType;
    if (!g_isThreadRunning) {
        g_isThreadRunning = true;
        std::thread(threadMain).detach();
    }
}

bool changeSlotModule(int slotIndex, uint16_t moduleType) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return false;
    }
    if (moduleType != MODULE_TYPE_NONE && (!fitsInSlot(slotIndex, moduleType) || getCoveringSlot(slotIndex) != -1)) {
        return false;
    }
    int coveredSlot = getCoveredSlot(slotIndex);
    if (coveredSlot != -1 && isWideModule(moduleType)) {
        requestSlotModule(coveredSlot, MODULE_TYPE_NONE);
    }
    requestSlotModule(slotIndex, moduleType);
    return true;
}

uint16_t getSlotModuleType(int slotIndex) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_requests[slotIndex].isSet) {
            return g_requests[slotIndex].moduleType;
        }
    }
    return g_slots[slotIndex]->moduleType;
}

bool isSlotChanging(int slotIndex) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_requests[slotIndex].isPending;
}

bool waitSlotChanges(uint32_t timeoutMs) {
    std::unique_lock<std::mutex> lock(g_mutex);
    return g_changed.wait_for(lock, std::chrono::milliseconds(timeoutMs), [] { return !g_isThreadRunning; });
}

} // namespace modules
} // namespace eez

#endif
