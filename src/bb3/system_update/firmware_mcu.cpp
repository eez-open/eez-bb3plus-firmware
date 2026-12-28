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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <bb3/system_update/firmware_mcu.h>

namespace eez {
namespace system_update {

static const Mcu MCUS[] = {
    { 0x413, "STM32F405/407/415/417", 0 },
    { 0x419, "STM32F42x/43x", 0 },
    { 0x421, "STM32F446", 0 },
    { 0x423, "STM32F401xB/C", 0 },
    { 0x431, "STM32F411", 0 },
    { 0x433, "STM32F401xD/E", 0 },
    { 0x441, "STM32F412", 0 },
    { 0x456, "STM32G05x/06x", 2048 },
    { 0x460, "STM32G07x/08x", 2048 },
    { 0x466, "STM32G03x/04x", 2048 },
    { 0x467, "STM32G0Bx/0Cx", 2048 },
    { 0x468, "STM32G431/441", 2048 },
    { 0x469, "STM32G47x/48x", 2048 },
    { 0x479, "STM32G491/4A1", 2048 },
    { 0x435, "STM32L43x/44x", 2048 },
    { 0x462, "STM32L45x/46x", 2048 },
    { 0x415, "STM32L47x/48x", 2048 },
    { 0x450, "STM32H74x/75x", 131072 },
    { 0x483, "STM32H72x/73x", 131072 },
    { 0x474, "STM32H503", 8192 },
    { 0x478, "STM32H523/533", 8192 },
    { 0x484, "STM32H562/563/573", 8192 },
};

const Mcu *findMcu(uint16_t id) {
    for (const Mcu &mcu : MCUS) {
        if (mcu.id == id) {
            return &mcu;
        }
    }
    return nullptr;
}

uint16_t getMcuOfDfuLayout(const char *layout) {
    // the sectors after "/<address>/", "<count>*<size>Kg" for each bank
    static const char START[] = "/0x08000000/";
    const char *p = strstr(layout, START);
    if (!p) {
        return 0;
    }
    p += sizeof(START) - 1;

    unsigned long totalKb = 0;
    for (;;) {
        char *end;
        unsigned long count = strtoul(p, &end, 10);
        if (end == p || *end != '*') {
            return 0;
        }
        p = end + 1;
        unsigned long sizeKb = strtoul(p, &end, 10);
        // all sectors of an STM32H5 have 8 KB
        if (end == p || sizeKb != 8 || *end != 'K') {
            return 0;
        }
        totalKb += count * sizeKb;
        p = end + 1;
        if (*p >= 'a' && *p <= 'g') {
            p++;
        }
        if (*p != ',') {
            break;
        }
        p++;
    }

    switch (totalKb) {
    case 128: return 0x474;
    case 256:
    case 512: return 0x478;
    case 1024:
    case 2048: return 0x484;
    default: return 0;
    }
}

static std::string getMcuName(uint16_t id) {
    const Mcu *mcu = findMcu(id);
    if (mcu) {
        return mcu->name;
    }
    char text[24];
    snprintf(text, sizeof(text), "the MCU 0x%03X", (unsigned)id);
    return text;
}

bool checkMcu(uint16_t imageMcu, uint16_t moduleMcu, std::string &error) {
    if (imageMcu == 0 || moduleMcu == 0 || imageMcu == moduleMcu) {
        return true;
    }
    error = "The firmware is for " + getMcuName(imageMcu) + ", the module has " + getMcuName(moduleMcu);
    return false;
}

} // namespace system_update
} // namespace eez
