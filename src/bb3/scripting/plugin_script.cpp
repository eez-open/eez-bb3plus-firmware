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

#include <string.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <eez/core/util.h>

#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/event_queue.h>
#include <bb3/tasks.h>
#include <bb3/scpi/scpi.h>
#include <bb3/storage/storage.h>

#include <bb3/scripting/plugin_script.h>
#include <bb3/scripting/script_gui.h>

using namespace eez;

// One script run by a plugin, the bb3_script_t of script-plugin.h.
struct bb3_script {
    bb3_script() : registers(), userContext(), inputBuffer(), errorQueueData() {
        userContext.registers = registers;
    }

    const bb3_script_plugin_t *plugin = nullptr;
    // the path in the file system of the OS
    std::string realPath;
    // the file name, for the messages
    std::string name;

    // join and detach (the background thread and the shutdown)
    std::mutex threadMutex;
    std::thread thread;

    // run() of the plugin runs; under runMutex, so stop() of the plugin is
    // never called after run() returned
    std::mutex runMutex;
    bool running = false;

    // the stop, it wakes up sleep()
    std::atomic<bool> stopping{false};
    std::mutex stopMutex;
    std::condition_variable stopCondition;

    bool errorReported = false;

    // The SCPI context of the script. scpi() hands the message to the SCPI
    // thread (executePluginScriptScpi) and waits until scpiDone.
    scpi_t context;
    scpi_reg_val_t registers[eez::scpi::SCPI_USER_REG_COUNT];
    eez::scpi::scpi_user_context_t userContext;
    char inputBuffer[SCPI_PARSER_INPUT_BUFFER_LENGTH];
    scpi_error_t errorQueueData[SCPI_PARSER_ERROR_QUEUE_SIZE + 1];
    std::string message;
    std::string output;
    std::vector<int16_t> errors;
    std::mutex scpiMutex;
    std::condition_variable scpiCondition;
    bool scpiDone = false;
    // given to the plugin by scpi()
    std::string response;
};

