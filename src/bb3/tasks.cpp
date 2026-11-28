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

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <errno.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

// the nice value of the control thread
static const int CONTROL_THREAD_NICE = -10;
#endif

#include <eez/conf-internal.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <eez/core/os.h>
#include <eez/core/sound.h>
#include <eez/flow/flow.h>

#include <bb3/tasks.h>
#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/module/module.h>
#include <bb3/hmi.h>
#include <bb3/uart.h>
#include <bb3/scpi/scpi.h>
#include <bb3/scpi/sequencing.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/dlog/dlog_view.h>
#include <bb3/ethernet_scpi.h>
#include <bb3/datetime.h>
#include <bb3/push/push.h>
#include <bb3/serial_scpi.h>
#include <bb3/event_queue.h>
#include <bb3/storage/file_transfer.h>
#include <bb3/list/list_program.h>
#include <bb3/ontime.h>
#include <bb3/profile.h>
#include <bb3/scripting/scripting.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/plugin_script.h>
#include <bb3/platform/battery.h>
#include <bb3/system_update/software_update.h>

#include <bb3/gui/file_manager.h>
#include <bb3/gui/scripts_page.h>
#include <bb3/gui/page_user_profiles.h>
#include <bb3/gui/screenshot.h>

namespace eez {

template <typename Type>
struct ThreadMessage {
    Type type;
    uint32_t param;
};

////////////////////////////////////////////////////////////////////////////////
// Control thread

static Thread g_controlThread;
static MessageQueue<ThreadMessage<ControlThreadMessage>> g_controlMessageQueue;

static void controlThreadOneIter();

// Set only in the thread which handles the messages inside
// sendMessageToControlThread, so only that thread is treated as the control
// thread.
static thread_local bool g_isForcedControlThreadMessageHandling = false;

// sendMessageToControlThread handles the message in the calling thread, this
// makes sure that the work of the control thread (message handling and tick)
// is never done in two threads at the same time. Recursive because
// sendMessageToControlThread can be called while already handling a message.
static std::recursive_mutex g_controlThreadMutex;

// Number of threads waiting in sendMessageToControlThread. The control thread
// doesn't start the next iteration while there are any, otherwise, because it
// loops without sleeping, it could keep getting the mutex before them.
static std::atomic<int> g_controlThreadMutexWaiters(0);

// The control thread waits at most CONTROL_THREAD_PERIOD between iterations,
// less if it is woken up with wakeUpControlThread. Without it the control
// thread would use a whole CPU core, because nothing in tick is blocking.
static const auto CONTROL_THREAD_PERIOD = std::chrono::microseconds(500);
static std::mutex g_controlThreadWakeUpMutex;
static std::condition_variable g_controlThreadWakeUpCondition;
static bool g_controlThreadWakeUp = false;

static void waitForControlThreadWakeUp() {
    std::unique_lock<std::mutex> lock(g_controlThreadWakeUpMutex);
    g_controlThreadWakeUpCondition.wait_for(lock, CONTROL_THREAD_PERIOD, [] { return g_controlThreadWakeUp; });
    g_controlThreadWakeUp = false;
}

void wakeUpControlThread() {
    {
        std::lock_guard<std::mutex> lock(g_controlThreadWakeUpMutex);
        g_controlThreadWakeUp = true;
    }
    g_controlThreadWakeUpCondition.notify_one();
}

static void controlThreadMain() {
#if defined(EEZ_PLATFORM_CM5_RASPI)
    // It starts the exchanges with the modules and SYSMCU, before the programs of the
    // desktop. Not a real-time priority: it doesn't only wait, and it yields below.
    // Works only if the user may (ulimit -e).
    if (setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), CONTROL_THREAD_NICE) != 0) {
        DebugLogInfo(debug_log::LEVEL_BASIC, "platform", "control thread: without a higher priority: %s", strerror(errno));
    }
#endif

    while (true) {
        while (g_controlThreadMutexWaiters.load() > 0) {
            std::this_thread::yield();
        }

        controlThreadOneIter();

        waitForControlThreadWakeUp();
    }
}

void startControlThread() {
    g_controlThread.start("control", controlThreadMain);
}

static void controlThreadOneIter() {
    std::lock_guard<std::recursive_mutex> lock(g_controlThreadMutex);

    ThreadMessage<ControlThreadMessage> message;
    if (g_controlMessageQueue.get(message, 0)) {
        onControlThreadMessage(message.type, message.param);
    }

    if (g_isForcedControlThreadMessageHandling) {
        return;
    }

    tick();
}

bool isControlThread() {
    if (g_isForcedControlThreadMessageHandling) {
        return true;
    }
    return !g_isBooted || g_controlThread.isCurrent();
}

