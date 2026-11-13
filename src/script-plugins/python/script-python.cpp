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

// The Python script language plugin. Each script runs in its own Python
// process, the helper: the Python of the OS (python3 on the PATH; on Windows
// the embeddable Python in the python folder next to the plugin), or the one
// EEZ_BB3_PYTHON names (a venv). The helper runs script-python/runner.py,
// which runs the script with the bb3 package (script-python/bb3).
//
// The messages between the plugin and the helper go over the helper's stdin
// and stdout: each one is a JSON object, after its length (4 bytes, little
// endian).
//
//   helper -> plugin
//     {"type":"scpi","id":1,"message":"VOLT?"}
//     {"type":"log","severity":"info","message":"..."}   (also "warning", "error")
//     {"type":"error","message":"ZeroDivisionError: ...","traceback":"..."}
//     {"type":"gui_open","id":2,"path":"/.../demo.res"}
//     {"type":"gui_set","id":3,"name":"voltage","value":3.3}
//     {"type":"gui_get","id":4,"name":"voltage"}
//     {"type":"gui_show_page","id":5,"name":"settings"}
//     {"type":"gui_close","id":6}
//     {"type":"gui_message","id":7,"severity":"info","text":"Done"}   (also "error")
//     {"type":"gui_confirm","id":8,"text":"Discharge now?"}
//     {"type":"gui_select","id":9,"options":["A","B"],"default":0}
//     {"type":"gui_input","id":10,"kind":"number","label":"Voltage","unit":"V",
//      "min":0,"max":40,"value":12}   (kind "integer": min, max, value;
//      "text": min_chars, max_chars, value)
//
//   plugin -> helper
//     {"type":"scpi_result","id":1,"error":0,"response":"3.000"}
//     {"type":"gui_result","id":4,"error":0,"value":3.3}    (value: gui_get)
//     {"type":"change","name":"voltage","value":3.5}
//     {"type":"action","name":"start"}
//     {"type":"closed"}
//     {"type":"dialog_result","request":8,"value":true}    (value null: canceled)
//     {"type":"stop"}
//
// A dialog: its request is the id of its message; gui_result says whether
// it is shown, dialog_result comes with the answer.
//
// A value is a JSON boolean, number or string (the host converts it to the
// type of the variable).
//
// The helper's stderr goes to the debug log as warnings. The stop: the stop
// message (the script gets KeyboardInterrupt), and if the helper hasn't ended
// after STOP_GRACE_MS, it is killed with the processes it started.

#include <stdio.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "script-plugin.h"

#include "helper_process.h"
#include "json.h"

namespace script_python {

static const uint32_t STOP_GRACE_MS = 2000;

static const uint32_t MAX_MESSAGE_LENGTH = 16 * 1024 * 1024;

// a line of stderr longer than this goes to the debug log in parts
static const size_t MAX_STDERR_LINE = 4096;

class Session {
public:
    Session(bb3_script_t *script, const bb3_script_host_t *host) : m_script(script), m_host(host) {}

    void run();

    // from another thread, doesn't wait
    void requestStop();

private:
    bb3_script_t *m_script;
    const bb3_script_host_t *m_host;

    HelperProcess m_process;

    // the run thread and the stopper thread send
    std::mutex m_sendMutex;

    std::mutex m_mutex;
    std::condition_variable m_condition;
    bool m_stopRequested = false;
    bool m_ended = false;
    // the helper was killed after the stop
    bool m_killed = false;

    // the helper has ended, the stderr thread ends when stderr is quiet
    std::atomic<bool> m_stderrFinishing{ false };

    // the helper reported the error of the script
    bool m_errorReceived = false;

