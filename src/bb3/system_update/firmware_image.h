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
#include <vector>

namespace eez {
namespace system_update {

// the start of the STM32 flash, a .bin file of a module is loaded here
static const uint32_t FLASH_START_ADDRESS = 0x08000000;

// A firmware image loaded from a .hex or .bin file.
struct FirmwareImage {
    // the image padded to the flash programming granularity (16 bytes),
    // padding bytes are 0xFF
    uint32_t base = 0;
    std::vector<uint8_t> data;

    // the exact range of the loaded file
    uint32_t start = 0;
    uint32_t length = 0;

    uint32_t size() const {
        return (uint32_t)data.size();
    }

    // the bytes of the loaded file, without padding
    const uint8_t *fileData() const {
        return data.data() + (start - base);
    }
};

// Loads an Intel HEX (.hex) or binary (.bin) file from the storage. A .bin
// file is loaded at binAddress (16 byte aligned). False with the reason in
// error.
bool loadFirmwareImage(const char *filePath, uint32_t binAddress, FirmwareImage &image, std::string &error);

// The description of a firmware in its image (bb3_firmware_info_t of
// bb3-module.h).
struct FirmwareInfo {
    int target; // BB3_FIRMWARE_TARGET_...
    uint16_t moduleType;
    uint16_t moduleRevision;
    uint16_t firmwareVersion; // (major << 8) | minor
    uint16_t metadataVersion;
    std::string name;
    std::string brand;
    // the commit, or the date and time of the build
    std::string build;

    // "DCP405+ 0.1 (Nov 22 2026 18:18:11)"
    std::string getDescription() const;
};

// False if the image has no description.
bool findFirmwareInfo(const FirmwareImage &image, FirmwareInfo &info);

// The file is a firmware file: .hex or .bin.
bool isFirmwareFile(const char *fileName);

} // namespace system_update
} // namespace eez
