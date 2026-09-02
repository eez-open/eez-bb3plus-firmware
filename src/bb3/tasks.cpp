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

#include <stdio.h> // snprintf

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <chrono>
#include <thread>
#endif

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <eez/core/os.h>

#include <bb3/tasks.h>
#include <eez/flow/flow.h>
#include <bb3/scripting/scripting.h>
#include <eez/core/sound.h>
#include <bb3/hmi.h>
#include <bb3/uart.h>
#include <bb3/usb.h>
#include <bb3/scpi/sequencing.h>

#include <bb3/firmware.h>
#include <bb3/scpi/scpi.h>
#include <bb3/channel_dispatcher.h>
#include <bb3/datetime.h>
#include <bb3/dlog_record.h>
#include <bb3/dlog_view.h>
#if OPTION_ETHERNET
#include <bb3/ethernet_scpi.h>
#endif
#include <bb3/event_queue.h>
#include <bb3/list_program.h>
#include <bb3/ontime.h>
#include <bb3/profile.h>
#include <bb3/sd_card.h>
#include <bb3/serial_scpi.h>
#include <bb3/function_generator.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/file_manager.h>
#include <bb3/gui/page_user_profiles.h>


#include <bb3/mcu/battery.h>

#include <eez/fs/fs.h>
#include <bb3/libs/image/jpeg.h>

////////////////////////////////////////////////////////////////////////////////

