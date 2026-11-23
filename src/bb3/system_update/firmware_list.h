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

#include <string>
#include <vector>

#include <bb3/system_update/firmware_image.h>

// The firmware files that came with BB3+ or with other packages, and what they
// are for. There is no list of modules: the description in the image tells which
// module the firmware is for (bb3_firmware_info_t of bb3-protocol.h), so a new
// module needs only its file in one of the folders.
//
// The folders, with a folder per target in them: /usr/share/bb3-plus/firmware
// (packages) and /usr/local/share/bb3-plus/firmware (put there by hand). The
// environment variable EEZ_BB3_FIRMWARE_PATH has the folders instead of these,
// separated by ':' (by ';' on Windows). The simulator has no other folders.

namespace eez {
namespace system_update {

struct FirmwareFile {
    // path of the operating system, not of the storage
    std::string path;
    FirmwareInfo info;
};

// Reads the files in the folders, at boot and before SYSTem:UPDate queries.
void scanFirmwareFolders();

// The files the target (system_update.h) can be updated with: for this module
// type and revision and with the layout of the assets BB3+ knows, the newest
// version first. For a module without firmware (its type isn't known) the files
// for all modules.
std::vector<FirmwareFile> getFirmwareFiles(int target);

enum TargetState {
    // no module in the slot
    TARGET_STATE_EMPTY,
    // the module didn't answer, it probably has no firmware
    TARGET_STATE_NO_FIRMWARE,
    // the firmware is for another BB3+ (Module::firmwareUpdateNeeded)
    TARGET_STATE_UPDATE_NEEDED,
    // there is a file with a newer version
    TARGET_STATE_UPDATE_AVAILABLE,
    // the files have no newer version
    TARGET_STATE_UP_TO_DATE,
    // there is no file for it
    TARGET_STATE_NO_FILE
};

struct TargetInfo {
    TargetState state = TARGET_STATE_EMPTY;
    // the firmware in the target, "" and 0 if not known
    std::string name;
    std::string build;
    bool hasVersion = false;
    uint16_t version = 0;
    // getFirmwareFiles()
    std::vector<FirmwareFile> files;
};

TargetInfo getTargetInfo(int target);

// "DCP405+ 0.1, 0.2 available"
std::string getTargetInfoText(const TargetInfo &info);

} // namespace system_update
} // namespace eez
