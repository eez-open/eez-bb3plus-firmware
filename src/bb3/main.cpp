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

#include <bb3/firmware.h>

#include <assert.h>
#include <stdio.h>

#include <cstdlib>

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <signal.h>
#endif

#include <eez/core/os.h>
#include <eez/gui/thread.h>

#include <bb3/tasks.h>

#include <bb3/platform/encoder.h>

#include <bb3/serial_scpi.h>
#include <bb3/storage/storage.h>

////////////////////////////////////////////////////////////////////////////////

#if !defined(__EMSCRIPTEN__)
static void bootThreadMain();
#endif

////////////////////////////////////////////////////////////////////////////////

#ifdef __EMSCRIPTEN__
void startEmscripten();
#endif

////////////////////////////////////////////////////////////////////////////////

int main(int argc, char **argv) {
#ifdef __EMSCRIPTEN__
    startEmscripten();
#else

#if !defined(_WIN32)
    // A write to a socket (SCPI, debugger, MQTT) whose peer has gone, e.g. a
    // client that disconnected before its response was sent, fails with EPIPE
    // (the connection is then closed) instead of terminating the process.
    signal(SIGPIPE, SIG_IGN);
#endif

    // boots in its own thread: on macOS the GUI loop must run on this thread
    static eez::Thread g_bootThread;
    g_bootThread.start("boot", bootThreadMain);

#if EEZ_GUI_RUNS_ON_MAIN_THREAD
    eez::gui::runOnMainThread();
#endif

    while (!eez::g_shutdown) {
        eez::sleepMs(100);
    }

    // The other threads are still running (the GUI thread draws the last
    // page): the process ends here without the destructors of the static
    // objects, which those threads use (e.g. the caches of the vector fonts).
    // Everything is saved by shutdown().
    fflush(nullptr);
    std::_Exit(EXIT_SUCCESS);

#endif

    return 0;
}

////////////////////////////////////////////////////////////////////////////////

#if !defined(__EMSCRIPTEN__)

// reads stdin, the serial SCPI interface
static void consoleInputThreadMain() {
    using namespace eez;
    sendMessageToScpiThread(SCPI_MESSAGE_SERIAL_LINE_STATE_CHANGED, 1);

    while (1) {
        int ch = getchar();
        if (ch == EOF) {
            break;
        }
        console::put(ch);
    }
}

static void bootThreadMain() {
    eez::boot();

    static eez::Thread g_consoleInputThread;
    g_consoleInputThread.start("console", consoleInputThreadMain);
}

#endif

#ifdef __EMSCRIPTEN__
#include <string>

#include <emscripten.h>
#include <emscripten/bind.h>

#include <eez/gui/gui.h>


void eez_serial_put(int ch) {
    eez::console::put(ch);
}

extern void eez_system_tick();

static int g_initialized = false;

// clang-format off
void mountFileSystem() {
    EM_ASM(
        FS.mkdir("/eez_modular_firmware");
        FS.mount(IDBFS, {}, "/eez_modular_firmware");

        //Module.print("start file sync..");

        //flag to check when data are synchronized
        Module.syncdone = 0;

        FS.syncfs(true, function(err) {
            assert(!err);
            //Module.print("end file sync..");
            Module.syncdone = 1;
        });
    , 0);
}
// clang-format on

EM_PORT_API(void) mainLoop() {
    if (emscripten_run_script_int("Module.syncdone") == 1) {
        if (!g_initialized) {
            g_initialized = true;
            eez::boot();
            eez::gui::guiInit();
        } else {
            eez_system_tick();

            while (1) {
                int ch = getchar();
                if (ch == 0 || ch == EOF) {
                    break;
                }
                eez_serial_put(ch);
            }

            // clang-format off
            EM_ASM(
                if (Module.syncdone) {
                    //Module.print("Start File sync..");
                    Module.syncdone = 0;

                    FS.syncfs(false, function(err) {
                        assert(!err);
                        //Module.print("End File sync..");
                        Module.syncdone = 1;
                    });
                }
            , 0);
            // clang-format on
        }
    }
}

void startEmscripten() {
    mountFileSystem();
}

std::string getExceptionMessage(intptr_t exceptionPtr) {
    return std::string(reinterpret_cast<std::exception *>(exceptionPtr)->what());
}

void onDebuggerClientConnected() {
    using namespace eez::gui;
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_DEBUGGER_CLIENT_CONNECTED);
}

void onDebuggerClientDisconnected() {
    using namespace eez::gui;
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_DEBUGGER_CLIENT_DISCONNECTED);
}

EMSCRIPTEN_BINDINGS(Bindings) {
    emscripten::function("getExceptionMessage", &getExceptionMessage);
    emscripten::function("onDebuggerClientConnected", &onDebuggerClientConnected);
    emscripten::function("onDebuggerClientDisconnected", &onDebuggerClientDisconnected);
};

#endif