namespace eez {

#define CONF_SCREENSHOT_TIMEOUT_MS 2000

////////////////////////////////////////////////////////////////////////////////

void highPriorityThreadMainLoop(void *);

EEZ_THREAD_DECLARE(highPriority, AboveNormal, 4 * 1024);

#define HIGH_PRIORITY_QUEUE_SIZE 100

EEZ_MESSAGE_QUEUE_DECLARE(highPriority, {
	HighPriorityThreadMessage type;
	uint32_t param;
});

////////////////////////////////////////////////////////////////////////////////

void lowPriorityThreadMainLoop(void *);

EEZ_THREAD_DECLARE(lowPriority, Normal, 24 * 1024);

EEZ_MESSAGE_QUEUE_DECLARE(lowPriority, {
	LowPriorityThreadMessage type;
	uint32_t param;
});

static bool g_shutingDown;
static bool g_isLowPriorityThreadAlive;

////////////////////////////////////////////////////////////////////////////////

void scpiThreadMainLoop(void *);

EEZ_THREAD_DECLARE(scpi, Normal, 16 * 1024);

#define SCPI_THREAD_QUEUE_SIZE 50

EEZ_MESSAGE_QUEUE_DECLARE(scpi, {
	LowPriorityThreadMessage type;
	uint32_t param;
});

char g_listFilePath[CH_MAX][MAX_PATH_LENGTH];
bool g_screenshotGenerating;

static uint32_t g_timer1LastTickCountMs;

////////////////////////////////////////////////////////////////////////////////

void initHighPriorityMessageQueue() {
	EEZ_MESSAGE_QUEUE_CREATE(highPriority, HIGH_PRIORITY_QUEUE_SIZE);
}

void startHighPriorityThread() {
	EEZ_THREAD_CREATE(highPriority, highPriorityThreadMainLoop);
}

void highPriorityThreadOneIter();

// Set only in the thread which handles the messages inside
// sendMessageToHighPriorityThread, so only that thread is treated as the high
// priority thread.
thread_local bool g_isForcedHighPriorityThreadMessageHandling = false;

// sendMessageToHighPriorityThread handles the message in the calling thread,
// this makes sure that the work of the high priority thread (message handling
// and tick) is never done in two threads at the same time. Recursive because
// sendMessageToHighPriorityThread can be called while already handling a
// message.
static std::recursive_mutex g_highPriorityThreadMutex;

// Number of threads waiting in sendMessageToHighPriorityThread. High priority
// thread doesn't start the next iteration while there are any, otherwise,
// because it loops without sleeping, it could keep getting the mutex before
// them.
static std::atomic<int> g_highPriorityThreadMutexWaiters(0);

// High priority thread waits at most HIGH_PRIORITY_THREAD_PERIOD between
// iterations, less if it is woken up with wakeUpHighPriorityThread. Without it
// high priority thread would use whole CPU core, because nothing in tick is
// blocking.
static const auto HIGH_PRIORITY_THREAD_PERIOD = std::chrono::microseconds(500);
static std::mutex g_highPriorityThreadWakeUpMutex;
static std::condition_variable g_highPriorityThreadWakeUpCondition;
static bool g_highPriorityThreadWakeUp = false;

static void waitForHighPriorityThreadWakeUp() {
    std::unique_lock<std::mutex> lock(g_highPriorityThreadWakeUpMutex);
    g_highPriorityThreadWakeUpCondition.wait_for(lock, HIGH_PRIORITY_THREAD_PERIOD, [] { return g_highPriorityThreadWakeUp; });
    g_highPriorityThreadWakeUp = false;
}

void wakeUpHighPriorityThread() {
    {
        std::lock_guard<std::mutex> lock(g_highPriorityThreadWakeUpMutex);
        g_highPriorityThreadWakeUp = true;
    }
    g_highPriorityThreadWakeUpCondition.notify_one();
}

void highPriorityThreadMainLoop(void *) {
#ifdef __EMSCRIPTEN__
    highPriorityThreadOneIter();
#else
    g_highPriorityTaskHandle = osThreadGetId();

    while (1) {
        while (g_highPriorityThreadMutexWaiters.load() > 0) {
            std::this_thread::yield();
        }

        highPriorityThreadOneIter();

        waitForHighPriorityThreadWakeUp();
    }
#endif
}

void highPriorityThreadOneIter() {

    std::lock_guard<std::recursive_mutex> lock(g_highPriorityThreadMutex);

    highPriorityMessageQueueObject obj;
    if (EEZ_MESSAGE_QUEUE_GET(highPriority, obj, 0)) {
        onThreadMessage(obj.type, obj.param);

	}

    if (g_isForcedHighPriorityThreadMessageHandling) {
        return;
    }

    tick();
}

bool isHighPriorityThread() {
    if (g_isForcedHighPriorityThreadMessageHandling) {
        return true;
    }
    return !g_isBooted || osThreadGetId() == g_highPriorityTaskHandle;
}

void sendMessageToHighPriorityThread(HighPriorityThreadMessage messageType, uint32_t messageParam, uint32_t timeoutMillisec) {
    if (!g_highPriorityMessageQueueId) {
        return;
    }

    highPriorityMessageQueueObject obj;
    obj.type = messageType;
    obj.param = messageParam;
	EEZ_MESSAGE_QUEUE_PUT(highPriority, obj, timeoutMillisec);

    // force handling of high priority thread messages immediately
    ++g_highPriorityThreadMutexWaiters;
    std::lock_guard<std::recursive_mutex> lock(g_highPriorityThreadMutex);
    --g_highPriorityThreadMutexWaiters;

    bool wasForcedHighPriorityThreadMessageHandling = g_isForcedHighPriorityThreadMessageHandling;
    g_isForcedHighPriorityThreadMessageHandling = true;
    highPriorityThreadOneIter();
    g_isForcedHighPriorityThreadMessageHandling = wasForcedHighPriorityThreadMessageHandling;
}

////////////////////////////////////////////////////////////////////////////////

void initLowPriorityMessageQueue() {
	EEZ_MESSAGE_QUEUE_CREATE(lowPriority, LOW_PRIORITY_THREAD_QUEUE_SIZE);
}

void startLowPriorityThread() {
    g_isLowPriorityThreadAlive = true;
    g_timer1LastTickCountMs = millis();

	EEZ_THREAD_CREATE(lowPriority, lowPriorityThreadMainLoop);
}

void lowPriorityThreadOneIter();

void lowPriorityThreadMainLoop(void *) {
#ifdef __EMSCRIPTEN__
    if (g_isLowPriorityThreadAlive) {
        lowPriorityThreadOneIter();
    }
#else
    g_lowPriorityTaskHandle = osThreadGetId();

    while (g_isLowPriorityThreadAlive) {
    	lowPriorityThreadOneIter();
    }

    while (true) {
    	osDelay(1);
    }
#endif
}

void lowPriorityThreadOneIter() {

    static const uint32_t INTERVAL = 25;
    static uint32_t g_lastTickCountMs;

    lowPriorityMessageQueueObject obj;
	while (EEZ_MESSAGE_QUEUE_GET(lowPriority, obj, INTERVAL)) {
        auto type = obj.type;
        auto param = obj.param;

        if (type < SERIAL_LAST_MESSAGE_TYPE) {
            serial::onQueueMessage(type, param);
        }
#if OPTION_ETHERNET
        else if (type < ETHERNET_LAST_MESSAGE_TYPE) {
            ethernet::onQueueMessage(type, param);
        }
#endif  
        else if (type < SCRIPTING_LAST_MESSAGE_TYPE) {
            scripting::onLowPriorityQueueMessage(type, param);
        }

        else if (type == FLOW_EXECUTE_SCPI ) {
            flow::executeScpi();
        }

        else if (type == FLOW_FLUSH_TO_DEBUGGER_MESSAGE) {
            flow::flushToDebuggerMessage();
        }

        else if (type == THREAD_MESSAGE_SCPI_RUN_BUILTIN) {
            eez::scpi::runPendingBuiltins();
        }

        else {
            if (type == THREAD_MESSAGE_SAVE_LIST) {
                int err;
                if (!list::saveList(param, &g_listFilePath[param][0], &err)) {
                    scpi::generateError(err);
                }
            } else if (type == THREAD_MESSAGE_SHUTDOWN) {
                g_shutingDown = true;
            }
            else if (type == THREAD_MESSAGE_DLOG_STATE_TRANSITION) {
                dlog_record::stateTransition(param);
            } else if (type == THREAD_MESSAGE_DLOG_SHOW_FILE) {
                dlog_view::openFile(nullptr);
            } else if (type == THREAD_MESSAGE_DLOG_LOAD_SAMPLES) {
                dlog_view::loadSamples();
            } else if (type == THREAD_MESSAGE_DLOG_LOAD_BOOKMARKS) {
                dlog_view::loadBookmarks();
            } else if (type == THREAD_MESSAGE_ABORT_DOWNLOADING) {
                scpi::abortDownloading();
            } else if (type == THREAD_MESSAGE_SCREENSHOT) {
                if (!sd_card::isMounted(nullptr, nullptr)) {
                    g_screenshotGenerating = false;
                    scpi::generateError(SCPI_ERROR_MISSING_MASS_MEDIA);
                    return;
                }

                if (dlog_record::isExecuting() && dlog_record::g_recordingParameters.period < 1.0f) {
                    g_screenshotGenerating = false;
                    gui::g_deviceAppContext.infoMessage("Taking a screenshot is not possible during DLOG recording.");
                    return;
                }

                sound::playShutter();

                const uint8_t *screenshotPixels = display::takeScreenshot();

                unsigned char* imageData;
                size_t imageDataSize;

                if (jpegEncode(screenshotPixels, &imageData, &imageDataSize)) {
                    event_queue::pushEvent(SCPI_ERROR_OUT_OF_MEMORY_FOR_REQ_OP);
                    display::releaseScreenshot();
                    g_screenshotGenerating = false;
                    return;
                }

                char filePath[MAX_PATH_LENGTH + 1];
                uint8_t year, month, day, hour, minute, second;
                datetime::getDateTime(year, month, day, hour, minute, second);
                if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_24) {
                    snprintf(filePath, sizeof(filePath), "%s/%02d_%02d_%02d-%02d_%02d_%02d.jpg",
                        SCREENSHOTS_DIR,
                        (int)day, (int)month, (int)year,
                        (int)hour, (int)minute, (int)second);
                } else if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_MDY_24) {
                    snprintf(filePath, sizeof(filePath), "%s/%02d_%02d_%02d-%02d_%02d_%02d.jpg",
                        SCREENSHOTS_DIR,
                        (int)month, (int)day, (int)year,
                        (int)hour, (int)minute, (int)second);
                } else if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_12) {
                    bool am;
                    datetime::convertTime24to12(hour, am);
                    snprintf(filePath, sizeof(filePath), "%s/%02d_%02d_%02d-%02d_%02d_%02d_%s.jpg",
                        SCREENSHOTS_DIR,
                        (int)day, (int)month, (int)year,
                        (int)hour, (int)minute, (int)second, am ? "AM" : "PM");
                } else if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_MDY_12) {
                    bool am;
                    datetime::convertTime24to12(hour, am);
                    snprintf(filePath, sizeof(filePath), "%s/%02d_%02d_%02d-%02d_%02d_%02d_%s.jpg",
                        SCREENSHOTS_DIR,
                        (int)month, (int)day, (int)year,
                        (int)hour, (int)minute, (int)second, am ? "AM" : "PM");
                }

