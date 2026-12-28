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

#include <functional>
#include <string>

#include <bb3/system_update/firmware_image.h>

// Firmware upload to a module MCU and to SYSMCU, the platform part of the
// system update (system_update.h). CM5: src/cm5/firmware_upload.cpp and
// src/cm5/sysmcu.cpp, simulator: platform/simulator/firmware_upload.cpp.
// The functions block until the upload is finished, they are called from the
// system update thread.

namespace eez {
namespace platform {
namespace firmware_upload {

// the largest SYSMCU application image
static const uint32_t SYSMCU_APP_MAX_SIZE = 30720;
// SYSMCU flash: the SYSMCU bootloader, then the application
static const uint32_t SYSMCU_APP_ADDRESS = 0x08000800;

struct Listener {
    // a new step of the upload, e.g. "Erasing"
    std::function<void(const char *step)> onStep;
    // progress of the step
    std::function<void(uint32_t done, uint32_t total)> onProgress;
};

// Resets the module MCU in the slot into its STM32 system bootloader (RESET
// and BOOT0 through SYSMCU), erases the flash pages the image covers, writes
// and verifies the image, then starts the application, also after an error.
// An image for another MCU (firmware_mcu.h) is refused before anything is
// erased. The bootloader is reached over USB DFU if a DFU device appears after
// the reset (DCP405+), otherwise over the DIB SPI. The communication with the
// modules must be stopped. False with the reason in error.
bool uploadModuleFirmware(int slotIndex, const system_update::FirmwareImage &image, const Listener &listener, std::string &error);

// Uploads the SYSMCU application image (the exact file contents, at most
// SYSMCU_APP_MAX_SIZE bytes) to the running SYSMCU firmware, which keeps it
// in its staging area. The SYSMCU bootloader installs it at the next power
// up. False with the reason in error.
bool uploadSysmcuFirmware(const uint8_t *data, uint32_t size, const Listener &listener, std::string &error);

} // namespace firmware_upload
} // namespace platform
} // namespace eez