    bool send(const std::string &message);
    // false at the end, or with protocolError set on a bad message
    bool receive(std::string &message, bool &protocolError);
    void handleMessage(const JsonObject &message);
    void stopperThread();
    void stderrThread();
    void eventThread();
    void logStderrLine(std::string line);
};

void Session::run() {
    std::string pluginFolder = getPluginFolder();

    std::string python = getEnvironmentVariable("EEZ_BB3_PYTHON");
    if (python.empty()) {
#if defined(_WIN32)
        std::string embedded = pluginFolder + "\\python\\python.exe";
        python = fileExists(embedded) ? embedded : "python.exe";
#else
        python = "python3";
#endif
    }

    std::string runner = pluginFolder + PATH_SEPARATOR + "script-python" + PATH_SEPARATOR + "runner.py";

    // -B: no __pycache__ folders next to the scripts; -X utf8: UTF-8 for the
    // files of the script on every OS, as on the CM5
    std::vector<std::string> argv = { python, "-B", "-X", "utf8", runner, m_host->get_file_path(m_script) };

    std::string error;
    if (!m_process.start(argv, error)) {
        m_host->error(m_script, ("Can't start " + python + ": " + error).c_str());
        return;
    }
    m_host->log(m_script, BB3_SCRIPT_LOG_INFO, ("Python: " + python).c_str());

    std::thread stderrReader(&Session::stderrThread, this);
    std::thread stopper(&Session::stopperThread, this);
    std::thread events(&Session::eventThread, this);

    bool protocolError = false;
    std::string text;
    while (receive(text, protocolError)) {
        JsonObject message;
        if (!parseJsonObject(text.data(), text.size(), message)) {
            protocolError = true;
            break;
        }
        handleMessage(message);
    }
    if (protocolError) {
        m_process.kill();
    }

    ExitStatus status = m_process.wait();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_ended = true;
    }
    m_condition.notify_all();
    stopper.join();
    events.join();
    m_stderrFinishing = true;
    stderrReader.join();

    if (m_killed) {
        m_host->log(m_script, BB3_SCRIPT_LOG_WARNING, "Python didn't stop in 2 s and was killed");
    } else if (protocolError) {
        m_host->error(m_script, "Bad message from Python");
    } else if (!m_errorReceived && (status.code != 0 || status.signal != 0)) {
        char text[64];
        if (status.signal != 0) {
            snprintf(text, sizeof(text), "Python ended by signal %d", status.signal);
        } else if (status.code < 0 || status.code > 255) {
            snprintf(text, sizeof(text), "Python exited with code 0x%08X", (unsigned)status.code);
        } else {
            snprintf(text, sizeof(text), "Python exited with code %d", status.code);
        }
        m_host->error(m_script, text);
    }
}

void Session::requestStop() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopRequested = true;
    }
    m_condition.notify_all();
}

bool Session::send(const std::string &message) {
    uint32_t length = (uint32_t)message.size();
    unsigned char header[4] = { (unsigned char)length, (unsigned char)(length >> 8), (unsigned char)(length >> 16),
                                (unsigned char)(length >> 24) };
    std::lock_guard<std::mutex> lock(m_sendMutex);
    return m_process.write(header, sizeof(header)) && m_process.write(message.data(), message.size());
}

bool Session::receive(std::string &message, bool &protocolError) {
    unsigned char header[4];
    if (!m_process.read(header, sizeof(header))) {
        return false;
    }
    uint32_t length = header[0] | (header[1] << 8) | (header[2] << 16) | ((uint32_t)header[3] << 24);
    if (length > MAX_MESSAGE_LENGTH) {
        protocolError = true;
        return false;
    }
    message.resize(length);
    if (length > 0 && !m_process.read(&message[0], length)) {
        protocolError = true;
        return false;
    }
    return true;
}

// a value of the host in a message
static void writeValue(JsonWriter &writer, const char *name, const bb3_script_value_t &value) {
    switch (value.type) {
    case BB3_SCRIPT_VALUE_BOOLEAN:
        writer.field(name, value.boolean != 0);
        break;
    case BB3_SCRIPT_VALUE_INTEGER:
        writer.field(name, (int64_t)value.integer);
        break;
    case BB3_SCRIPT_VALUE_NUMBER:
        writer.field(name, value.number);
        break;
    case BB3_SCRIPT_VALUE_STRING:
        writer.field(name, value.string ? value.string : "");
        break;
    default:
        writer.nullField(name);
    }
}

// the value of a message for the host; an integral number is an integer
static bb3_script_value_t readValue(const JsonObject &message, const char *name, std::string &string) {
    bb3_script_value_t value = {};
    auto it = message.find(name);
    if (it == message.end()) {
        return value;
    }
    const JsonValue &json = it->second;
    if (json.type == JsonValue::BOOLEAN) {
        value.type = BB3_SCRIPT_VALUE_BOOLEAN;
        value.boolean = json.boolean ? 1 : 0;
    } else if (json.type == JsonValue::NUMBER) {
        if (json.number == (double)(int64_t)json.number && json.number > -9.2e18 && json.number < 9.2e18) {
            value.type = BB3_SCRIPT_VALUE_INTEGER;
            value.integer = (int64_t)json.number;
        } else {
            value.type = BB3_SCRIPT_VALUE_NUMBER;
        }
        value.number = json.number;
    } else if (json.type == JsonValue::STRING) {
        value.type = BB3_SCRIPT_VALUE_STRING;
        string = json.string;
        value.string = string.c_str();
    }
    return value;
}