                uint32_t timeout = millis() + CONF_SCREENSHOT_TIMEOUT_MS;
                while (millis() < timeout) {
                    File file;
                    if (file.open(filePath, FILE_CREATE_ALWAYS | FILE_WRITE)) {
                        size_t written = file.write(imageData, imageDataSize);
                        if (written == imageDataSize) {
                            if (file.close()) {
                                // success!
                                gui::g_deviceAppContext.infoMessage("Screenshot saved");
                                event_queue::pushEvent(event_queue::EVENT_INFO_SCREENSHOT_SAVED);
                                onSdCardFileChangeHook(filePath);
                                display::releaseScreenshot();
                                g_screenshotGenerating = false;
                                return;
                            }
                        }
                    }
                }

                // timeout
                display::releaseScreenshot();
                event_queue::pushEvent(SCPI_ERROR_MASS_STORAGE_ERROR);
            } else if (type == THREAD_MESSAGE_FILE_MANAGER_LOAD_DIRECTORY) {
                file_manager::doLoadDirectory();
            } else if (type == THREAD_MESSAGE_FILE_MANAGER_UPLOAD_FILE) {
                file_manager::uploadFile();
            } else if (type == THREAD_MESSAGE_FILE_MANAGER_OPEN_IMAGE_FILE) {
                file_manager::openImageFile();
            } else if (type == THREAD_MESSAGE_FILE_MANAGER_DELETE_FILE) {
                file_manager::deleteFile();
            } else if (type == THREAD_MESSAGE_FILE_MANAGER_RENAME_FILE) {
                file_manager::doRenameFile();
            } else if (type == THREAD_MESSAGE_DLOG_UPLOAD_FILE) {
                dlog_view::uploadFile();
            } else if (type == THREAD_MESSAGE_PROFILE_SAVE) {
                profile::saveIfDirty();
            } else if (type == THREAD_MESSAGE_RECALL_PROFILE) {
                int err;
                if (!profile::recallFromLocation(param, 0, false, &err)) {
                    scpi::generateError(err);
                }
            } else if (type == THREAD_MESSAGE_LOAD_PROFILE) {
                profile::loadProfileParametersToCache(param);
            } else if (type == THREAD_MESSAGE_USER_PROFILES_PAGE_SAVE) {
                gui::UserProfilesPage::doSaveProfile();
            } else if (type == THREAD_MESSAGE_USER_PROFILES_PAGE_RECALL) {
                gui::UserProfilesPage::doRecallProfile();
            } else if (type == THREAD_MESSAGE_USER_PROFILES_PAGE_IMPORT) {
                gui::UserProfilesPage::doImportProfile();
            } else if (type == THREAD_MESSAGE_USER_PROFILES_PAGE_EXPORT) {
                gui::UserProfilesPage::doExportProfile();
            } else if (type == THREAD_MESSAGE_USER_PROFILES_PAGE_DELETE) {
                gui::UserProfilesPage::doDeleteProfile();
            } else if (type == THREAD_MESSAGE_USER_PROFILES_PAGE_EDIT_REMARK) {
                gui::UserProfilesPage::doEditRemark();
            } else if (type == THREAD_MESSAGE_SOUND_TICK) {
                sound::tick();
            } else if (type == THREAD_MESSAGE_SELECT_USB_MODE) {
                usb::selectUsbMode(param, g_otgMode);
            } else if (type == THREAD_MESSAGE_SELECT_USB_DEVICE_CLASS) {
                usb::selectUsbDeviceClass(param);
            } 
            else if (type == THREAD_MESSAGE_GENERATE_ERROR) {
                scpi::generateError(param);
            } else if (type == THREAD_MESSAGE_LOAD_CUSTOM_LOGO) {
                gui::loadCustomLogo();
            } else if (type == THREAD_MESSAGE_AUTO_START_SCRIPT) {
            	scripting::autoStart();
            } else if (type == THREAD_MESSAGE_AUTO_RECALL) {
                autoRecall();
                g_autoRecallFinished = true;
            } 
        }

        uint32_t diffMs = millis() - g_lastTickCountMs;
        if (diffMs < INTERVAL) {
            return;
        }

        // tick is due, don't wait for the message queue to become empty
        // (e.g. a flow that executes SCPI in a loop would starve the tick)
        break;
    }

    g_lastTickCountMs = millis();

    if (g_shutingDown) {
        g_isLowPriorityThreadAlive = false;
        return;
    }
    uint32_t tickCountMs = millis();
    int32_t diff = tickCountMs - g_timer1LastTickCountMs;

    event_queue::tick();

    sound::tick();

    if (diff >= 1000L) { // 1 sec
        g_timer1LastTickCountMs = tickCountMs;

        profile::tick();

        ontime::g_mcuCounter.tick();
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE) {
                ontime::g_moduleCounters[slotIndex].tick();
            }
        }

        mcu::battery::tick();
    }

    eez::dlog_record::fileWrite();

    eez::hmi::tick();

    uart::tick();

    dlog_view::tick();

    return;
}