namespace eez {
namespace scripting {

static bb3_script g_scripts[MAX_PLUGIN_SCRIPTS];

// how long the shutdown waits for a stopped script (the Python plugin kills
// its process 2 s after the stop)
static const uint32_t SHUTDOWN_WAIT_MS = 3000;

static uint32_t getScriptIndex(bb3_script *script) {
    return (uint32_t)(script - g_scripts);
}

////////////////////////////////////////////////////////////////////////////////
// The SCPI interface of the script contexts: the output and the errors of the
// message go to the script, the debug log has them too (scpi::input).

static bb3_script *findScript(scpi_t *context) {
    for (auto &script : g_scripts) {
        if (&script.context == context) {
            return &script;
        }
    }
    return nullptr;
}

static size_t scpiWrite(scpi_t *context, const char *data, size_t len) {
    findScript(context)->output.append(data, len);
    return len;
}

static int scpiError(scpi_t *context, int_fast16_t err) {
    if (err != 0) {
        findScript(context)->errors.push_back((int16_t)err);
        if (err == SCPI_ERROR_INPUT_BUFFER_OVERRUN) {
            scpi::onBufferOverrun(*context);
        }
    }
    return 0;
}

static scpi_result_t scpiControl(scpi_t *context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val) {
    return SCPI_RES_OK;
}

static scpi_result_t scpiFlush(scpi_t *context) {
    return SCPI_RES_OK;
}

static scpi_result_t scpiReset(scpi_t *context) {
    return eez::reset() ? SCPI_RES_OK : SCPI_RES_ERR;
}

static scpi_interface_t g_scpiInterface = {
    scpiError, scpiWrite, scpiControl, scpiFlush, scpiReset,
};

void executePluginScriptScpi(uint32_t scriptIndex) {
    if (scriptIndex >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    bb3_script &script = g_scripts[scriptIndex];

    script.output.clear();
    script.errors.clear();
    scpi::input(script.context, script.message.data(), script.message.size());
    scpi::input(script.context, "\r\n", 2);

    {
        std::lock_guard<std::mutex> lock(script.scpiMutex);
        script.scpiDone = true;
    }
    script.scpiCondition.notify_all();
}

////////////////////////////////////////////////////////////////////////////////
// The host functions (bb3_script_host_t)

static const char *hostGetFilePath(bb3_script_t *script) {
    return script->realPath.c_str();
}

static int hostScpi(bb3_script_t *script, const char *message, const char **response, size_t *responseLength) {
    script->response.clear();

    // the built-in commands need the background thread, which stops in
    // the shutdown
    if (g_shutdownInProgress) {
        *response = script->response.c_str();
        *responseLength = 0;
        return SCPI_ERROR_EXECUTION_ERROR;
    }

    script->message = message;
    {
        std::lock_guard<std::mutex> lock(script->scpiMutex);
        script->scpiDone = false;
    }
    sendMessageToScpiThread(SCPI_MESSAGE_SCRIPT_EXECUTE, getScriptIndex(script));
    {
        std::unique_lock<std::mutex> lock(script->scpiMutex);
        script->scpiCondition.wait(lock, [script] { return script->scpiDone; });
    }

    // libscpi ends the response with "\r\n"
    script->response = script->output;
    while (!script->response.empty() && (script->response.back() == '\n' || script->response.back() == '\r')) {
        script->response.pop_back();
    }

    *response = script->response.c_str();
    *responseLength = script->response.size();
    return script->errors.empty() ? 0 : script->errors[0];
}

static int hostSleep(bb3_script_t *script, uint32_t ms) {
    std::unique_lock<std::mutex> lock(script->stopMutex);
    bool stopped = script->stopCondition.wait_for(lock, std::chrono::milliseconds(ms), [script] {
        return script->stopping.load();
    });
    return stopped ? 1 : 0;
}

static int hostIsStopping(bb3_script_t *script) {
    return script->stopping ? 1 : 0;
}

static void hostLog(bb3_script_t *script, bb3_script_log_severity_t severity, const char *message) {
    if (severity == BB3_SCRIPT_LOG_ERROR) {
        DebugLogError(debug_log::LEVEL_BASIC, "script", "%s: %s", script->name.c_str(), message);
    } else if (severity == BB3_SCRIPT_LOG_WARNING) {
        DebugLogWarning(debug_log::LEVEL_BASIC, "script", "%s: %s", script->name.c_str(), message);
    } else {
        DebugLogInfo(debug_log::LEVEL_BASIC, "script", "%s: %s", script->name.c_str(), message);
    }
}

static void hostError(bb3_script_t *script, const char *message) {
    if (script->errorReported) {
        return;
    }
    script->errorReported = true;

    DebugLogError(debug_log::LEVEL_BASIC, "script", "Script error: %s: %s", script->name.c_str(), message);

    char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
    stringCopy(text, sizeof(text), "Script error: ");
    stringAppendString(text, sizeof(text), message);
    event_queue::pushModuleEvent(event_queue::EVENT_TYPE_ERROR, text);
}

static int hostGuiOpen(bb3_script_t *script, const char *resPath) {
    return scriptGuiOpen(getScriptIndex(script), resPath);
}

static int hostGuiSet(bb3_script_t *script, const char *name, const bb3_script_value_t *value) {
    return scriptGuiSet(getScriptIndex(script), name, value);
}

static int hostGuiGet(bb3_script_t *script, const char *name, bb3_script_value_t *value) {
    return scriptGuiGet(getScriptIndex(script), name, value);
}

static int hostGuiShowPage(bb3_script_t *script, const char *pageName) {
    return scriptGuiShowPage(getScriptIndex(script), pageName);
}

static void hostGuiClose(bb3_script_t *script) {
    scriptGuiClose(getScriptIndex(script));
}

static int hostWaitEvent(bb3_script_t *script, bb3_script_event_t *event, uint32_t timeoutMs) {
    return scriptGuiWaitEvent(getScriptIndex(script), event, timeoutMs);
}

static void hostGuiMessage(bb3_script_t *script, bb3_script_message_type_t type, const char *text) {
    scriptGuiMessage(getScriptIndex(script), type, text);
}

static int hostGuiConfirm(bb3_script_t *script, uint32_t request, const char *text) {
    return scriptGuiConfirm(getScriptIndex(script), request, text);
}

static int hostGuiSelect(bb3_script_t *script, uint32_t request, const char *const *options, uint32_t count, int32_t defaultIndex) {
    return scriptGuiSelect(getScriptIndex(script), request, options, count, defaultIndex);
}

static int hostGuiInputNumber(bb3_script_t *script, uint32_t request, const char *label, const char *unit, double min, double max, double value) {
    return scriptGuiInputNumber(getScriptIndex(script), request, label, unit, min, max, value);
}

static int hostGuiInputInteger(bb3_script_t *script, uint32_t request, const char *label, int64_t min, int64_t max, int64_t value) {
    return scriptGuiInputInteger(getScriptIndex(script), request, label, min, max, value);
}

static int hostGuiInputText(bb3_script_t *script, uint32_t request, const char *label, uint32_t minChars, uint32_t maxChars, const char *value) {
    return scriptGuiInputText(getScriptIndex(script), request, label, minChars, maxChars, value);
}

static const bb3_script_host_t g_host = {
    hostGetFilePath,
    hostScpi,
    hostSleep,
    hostIsStopping,
    hostLog,
    hostError,
    hostGuiOpen,
    hostGuiSet,
    hostGuiGet,
    hostGuiShowPage,
    hostGuiClose,
    hostWaitEvent,
    hostGuiMessage,
    hostGuiConfirm,
    hostGuiSelect,
    hostGuiInputNumber,
    hostGuiInputInteger,
    hostGuiInputText,
};

////////////////////////////////////////////////////////////////////////////////

static void scriptThreadMain(bb3_script *script) {
    DebugLogInfo(debug_log::LEVEL_BASIC, "script", "Script started: %s (%s)", script->name.c_str(), script->plugin->language);

    script->plugin->run(script, &g_host);

    // the GUI of the script closes with it
    scriptGuiReset(getScriptIndex(script));

    if (script->stopping) {
        DebugLogInfo(debug_log::LEVEL_BASIC, "script", "Script stopped: %s", script->name.c_str());
    } else {
        DebugLogInfo(debug_log::LEVEL_BASIC, "script", "Script ended: %s", script->name.c_str());
    }

    {
        std::lock_guard<std::mutex> lock(script->runMutex);
        script->running = false;
    }

    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SCRIPT_ENDED, getScriptIndex(script));
}

bool startPluginScript(const char *filePath, const bb3_script_plugin_t *plugin, int *err) {
    bb3_script &script = g_scripts[0];

    {
        // the thread of the previous script hasn't been joined yet
        std::lock_guard<std::mutex> lock(script.threadMutex);
        if (script.thread.joinable()) {
            *err = SCPI_ERROR_SCRIPT_ENGINE_ALREADY_RUNNING;
            return false;
        }
    }

    if (!storage::exists(filePath, err)) {
        return false;
    }

    char name[MAX_PATH_LENGTH + 1];
    getFileName(filePath, name, sizeof(name));

    script.plugin = plugin;
    script.realPath = storage::getRealPath(filePath);
    script.name = name;
    script.stopping = false;
    script.errorReported = false;

    // no GUI, no events of the previous run
    scriptGuiReset(0);

    // a new context for every run: no errors, the default channel
    scpi::init(script.context, script.userContext, &g_scpiInterface, script.inputBuffer, sizeof(script.inputBuffer),
               script.errorQueueData, SCPI_PARSER_ERROR_QUEUE_SIZE + 1, "script");

    {
        std::lock_guard<std::mutex> lock(script.runMutex);
        script.running = true;
    }

    std::lock_guard<std::mutex> lock(script.threadMutex);
    script.thread = std::thread(scriptThreadMain, &script);
    return true;
}

void stopPluginScript() {
    for (auto &script : g_scripts) {
        std::lock_guard<std::mutex> lock(script.runMutex);
        if (!script.running) {
            continue;
        }

        {
            std::lock_guard<std::mutex> stopLock(script.stopMutex);
            script.stopping = true;
        }
        script.stopCondition.notify_all();

        if (script.plugin->stop) {
            script.plugin->stop(&script);
        }
    }
}

void joinPluginScript(uint32_t scriptIndex) {
    if (scriptIndex >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    bb3_script &script = g_scripts[scriptIndex];

    std::lock_guard<std::mutex> lock(script.threadMutex);
    if (script.thread.joinable()) {
        script.thread.join();
    }
}

void shutdownPluginScript() {
    stopPluginScript();

    for (auto &script : g_scripts) {
        for (uint32_t waitedMs = 0; waitedMs < SHUTDOWN_WAIT_MS; waitedMs += 10) {
            {
                std::lock_guard<std::mutex> lock(script.runMutex);
                if (!script.running) {
                    break;
                }
            }
            sleepMs(10);
        }

        std::lock_guard<std::mutex> runLock(script.runMutex);
        std::lock_guard<std::mutex> threadLock(script.threadMutex);
        if (script.thread.joinable()) {
            if (script.running) {
                DebugLogError(debug_log::LEVEL_BASIC, "script", "Script didn't stop: %s", script.name.c_str());
                script.thread.detach();
            } else {
                script.thread.join();
            }
        }
    }
}

} // scripting
} // eez
