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

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <spawn.h>
#include <string.h>
#include <sys/wait.h>

#include <thread>

#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/platform/platform.h>
#include <bb3/sysmcu.h>

#include "command_line.h"
#include "power.h"
#include <eez-bb3plus-sysmcu-firmware/src/sysmcu_protocol.h>
#include "sysmcu_spi.h"

extern char **environ;

namespace eez {
namespace platform {

// how long SYSMCU has to take the request to cut the power
static const uint32_t SYSMCU_POWER_OFF_TIMEOUT_MS = 500;
static const uint32_t TELL_POWER_OFF_TIMEOUT_MS = 2000;

static bool isPowerOffRequested() {
    return (g_sysmcuStatus & SYSMCU_STATUS_POWER_OFF) != 0;
}

void power_tick() {
    static bool g_handled;
    if (!g_handled && g_isBooted && isPowerOffRequested()) {
        g_handled = true;
        DebugLogInfo(debug_log::LEVEL_BASIC, "platform", "Power off requested with the power switch");
        // not in this thread: shutdown() isn't made to be called in tick()
        std::thread([] { eez::powerOff(); }).detach();
    }
}

// systemctl poweroff or reboot. The user of BB3+ may do it, see the polkit rule
// of the package. It returns when systemd has accepted it.
static bool runSystemctl(const char *verb) {
    char command[] = "systemctl";
    char *const argv[] = { command, const_cast<char *>(verb), nullptr };
    pid_t pid;
    int err = posix_spawnp(&pid, command, nullptr, nullptr, argv, environ);
    if (err != 0) {
        debug_log::report("error", "platform", -1, "systemctl %s: cannot run systemctl: %s", verb, strerror(err));
        return false;
    }
    int status;
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        debug_log::report("error", "platform", -1, "systemctl %s failed", verb);
        return false;
    }
    return true;
}

int tellPowerOff() {
    sysmcu_init();
    return sysmcu_sendPowerOff(TELL_POWER_OFF_TIMEOUT_MS) ? 0 : 1;
}

bool powerOff() {
    // with the power switch SYSMCU cuts the power in any case
    bool requested = isPowerOffRequested();
    if (!requested && !getCommandLine().powerOff) {
        return false;
    }

    bool started = runSystemctl("poweroff") || requested;
    if (started) {
        sysmcu_sendPowerOff(SYSMCU_POWER_OFF_TIMEOUT_MS);
    }
    debug_log::flush();
    return started;
}

// SYSMCU isn't told: the power stays on, and the new BB3+ connects to it after
// the reboot (bb3-plus-power-off.service runs only at a power off).
bool reboot() {
    if (!getCommandLine().powerOff) {
        return false;
    }
    bool started = runSystemctl("reboot");
    debug_log::flush();
    return started;
}

} // namespace platform
} // namespace eez

#endif
