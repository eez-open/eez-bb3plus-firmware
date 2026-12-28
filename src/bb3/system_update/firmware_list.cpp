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

#include <stdlib.h>

#include <algorithm>
#include <filesystem>
#include <mutex>

#include <bb3-protocol.h>

#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/module/module.h>
#include <bb3/platform/firmware_upload.h>
#include <bb3/platform/platform.h>

#include <bb3/system_update/firmware_list.h>
#include <bb3/system_update/system_update.h>

namespace eez {
namespace system_update {

#if defined(_WIN32)
static const char FOLDER_SEPARATOR = ';';
#else
static const char FOLDER_SEPARATOR = ':';
#endif

#if defined(EEZ_PLATFORM_CM5_RASPI)
static const char DEFAULT_FOLDERS[] = "/usr/share/bb3-plus/firmware:/usr/local/share/bb3-plus/firmware";
#else
static const char DEFAULT_FOLDERS[] = "";
#endif

static std::mutex g_mutex;
static std::vector<FirmwareFile> g_files;

static void scanFolder(const std::filesystem::path &folder, std::vector<FirmwareFile> &files) {
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, ec);
    for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        // <folder>/<target>/<file>
        if (it.depth() >= 1) {
            it.disable_recursion_pending();
        }

        std::error_code fileError;
        std::string path = it->path().u8string();
        if (!it->is_regular_file(fileError) || !isFirmwareFile(path.c_str())) {
            continue;
        }

        FirmwareFile file;
        file.path = path;
        FirmwareImage image;
        std::string error;
        // the address doesn't matter here
        if (!loadFirmwareImage(path.c_str(), FLASH_START_ADDRESS, image, error, true)) {
            DebugLogInfo(debug_log::LEVEL_BASIC, "update", "%s: %s", path.c_str(), error.c_str());
        } else if (!findFirmwareInfo(image, file.info)) {
            DebugLogInfo(debug_log::LEVEL_BASIC, "update", "%s: no description", path.c_str());
        } else {
            files.push_back(file);
        }
    }
}

void scanFirmwareFolders() {
    const char *folders = getenv("EEZ_BB3_FIRMWARE_PATH");
    std::string text = folders ? folders : DEFAULT_FOLDERS;

    std::vector<FirmwareFile> files;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(FOLDER_SEPARATOR, start);
        if (end == std::string::npos) {
            end = text.size();
        }
        if (end > start) {
            std::string folder = text.substr(start, end - start);
            scanFolder(std::filesystem::u8path(folder), files);
        }
        start = end + 1;
    }

    // the newest first
    std::sort(files.begin(), files.end(), [](const FirmwareFile &a, const FirmwareFile &b) {
        if (a.info.name != b.info.name) {
            return a.info.name < b.info.name;
        }
        if (a.info.firmwareVersion != b.info.firmwareVersion) {
            return a.info.firmwareVersion > b.info.firmwareVersion;
        }
        if (a.info.moduleRevision != b.info.moduleRevision) {
            return a.info.moduleRevision < b.info.moduleRevision;
        }
        return a.path < b.path;
    });

    std::lock_guard<std::mutex> lock(g_mutex);
    g_files = std::move(files);
}

// moduleInfo: the firmware in the module, nullptr if it isn't known
static std::vector<FirmwareFile> findFiles(int target, const FirmwareInfo *moduleInfo) {
    std::vector<FirmwareFile> files;

    std::lock_guard<std::mutex> lock(g_mutex);
    for (const FirmwareFile &file : g_files) {
        const FirmwareInfo &info = file.info;
        if (target == TARGET_SYSMCU) {
            if (info.target == BB3_FIRMWARE_TARGET_SYSMCU) {
                files.push_back(file);
            }
        } else if (
            info.target == BB3_FIRMWARE_TARGET_MODULE &&
            info.metadataVersion == modules::MODULE_METADATA_VERSION &&
            (!moduleInfo || (info.moduleType == moduleInfo->moduleType && info.moduleRevision == moduleInfo->moduleRevision))
        ) {
            files.push_back(file);
        }
    }

    return files;
}

TargetInfo getTargetInfo(int target) {
    TargetInfo info;

    if (target == TARGET_SYSMCU) {
        info.name = "SYSMCU";
        int major;
        int minor;
        // a firmware that doesn't send its version is older than any file
        info.hasVersion = platform::getSysmcuVersion(major, minor);
        if (info.hasVersion) {
            info.version = (uint16_t)((major << 8) | minor);
        }
        info.files = findFiles(target, nullptr);
    } else {
        Module *module = target >= 0 && target < NUM_SLOTS ? g_slots[target] : nullptr;
        if (!module || module->moduleType == MODULE_TYPE_NONE) {
            return info;
        }

        FirmwareInfo moduleInfo;
        if (!module->comm.getFirmwareInfo(moduleInfo)) {
            // a module that answered without a description
            info.state = module->firmwareUpdateNeeded ? TARGET_STATE_UPDATE_NEEDED : TARGET_STATE_NO_FIRMWARE;
            info.files = findFiles(target, nullptr);
            return info;
        }

        info.name = moduleInfo.name;
        info.build = moduleInfo.build;
        info.hasVersion = true;
        info.version = moduleInfo.firmwareVersion;
        info.files = findFiles(target, &moduleInfo);

        if (moduleInfo.metadataVersion != modules::MODULE_METADATA_VERSION) {
            info.state = TARGET_STATE_UPDATE_NEEDED;
            return info;
        }
    }

    if (info.files.empty()) {
        info.state = TARGET_STATE_NO_FILE;
    } else if (!info.hasVersion || info.files[0].info.firmwareVersion > info.version) {
        info.state = TARGET_STATE_UPDATE_AVAILABLE;
    } else {
        info.state = TARGET_STATE_UP_TO_DATE;
    }
    return info;
}

std::vector<FirmwareFile> getFirmwareFiles(int target) {
    return getTargetInfo(target).files;
}

std::string getTargetInfoText(const TargetInfo &info) {
    if (info.state == TARGET_STATE_EMPTY) {
        return "Not installed";
    }
    if (info.state == TARGET_STATE_NO_FIRMWARE) {
        return "No firmware";
    }

    // (SYSMCU has its name as the label of the row)
    std::string text = info.name == "SYSMCU" ? "" : info.name;
    auto add = [&text](const std::string &part, const char *separator) {
        if (!text.empty()) {
            text += separator;
        }
        text += part;
    };
    if (info.hasVersion) {
        add(getVersionText(info.version), " ");
    }
    if (info.state == TARGET_STATE_UPDATE_NEEDED) {
        add("update needed", ", ");
    } else if (info.state == TARGET_STATE_UPDATE_AVAILABLE) {
        add(getVersionText(info.files[0].info.firmwareVersion) + " available", ", ");
    } else if (info.state == TARGET_STATE_UP_TO_DATE) {
        add("up to date", ", ");
    } else if (text.empty()) {
        text = "Unknown version";
    }
    return text;
}

} // namespace system_update
} // namespace eez
