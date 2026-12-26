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

#include <mutex>
#include <string>
#include <vector>

#include <eez/conf-internal.h>
#include <eez/core/os.h>
#include <eez/core/sound.h>

#include <eez/gui/gui.h>
#include <eez/gui/thread.h>

#include <bb3/event_queue.h>
#include <bb3/fault_alarm.h>

#include <bb3/gui/app_context.h>

using namespace eez::gui;

namespace eez {
namespace fault_alarm {

// a beep every second from 0 to 15 s
static const uint32_t BEEP_PERIOD_MS = 1000;
static const int NUM_BEEPS = 16;

// The other faults are shown when these are confirmed: the GUI keeps only a few
// toasts, also the ones of other messages.
static const int MAX_SHOWN_FAULTS = 4;

struct Fault {
    // of its toast
    int id;
    int slotIndex;
    int channelIndex;
    std::string text;
    // its toast was given to the GUI
    bool isShown;
};

// the ids of the toasts from here up are the ones of the faults
static const int FIRST_TOAST_ID = 0x46000000;

// The faults that are not confirmed, by the control and the GUI thread.
static std::mutex g_mutex;
static std::vector<Fault> g_faults;
static int g_nextToastId = FIRST_TOAST_ID;

// control thread only
static int g_beepsLeft;
static uint32_t g_beepTime;

////////////////////////////////////////////////////////////////////////////////
// The toasts, the callbacks are called in the GUI thread

static std::vector<Fault>::iterator findFault(int id) {
    auto it = g_faults.begin();
    while (it != g_faults.end() && it->id != id) {
        ++it;
    }
    return it;
}

static void onConfirmed(int id) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = findFault(id);
    if (it != g_faults.end()) {
        g_faults.erase(it);
    }
}

static void onDismissed(int id) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = findFault(id);
    if (it != g_faults.end()) {
        it->isShown = false;
    }
}

static bool isToastOfClearedFault(const Toast &toast) {
    if (toast.id < FIRST_TOAST_ID) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    return findFault(toast.id) == g_faults.end();
}

static void closeToastsOfClearedFaults(void *) {
    g_deviceAppContext.getToasts().close(isToastOfClearedFault);
}

static void showToast(const Fault &fault) {
    Toast toast;
    toast.type = ERROR_TOAST;
    toast.message = Value(fault.text.c_str());
    toast.buttonLabel = "Confirm";
    toast.actionWithParam = onConfirmed;
    toast.dismissed = onDismissed;
    toast.param = fault.id;
    toast.id = fault.id;
    g_deviceAppContext.showToast(toast);
}

////////////////////////////////////////////////////////////////////////////////

void start(int slotIndex, int channelIndex, const char *text) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        bool found = false;
        for (const Fault &fault : g_faults) {
            found = found || (fault.slotIndex == slotIndex && fault.channelIndex == channelIndex && fault.text == text);
        }
        if (!found) {
            g_faults.push_back(Fault{ g_nextToastId++, slotIndex, channelIndex, text, false });
        }
    }

    g_beepsLeft = NUM_BEEPS;
    g_beepTime = millis();
}

void onProtectionCleared(int slotIndex, int channelIndex) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (auto it = g_faults.begin(); it != g_faults.end();) {
            if (it->slotIndex == slotIndex && it->channelIndex == channelIndex) {
                it = g_faults.erase(it);
            } else {
                ++it;
            }
        }
    }
    callInGuiThread(closeToastsOfClearedFaults, nullptr);
}

void tick() {
    std::vector<Fault> faultsToShow;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_faults.empty()) {
            g_beepsLeft = 0;
            return;
        }
        if (event_queue::isErrorMessageAllowed()) {
            int numShown = 0;
            for (const Fault &fault : g_faults) {
                numShown += fault.isShown;
            }
            for (Fault &fault : g_faults) {
                if (!fault.isShown && numShown < MAX_SHOWN_FAULTS) {
                    fault.isShown = true;
                    numShown++;
                    faultsToShow.push_back(fault);
                }
            }
        }
    }
    for (const Fault &fault : faultsToShow) {
        showToast(fault);
    }

    if (g_beepsLeft > 0 && (int32_t)(millis() - g_beepTime) >= 0) {
        sound::playBeep();
        g_beepsLeft--;
        g_beepTime += BEEP_PERIOD_MS;
    }
}

} // namespace fault_alarm
} // namespace eez
