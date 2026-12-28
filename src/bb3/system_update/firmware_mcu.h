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

#pragma once

#include <stdint.h>

#include <string>

// The STM32 of the modules, for the firmware upload. A module can have a firmware image
// for each MCU it was made with (the DCP405+), and the image of another MCU would not
// run: the MCU in the description of the image is compared with the one the bootloader
// finds, before the flash is erased.

namespace eez {
namespace system_update {

struct Mcu {
    // the device ID (DEV_ID), the product ID of the system bootloader
    uint16_t id;
    const char *name;
    // the flash page (sector) size, 0 if the sectors are not uniform
    uint32_t pageSize;
};

// nullptr if it isn't known
const Mcu *findMcu(uint16_t id);

// The STM32H5 with this flash, 0 if it isn't one. layout is the name of the alternate
// setting of the USB DFU bootloader, which doesn't tell the device ID, e.g.
// "@Internal Flash /0x08000000/16*08Kg" (16 sectors of 8 KB, STM32H503).
uint16_t getMcuOfDfuLayout(const char *layout);

// False with the reason in error if the image is for another MCU than the one in the
// module. 0 - not known, that is not an error.
bool checkMcu(uint16_t imageMcu, uint16_t moduleMcu, std::string &error);

} // namespace system_update
} // namespace eez