bool isLowPriorityThreadAlive() {
    return g_isLowPriorityThreadAlive;
}

bool isLowPriorityThread() {
    return osThreadGetId() == g_lowPriorityTaskHandle;
}

////////////////////////////////////////////////////////////////////////////////
// SCPI thread

static bool isScpiThreadMessage(LowPriorityThreadMessage type) {
#ifdef __EMSCRIPTEN__
    // no threads, everything stays in the low priority thread
    (void)type;
    return false;
#else
    return
        type < SERIAL_LAST_MESSAGE_TYPE ||
        type == ETHERNET_CLIENT_CONNECTED ||
        type == ETHERNET_CLIENT_DISCONNECTED ||
        type == ETHERNET_INPUT_AVAILABLE ||
        type == SCRIPTING_EXECUTE_SCPI ||
        type == FLOW_EXECUTE_SCPI ||
        type == UART_SCPI_INPUT_AVAILABLE;
#endif
}

void initScpiMessageQueue() {
#ifndef __EMSCRIPTEN__
	EEZ_MESSAGE_QUEUE_CREATE(scpi, SCPI_THREAD_QUEUE_SIZE);
#endif
}

void startScpiThread() {
#ifndef __EMSCRIPTEN__
	EEZ_THREAD_CREATE(scpi, scpiThreadMainLoop);
#endif
}