void Session::handleMessage(const JsonObject &message) {
    std::string type = getString(message, "type");
    int64_t id = (int64_t)getNumber(message, "id", 0);

    if (type == "gui_message" || type == "gui_confirm" || type == "gui_select" || type == "gui_input") {
        int err = 0;
        uint32_t request = (uint32_t)id;
        if (type == "gui_message") {
            m_host->gui_message(m_script,
                                getString(message, "severity") == "error" ? BB3_SCRIPT_MESSAGE_ERROR : BB3_SCRIPT_MESSAGE_INFO,
                                getString(message, "text").c_str());
        } else if (type == "gui_confirm") {
            err = m_host->gui_confirm(m_script, request, getString(message, "text").c_str());
        } else if (type == "gui_select") {
            std::vector<const char *> options;
            auto it = message.find("options");
            if (it != message.end()) {
                for (auto &option : it->second.strings) {
                    options.push_back(option.c_str());
                }
            }
            err = m_host->gui_select(m_script, request, options.data(), (uint32_t)options.size(),
                                     (int32_t)getNumber(message, "default", 0));
        } else {
            std::string kind = getString(message, "kind");
            std::string label = getString(message, "label");
            if (kind == "number") {
                err = m_host->gui_input_number(m_script, request, label.c_str(), getString(message, "unit").c_str(),
                                               getNumber(message, "min", 0), getNumber(message, "max", 0),
                                               getNumber(message, "value", 0));
            } else if (kind == "integer") {
                err = m_host->gui_input_integer(m_script, request, label.c_str(), (int64_t)getNumber(message, "min", 0),
                                                (int64_t)getNumber(message, "max", 0), (int64_t)getNumber(message, "value", 0));
            } else {
                err = m_host->gui_input_text(m_script, request, label.c_str(), (uint32_t)getNumber(message, "min_chars", 0),
                                             (uint32_t)getNumber(message, "max_chars", 0), getString(message, "value").c_str());
            }
        }
        send(JsonWriter().field("type", "gui_result").field("id", id).field("error", (int64_t)err).text());
        return;
    }

    if (type == "gui_open" || type == "gui_set" || type == "gui_get" || type == "gui_show_page" || type == "gui_close") {
        int err = 0;
        bb3_script_value_t value = {};
        if (type == "gui_open") {
            err = m_host->gui_open(m_script, getString(message, "path").c_str());
        } else if (type == "gui_set") {
            std::string string;
            bb3_script_value_t newValue = readValue(message, "value", string);
            err = m_host->gui_set(m_script, getString(message, "name").c_str(), &newValue);
        } else if (type == "gui_get") {
            err = m_host->gui_get(m_script, getString(message, "name").c_str(), &value);
        } else if (type == "gui_show_page") {
            err = m_host->gui_show_page(m_script, getString(message, "name").c_str());
        } else {
            m_host->gui_close(m_script);
        }
        JsonWriter writer;
        writer.field("type", "gui_result").field("id", id).field("error", (int64_t)err);
        if (type == "gui_get" && err == 0) {
            writeValue(writer, "value", value);
        }
        send(writer.text());
        return;
    }

    if (type == "scpi") {
        std::string command = getString(message, "message");
        const char *response = "";
        size_t responseLength = 0;
        int err = m_host->scpi(m_script, command.c_str(), &response, &responseLength);
        send(JsonWriter()
                 .field("type", "scpi_result")
                 .field("id", id)
                 .field("error", (int64_t)err)
                 .field("response", response, responseLength)
                 .text());
    } else if (type == "log") {
        std::string severity = getString(message, "severity");
        m_host->log(m_script,
                    severity == "error"     ? BB3_SCRIPT_LOG_ERROR
                    : severity == "warning" ? BB3_SCRIPT_LOG_WARNING
                                            : BB3_SCRIPT_LOG_INFO,
                    getString(message, "message").c_str());
    } else if (type == "error") {
        m_errorReceived = true;
        std::string traceback = getString(message, "traceback");
        if (!traceback.empty()) {
            m_host->log(m_script, BB3_SCRIPT_LOG_ERROR, traceback.c_str());
        }
        m_host->error(m_script, getString(message, "message").c_str());
    } else {
        m_host->log(m_script, BB3_SCRIPT_LOG_WARNING, ("Unknown message from Python: " + type).c_str());
    }
}

