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
#include <thread>

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <signal.h>
#endif

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <dlfcn.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/resource.h>
#endif

#if !defined(__EMSCRIPTEN__)
#define SDL_MAIN_HANDLED
#include <SDL.h>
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

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include "command_line.h"
#include "power.h"
#endif

////////////////////////////////////////////////////////////////////////////////

static void bootThreadMain();

////////////////////////////////////////////////////////////////////////////////

#if defined(EEZ_PLATFORM_CM5_RASPI)
// How long the shutdown can take when the display is lost.
static const uint32_t DISPLAY_LOST_SHUTDOWN_TIMEOUT_MS = 10000;

// Xlib (not with the Wayland driver of SDL, which ends with SDL_QUIT) calls it when the
// display is lost, and exit() after it: the desktop
// session ends before BB3+ at a logout or a restart of Linux, and after its
// crash. Outputs can be on and nothing is saved yet. exit() would run the
// destructors of the static objects while the other threads use them, so it
// isn't reached. The shutdown is done in another thread, because this one (GUI)
// could hold a lock.
static int onDisplayLost(void *) {
    if (eez::g_isBooted) {
        std::thread([] { eez::shutdown(); }).detach();
        // shutdown() ends the process
        eez::sleepMs(DISPLAY_LOST_SHUTDOWN_TIMEOUT_MS);
    }
    std::_Exit(EXIT_FAILURE);
}

// BB3+ isn't swapped out when the memory runs out: the memory it has used stays there.
// Only without a limit (bb3-plus-system), a limit would make later allocations fail.
static void lockMemory() {
    rlimit limit;
    if (getrlimit(RLIMIT_MEMLOCK, &limit) == 0 && limit.rlim_cur == RLIM_INFINITY) {
        mlockall(MCL_CURRENT | MCL_FUTURE | MCL_ONFAULT);
    }
}

// SIGTERM (systemd stops BB3+, also at the end of the desktop session) and SIGINT: the
// shutdown, in a thread of its own. SDL would make an SDL_QUIT event of it, which the
// GUI thread handles, and that thread can wait for the display. The signals are
// blocked in all the other threads.
static sigset_t g_stopSignals;

static void stopSignalThreadMain() {
    int signal;
    sigwait(&g_stopSignals, &signal);
    for (int i = 0; i < 100 && !eez::g_isBooted; i++) {
        eez::sleepMs(100);
    }
    if (eez::g_isBooted) {
        // shutdown() ends the process
        eez::shutdown();
        eez::sleepMs(DISPLAY_LOST_SHUTDOWN_TIMEOUT_MS);
    }
    std::_Exit(EXIT_FAILURE);
}

static void handleStopSignals() {
    sigemptyset(&g_stopSignals);
    sigaddset(&g_stopSignals, SIGTERM);
    sigaddset(&g_stopSignals, SIGINT);
    pthread_sigmask(SIG_BLOCK, &g_stopSignals, nullptr);
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    std::thread(stopSignalThreadMain).detach();
}

// SDL loads Xlib at run time, the program isn't linked with it.
static void setDisplayLostHandler() {
    void *xlib = dlopen("libX11.so.6", RTLD_LAZY);
    if (xlib) {
        typedef int (*IOErrorHandler)(void *display);
        typedef IOErrorHandler (*SetIOErrorHandler)(IOErrorHandler handler);
        auto setIOErrorHandler = (SetIOErrorHandler)dlsym(xlib, "XSetIOErrorHandler");
        if (setIOErrorHandler) {
            setIOErrorHandler(onDisplayLost);
        }
    }
}
#endif

int main(int argc, char **argv) {
#if defined(EEZ_PLATFORM_SIMULATOR) && !defined(__EMSCRIPTEN__)
    eez::simulator::parseCommandLine(argc, argv);
    eez::simulator::keepTimerResolution();
#endif

#if defined(EEZ_PLATFORM_CM5_RASPI)
    eez::platform::parseCommandLine(argc, argv);
    if (eez::platform::getCommandLine().tellPowerOff) {
        std::_Exit(eez::platform::tellPowerOff());
    }
    lockMemory();
    handleStopSignals();
    setDisplayLostHandler();
#endif

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
    // A write to a socket (SCPI, debugger, MQTT) whose peer has gone, e.g. a
    // client that disconnected before its response was sent, fails with EPIPE
    // (the connection is then closed) instead of terminating the process.
    signal(SIGPIPE, SIG_IGN);
#endif

#if !defined(__EMSCRIPTEN__)
    // The GUI thread initializes the video and the boot thread the audio, at the
    // same time, and SDL isn't thread safe there. What they share is initialized
    // here: the events, and the tick counter. The first SDL_GetTicks starts it,
    // another thread that calls it at that moment divides by zero (Windows).
    SDL_Init(SDL_INIT_EVENTS);
    SDL_GetTicks();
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
    // Not fflush(nullptr): on macOS it locks every FILE, also stdin, which the
    // console input thread holds while it waits in getchar() (a deadlock).
    fflush(stdout);
    fflush(stderr);
    std::_Exit(eez::getExitCode());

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