void scpiThreadMainLoop(void *) {

    g_scpiTaskHandle = osThreadGetId();

    while (true) {
        scpiMessageQueueObject obj;
        if (!EEZ_MESSAGE_QUEUE_GET(scpi, obj, 100)) {
            continue;
        }

        auto type = obj.type;
        auto param = obj.param;

        if (type < SERIAL_LAST_MESSAGE_TYPE) {
            serial::onQueueMessage(type, param);
        }
#if OPTION_ETHERNET
        else if (type < ETHERNET_LAST_MESSAGE_TYPE) {
            ethernet::onQueueMessage(type, param);
        }
#endif
        else if (type == SCRIPTING_EXECUTE_SCPI) {
            scripting::onLowPriorityQueueMessage(type, param);
        } else if (type == FLOW_EXECUTE_SCPI) {
            flow::executeScpi();
        } else if (type == UART_SCPI_INPUT_AVAILABLE) {
            uart::onScpiInputAvailable();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

void sendMessageToLowPriorityThread(LowPriorityThreadMessage messageType, uint32_t messageParam, uint32_t timeoutMillisec) {
    if (isScpiThreadMessage(messageType) && g_scpiMessageQueueId) {
        scpiMessageQueueObject obj;
        obj.type = messageType;
        obj.param = messageParam;
        EEZ_MESSAGE_QUEUE_PUT(scpi, obj, timeoutMillisec);
        return;
    }

    if (!g_lowPriorityMessageQueueId) {
        return;
    }

    lowPriorityMessageQueueObject obj;
    obj.type = messageType;
    obj.param = messageParam;
	EEZ_MESSAGE_QUEUE_PUT(lowPriority, obj, timeoutMillisec);
}

} // namespace eez
