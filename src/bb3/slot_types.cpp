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

#ifdef EEZ_PLATFORM_SIMULATOR

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <bb3/storage/file.h>

#include <bb3/module/module.h>
#include <bb3/slot_types.h>

namespace eez {

static const char *SLOT_TYPES_FILE_PATH = "/slot_types.txt";

static const int NOT_STORED = -1;

static void readAll(int moduleTypes[NUM_SLOTS]) {
    for (int i = 0; i < NUM_SLOTS; i++) {
        moduleTypes[i] = NOT_STORED;
    }

    storage::File file;
    if (!file.open(SLOT_TYPES_FILE_PATH, storage::File::MODE_READ)) {
        return;
    }

    char buffer[256];
    size_t size = file.read(buffer, sizeof(buffer) - 1);
    file.close();
    buffer[size] = 0;

    // lines "slot<N>=<module type>", the type in hexadecimal (0x...) or in
    // decimal
    char *line = buffer;
    while (*line) {
        char *end = strchr(line, '\n');
        if (end) {
            *end = 0;
        }

        int slotNumber;
        int moduleType;
        if (sscanf(line, "slot%d=%i", &slotNumber, &moduleType) == 2 &&
            slotNumber >= 1 && slotNumber <= NUM_SLOTS && moduleType >= 0 && moduleType <= 0xFFFF) {
            moduleTypes[slotNumber - 1] = moduleType;
        }

        if (!end) {
            break;
        }
        line = end + 1;
    }
}

bool readSlotModuleType(uint8_t slotIndex, uint16_t &moduleType) {
    if (slotIndex >= NUM_SLOTS) {
        return false;
    }

    int moduleTypes[NUM_SLOTS];
    readAll(moduleTypes);

    if (moduleTypes[slotIndex] == NOT_STORED) {
        return false;
    }

    moduleType = (uint16_t)moduleTypes[slotIndex];
    return true;
}

bool writeSlotModuleType(uint8_t slotIndex, uint16_t moduleType) {
    if (slotIndex >= NUM_SLOTS) {
        return false;
    }

    int moduleTypes[NUM_SLOTS];
    readAll(moduleTypes);
    moduleTypes[slotIndex] = moduleType;

    char buffer[256];
    int size = 0;
    for (int i = 0; i < NUM_SLOTS; i++) {
        if (moduleTypes[i] != NOT_STORED) {
            size += snprintf(buffer + size, sizeof(buffer) - size, "slot%d=0x%04X\n", i + 1, moduleTypes[i]);
        }
    }

    storage::File file;
    if (!file.open(SLOT_TYPES_FILE_PATH, storage::File::MODE_CREATE)) {
        return false;
    }
    bool result = file.write(buffer, size) == (size_t)size;
    return file.close() && result;
}

} // namespace eez

#endif // EEZ_PLATFORM_SIMULATOR