void sendMessageToControlThread(ControlThreadMessage messageType, uint32_t messageParam) {
    // handle the message now, in this thread
    ++g_controlThreadMutexWaiters;
    std::lock_guard<std::recursive_mutex> lock(g_controlThreadMutex);
    --g_controlThreadMutexWaiters;

    // queued only now: queued before the lock, the control thread could take
    // it while this thread waits for the lock, e.g. SHUTDOWN from the
    // background thread (SIMUlator:EXIT), and shutdown() in the control
    // thread then waits for the background thread forever
    g_controlMessageQueue.put({ messageType, messageParam });

    bool wasForcedControlThreadMessageHandling = g_isForcedControlThreadMessageHandling;
    g_isForcedControlThreadMessageHandling = true;
    controlThreadOneIter();
    g_isForcedControlThreadMessageHandling = wasForcedControlThreadMessageHandling;
}

////////////////////////////////////////////////////////////////////////////////
// Background thread

static Thread g_backgroundThread;
static MessageQueue<ThreadMessage<BackgroundThreadMessage>> g_backgroundMessageQueue;
static std::atomic<bool> g_isBackgroundThreadAlive;

static const uint32_t BACKGROUND_TICK_PERIOD_MS = 25;
static uint32_t g_backgroundTickMs;
static uint32_t g_backgroundSecondTickMs;

static void onBackgroundThreadMessage(BackgroundThreadMessage type, uint32_t param) {
    int err;

    switch (type) {
    case BACKGROUND_MESSAGE_ETHERNET_CONNECTED:
        ethernet::onConnected(param != 0);
        break;
    case BACKGROUND_MESSAGE_SCRIPT_LOAD:
        scripting::loadScript(nullptr);
        break;
    case BACKGROUND_MESSAGE_SCRIPT_STOP:
        scripting::stopScript();
        break;
    case BACKGROUND_MESSAGE_SCRIPT_ENDED:
        scripting::onPluginScriptEnded(param);
        break;
    case BACKGROUND_MESSAGE_FLOW_FLUSH_TO_DEBUGGER:
        flow::flushToDebuggerMessage();
        break;
    case BACKGROUND_MESSAGE_SAVE_LIST:
        list::onSaveListMessage(param);
        break;
    case BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION:
        dlog_record::stateTransition(param);
        break;
    case BACKGROUND_MESSAGE_DLOG_SHOW_FILE:
        dlog_view::openFile(nullptr);
        break;
    case BACKGROUND_MESSAGE_DLOG_LOAD_SAMPLES:
        dlog_view::loadSamples();
        break;
    case BACKGROUND_MESSAGE_DLOG_LOAD_BOOKMARKS:
        dlog_view::loadBookmarks();
        break;
    case BACKGROUND_MESSAGE_DLOG_UPLOAD_FILE:
        dlog_view::uploadFile();
        break;
    case BACKGROUND_MESSAGE_ABORT_DOWNLOADING:
        file_transfer::abortDownload();
        break;
    case BACKGROUND_MESSAGE_SCREENSHOT:
        gui::saveScreenshot();
        break;
    case BACKGROUND_MESSAGE_FILE_MANAGER_LOAD_DIRECTORY:
        gui::file_manager::doLoadDirectory();
        break;
    case BACKGROUND_MESSAGE_FILE_MANAGER_UPLOAD_FILE:
        gui::file_manager::uploadFile();
        break;
    case BACKGROUND_MESSAGE_FILE_MANAGER_OPEN_IMAGE_FILE:
        gui::file_manager::openImageFile();
        break;
    case BACKGROUND_MESSAGE_FILE_MANAGER_DELETE_FILE:
        gui::file_manager::deleteFile();
        break;
    case BACKGROUND_MESSAGE_FILE_MANAGER_RENAME_FILE:
        gui::file_manager::doRenameFile();
        break;
    case BACKGROUND_MESSAGE_SCRIPTS_LOAD:
        gui::scripts_page::doLoad();
        break;
    case BACKGROUND_MESSAGE_SHUTDOWN:
        g_isBackgroundThreadAlive = false;
        break;
    case BACKGROUND_MESSAGE_PROFILE_SAVE:
        profile::saveIfDirty();
        break;
    case BACKGROUND_MESSAGE_RECALL_PROFILE:
        if (!profile::recallFromLocation(param, 0, false, &err)) {
            scpi::generateError(err);
        }
        break;
    case BACKGROUND_MESSAGE_LOAD_PROFILE:
        profile::loadProfileParametersToCache(param);
        break;
    case BACKGROUND_MESSAGE_USER_PROFILES_PAGE_SAVE:
        gui::UserProfilesPage::doSaveProfile();
        break;
    case BACKGROUND_MESSAGE_USER_PROFILES_PAGE_RECALL:
        gui::UserProfilesPage::doRecallProfile();
        break;
    case BACKGROUND_MESSAGE_USER_PROFILES_PAGE_IMPORT:
        gui::UserProfilesPage::doImportProfile();
        break;
    case BACKGROUND_MESSAGE_USER_PROFILES_PAGE_EXPORT:
        gui::UserProfilesPage::doExportProfile();
        break;
    case BACKGROUND_MESSAGE_USER_PROFILES_PAGE_DELETE:
        gui::UserProfilesPage::doDeleteProfile();
        break;
    case BACKGROUND_MESSAGE_USER_PROFILES_PAGE_EDIT_NAME:
        gui::UserProfilesPage::doEditName();
        break;
    case BACKGROUND_MESSAGE_SOUND_TICK:
        sound::tick();
        break;
    case BACKGROUND_MESSAGE_GENERATE_ERROR:
        scpi::onGenerateErrorMessage(param);
        break;
    case BACKGROUND_MESSAGE_AUTO_START_SCRIPT:
        scripting::autoStart();
        break;
    case BACKGROUND_MESSAGE_AUTO_RECALL:
        autoRecall();
        g_autoRecallFinished = true;
        break;
    case BACKGROUND_MESSAGE_SCPI_RUN_BUILTIN:
        scpi::runPendingBuiltins();
        break;
    }
}

