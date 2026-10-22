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

#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include <eez/core/util.h>

#include <bb3/platform/platform.h>
#include <bb3/platform/ethernet.h>
#include <bb3/push/push_protocol.h>

#include "ioexp.h"
#include "sysmcu_spi.h"
#include "sysmcu_protocol.h"
#include <bb3/coupling/coupling_relays.h>
#include <bb3/sysmcu.h>
#include "touch.h"

namespace eez {
namespace platform {

void init() {
    sysmcu_init();
    ioexp_init();
    touch_init();
}

void tick() {
    sysmcu_tick();
    ioexp_tick();
}

// the IO pins are not connected to the CM5 GPIOs yet
int readPin(int pin) {
    return 0;
}

void writePin(int pin, int state) {
}

std::string getDataFolderPath() {
    const char *homeDir = getenv("HOME");
    if (!homeDir) {
        struct passwd *pw = getpwuid(getuid());
        homeDir = pw ? pw->pw_dir : "";
    }
    return std::string(homeDir) + "/.bb3_plus";
}

uint16_t getPushPort() {
    return push::PUSH_PORT;
}

uint16_t getDebuggerPort() {
    return DEBUGGER_TCP_PORT;
}

bool isLocalhostOnly() {
    return false;
}

// SYSMCU switches the relays (sysmcu.cpp sends the request in every frame)
bool hasCouplingRelays() {
    return (g_sysmcuCouplingStatus & SYSMCU_COUPLING_STATUS_SUPPORTED) != 0;
}

uint8_t getCouplingBoardFlags() {
    return (g_sysmcuCouplingStatus & SYSMCU_COUPLING_STATUS_K3C_SWAPPED) != 0 ? COUPLING_BOARD_K3C_SWAPPED : 0;
}

void requestCouplingRelays(uint8_t relays) {
    g_sysmcuCouplingRequest = relays;
}

bool getCouplingRelays(uint8_t &relays) {
    if ((g_sysmcuCouplingStatus & SYSMCU_COUPLING_STATUS_BUSY) != 0 || g_sysmcuCouplingRelays != g_sysmcuCouplingRequest) {
        return false;
    }
    relays = (uint8_t)g_sysmcuCouplingRelays;
    return true;
}

} // namespace platform
} // namespace eez

#endif
