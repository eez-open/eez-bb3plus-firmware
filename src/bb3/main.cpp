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

#if defined(EEZ_PLATFORM_SIMULATOR)
#include <bb3/platform/simulator/simulator.h>
#endif

////////////////////////////////////////////////////////////////////////////////

static void bootThreadMain();

////////////////////////////////////////////////////////////////////////////////

int main(int argc, char **argv) {
#if defined(EEZ_PLATFORM_SIMULATOR) && !defined(__EMSCRIPTEN__)
    eez::simulator::parseCommandLine(argc, argv);
#endif

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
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

    return 0;
}

////////////////////////////////////////////////////////////////////////////////

#if !defined(__EMSCRIPTEN__)
// reads stdin, the serial SCPI interface
static void consoleInputThreadMain() {
    using namespace eez;

    while (1) {
        int ch = getchar();
        if (ch == EOF) {
            break;
        }
        console::put(ch);
    }
}

#endif

static void bootThreadMain() {
    eez::boot();

    // (the web page has no stdin: it gives the input of the console, see
    // src/emscripten/web-page.cpp)
    eez::sendMessageToScpiThread(eez::SCPI_MESSAGE_SERIAL_LINE_STATE_CHANGED, 1);

#if !defined(__EMSCRIPTEN__)
    static eez::Thread g_consoleInputThread;
    g_consoleInputThread.start("console", consoleInputThreadMain);
#endif
}
