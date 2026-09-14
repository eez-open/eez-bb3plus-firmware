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
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <eez/core/util.h>
#include <eez/fs/fs.h>

#include <bb3/platform/platform.h>

#include "ioexp.h"
#include "sysmcu_spi.h"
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

} // namespace platform

// the files are in ~/.bb3_plus
char *getConfFilePath(const char *fileName) {
    static char filePath[1024];

    *filePath = 0;

    const char *homeDir = getenv("HOME");
    if (!homeDir) {
        homeDir = getpwuid(getuid())->pw_dir;
    }
    if (homeDir) {
        stringCopy(filePath, sizeof(filePath), homeDir);
        stringAppendString(filePath, sizeof(filePath), "/.bb3_plus");
        mkdir(filePath, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
    }

    stringAppendString(filePath, sizeof(filePath), "/");
    stringAppendString(filePath, sizeof(filePath), fileName[0] == '/' ? fileName + 1 : fileName);

    return filePath;
}

} // namespace eez

#endif