// Sends the stop message after a stop request and kills the helper if it
// hasn't ended after STOP_GRACE_MS.
void Session::stopperThread() {
    std::unique_lock<std::mutex> lock(m_mutex);
    m_condition.wait(lock, [this] { return m_stopRequested || m_ended; });
    if (m_ended) {
        return;
    }

    lock.unlock();
    send(JsonWriter().field("type", "stop").text());
    lock.lock();

    if (!m_condition.wait_for(lock, std::chrono::milliseconds(STOP_GRACE_MS), [this] { return m_ended; })) {
        m_killed = true;
        lock.unlock();
        m_process.kill();
    }
}

// The events of the GUI of the script, to the helper.
void Session::eventThread() {
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_ended) {
                return;
            }
        }
        bb3_script_event_t event;
        if (!m_host->wait_event(m_script, &event, 100)) {
            continue;
        }
        JsonWriter writer;
        if (event.type == BB3_SCRIPT_EVENT_CHANGE) {
            writer.field("type", "change").field("name", event.name ? event.name : "");
            writeValue(writer, "value", event.value);
        } else if (event.type == BB3_SCRIPT_EVENT_ACTION) {
            writer.field("type", "action").field("name", event.name ? event.name : "");
        } else if (event.type == BB3_SCRIPT_EVENT_DIALOG_RESULT) {
            writer.field("type", "dialog_result").field("request", (int64_t)event.request);
            writeValue(writer, "value", event.value);
        } else {
            writer.field("type", "closed");
        }
        send(writer.text());
    }
}

// The helper's stderr (errors of Python itself, output of C code), a debug
// log warning per line.
void Session::stderrThread() {
    std::string pending;
    char buffer[4096];
    for (;;) {
        int n = m_process.readStderr(buffer, sizeof(buffer), 100);
        if (n > 0) {
            pending.append(buffer, n);
            size_t newline;
            while ((newline = pending.find('\n')) != std::string::npos) {
                logStderrLine(pending.substr(0, newline));
                pending.erase(0, newline + 1);
            }
            if (pending.size() > MAX_STDERR_LINE) {
                logStderrLine(pending);
                pending.clear();
            }
        } else if (n == 0) {
            break;
        } else if (m_stderrFinishing) {
            // the helper has ended, but a process it started (one that left
            // its process group) still has stderr open
            break;
        }
    }
    logStderrLine(pending);
}

void Session::logStderrLine(std::string line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (!line.empty()) {
        m_host->log(m_script, BB3_SCRIPT_LOG_WARNING, line.c_str());
    }
}

////////////////////////////////////////////////////////////////////////////////

// the sessions of the running scripts, for stop()
static std::mutex g_sessionsMutex;
static std::map<bb3_script_t *, Session *> g_sessions;

static void pluginRun(bb3_script_t *script, const bb3_script_host_t *host) {
    Session session(script, host);
    {
        std::lock_guard<std::mutex> lock(g_sessionsMutex);
        g_sessions[script] = &session;
    }
    // a stop that came before the session was in g_sessions
    if (host->is_stopping(script)) {
        session.requestStop();
    }

    session.run();

    std::lock_guard<std::mutex> lock(g_sessionsMutex);
    g_sessions.erase(script);
}

static void pluginStop(bb3_script_t *script) {
    std::lock_guard<std::mutex> lock(g_sessionsMutex);
    auto it = g_sessions.find(script);
    if (it != g_sessions.end()) {
        it->second->requestStop();
    }
}

static const char *const g_extensions[] = { ".py", nullptr };

static const bb3_script_plugin_t g_plugin = {
    BB3_SCRIPT_PLUGIN_INTERFACE_VERSION, "Python", g_extensions, pluginRun, pluginStop,
};

} // namespace script_python

extern "C" BB3_SCRIPT_PLUGIN_EXPORT const bb3_script_plugin_t *bb3_script_plugin_get(void) {
    return &script_python::g_plugin;
}