static void backgroundThreadTick() {
    g_backgroundTickMs = millis();

    event_queue::tick();

    sound::tick();

    scpi::tickPendingOperations();

    if (g_backgroundTickMs - g_backgroundSecondTickMs >= 1000) {
        g_backgroundSecondTickMs = g_backgroundTickMs;

        ontime::g_systemCounter.tick();
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
                ontime::g_moduleCounters[slotIndex].tick();
            }
        }

        platform::battery::tick();

        software_update::tick();

        // it can be set on the desktop
        datetime::updateTimeZone();
    }

    dlog_record::tick();

    hmi::tick();

    uart::tick();

    dlog_view::tick();
}

static void backgroundThreadOneIter() {
    ThreadMessage<BackgroundThreadMessage> message;
    while (g_backgroundMessageQueue.get(message, BACKGROUND_TICK_PERIOD_MS)) {
        onBackgroundThreadMessage(message.type, message.param);

        if (!g_isBackgroundThreadAlive) {
            // shutdown, no more ticks
            return;
        }

        // the tick is due: don't wait for the queue to become empty (e.g. a
        // flow that executes SCPI in a loop would starve the tick)
        if (millis() - g_backgroundTickMs >= BACKGROUND_TICK_PERIOD_MS) {
            break;
        }
    }

    backgroundThreadTick();
}

static void backgroundThreadMain() {
    while (g_isBackgroundThreadAlive) {
        backgroundThreadOneIter();
    }
}

void startBackgroundThread() {
    g_isBackgroundThreadAlive = true;
    g_backgroundTickMs = millis();
    g_backgroundSecondTickMs = g_backgroundTickMs;
    g_backgroundThread.start("background", backgroundThreadMain);
}

bool isBackgroundThread() {
    return g_backgroundThread.isCurrent();
}

bool isBackgroundThreadAlive() {
    return g_isBackgroundThreadAlive;
}

void sendMessageToBackgroundThread(BackgroundThreadMessage messageType, uint32_t messageParam) {
    g_backgroundMessageQueue.put({ messageType, messageParam });
}

////////////////////////////////////////////////////////////////////////////////
// SCPI thread

static Thread g_scpiThread;
static MessageQueue<ThreadMessage<ScpiThreadMessage>> g_scpiMessageQueue;

static void onScpiThreadMessage(ScpiThreadMessage type, uint32_t param) {
    switch (type) {
    case SCPI_MESSAGE_SERIAL_LINE_STATE_CHANGED:
        serial::onLineStateChanged(param != 0);
        break;
    case SCPI_MESSAGE_SERIAL_INPUT:
        serial::onInput((char)param);
        break;
    case SCPI_MESSAGE_ETHERNET_CLIENT_CONNECTED:
        ethernet::onClientConnected((int)param);
        break;
    case SCPI_MESSAGE_ETHERNET_CLIENT_DISCONNECTED:
        ethernet::onClientDisconnected((int)param);
        break;
    case SCPI_MESSAGE_ETHERNET_INPUT_AVAILABLE:
        ethernet::onInputAvailable((int)param);
        break;
    case SCPI_MESSAGE_UART_INPUT_AVAILABLE:
        uart::onScpiInputAvailable();
        break;
    case SCPI_MESSAGE_FLOW_EXECUTE:
        flow::executeScpi();
        break;
    case SCPI_MESSAGE_SCRIPT_EXECUTE:
        scripting::executePluginScriptScpi(param);
        break;
    case SCPI_MESSAGE_PUSH_CLIENT_CONNECTED:
        push::onClientConnected((int)param);
        break;
    case SCPI_MESSAGE_PUSH_CLIENT_DISCONNECTED:
        push::onClientDisconnected((int)param);
        break;
    case SCPI_MESSAGE_PUSH_INPUT_AVAILABLE:
        push::onInputAvailable((int)param);
        break;
    }
}

static void scpiThreadMain() {
    ThreadMessage<ScpiThreadMessage> message;
    while (true) {
        if (g_scpiMessageQueue.get(message, WAIT_FOREVER)) {
            onScpiThreadMessage(message.type, message.param);
        }
    }
}

void startScpiThread() {
    g_scpiThread.start("scpi", scpiThreadMain);
}

void sendMessageToScpiThread(ScpiThreadMessage messageType, uint32_t messageParam) {
    g_scpiMessageQueue.put({ messageType, messageParam });
}

} // namespace eez
