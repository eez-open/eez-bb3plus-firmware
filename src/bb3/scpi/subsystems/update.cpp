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

// SYSTem:UPDate and SYSTem:DEVeloper: the firmware update over SCPI, for the
// development of modules (system_update.h).

#include <eez/conf-internal.h>

#include <stdio.h>

#include <bb3-protocol.h>

#include <bb3/persist_conf.h>
#include <bb3/platform/platform.h>
#include <bb3/scpi/params.h>
#include <bb3/scpi/scpi.h>
#include <bb3/storage/storage.h>
#include <bb3/system_update/firmware_image.h>
#include <bb3/system_update/firmware_list.h>
#include <bb3/system_update/software_update.h>
#include <bb3/system_update/system_update.h>

namespace eez {
namespace scpi {

// SYSTem:DEVeloper[:STATe] <bool>
scpi_result_t scpi_cmd_systemDeveloperState(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    persist_conf::setDeveloperMode(enable);

    return SCPI_RES_OK;
}

// SYSTem:DEVeloper[:STATe]?
scpi_result_t scpi_cmd_systemDeveloperStateQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::devConf.developerMode);
    return SCPI_RES_OK;
}

static scpi_result_t startUpdate(scpi_t *context, int target) {
    char filePath[MAX_PATH_LENGTH + 1];
    bool isFileSpecified;
    if (!getFilePath(context, filePath, false, &isFileSpecified)) {
        return SCPI_RES_ERR;
    }

    // it switches the outputs off without a question on the display
    if (!persist_conf::devConf.developerMode) {
        SCPI_ErrorPush(context, SCPI_ERROR_COMMAND_PROTECTED);
        return SCPI_RES_ERR;
    }

    std::string path = filePath;
    if (isFileSpecified) {
        if (!storage::exists(filePath, nullptr)) {
            SCPI_ErrorPush(context, SCPI_ERROR_FILE_NOT_FOUND);
            return SCPI_RES_ERR;
        }
    } else {
        // the newest firmware for it, if it is known what the module is
        system_update::scanFirmwareFolders();
        auto info = system_update::getTargetInfo(target);
        if (info.files.empty() || (info.name.empty() && target != system_update::TARGET_SYSMCU)) {
            SCPI_ErrorPush(context, SCPI_ERROR_FILE_NOT_FOUND);
            return SCPI_RES_ERR;
        }
        path = info.files[0].path;
    }

    if (!system_update::start(target, path.c_str(), !isFileSpecified)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// SYSTem:UPDate:MODule <slot>[, <file>]
scpi_result_t scpi_cmd_systemUpdateModule(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }
    return startUpdate(context, slotIndex);
}

// SYSTem:UPDate:SYSMcu [<file>]
scpi_result_t scpi_cmd_systemUpdateSysmcu(scpi_t *context) {
    return startUpdate(context, system_update::TARGET_SYSMCU);
}

static scpi_result_t resultTargetInfo(scpi_t *context, int target) {
    static const char *const STATES[] = { "EMPT", "NFIR", "NEED", "AVA", "CURR", "NFIL" };

    system_update::scanFirmwareFolders();
    auto info = system_update::getTargetInfo(target);
    SCPI_ResultMnemonic(context, STATES[info.state]);
    SCPI_ResultText(context, info.name.c_str());
    SCPI_ResultText(context, info.hasVersion ? system_update::getVersionText(info.version).c_str() : "");
    SCPI_ResultText(context, info.build.c_str());
    for (const auto &file : info.files) {
        SCPI_ResultText(context, file.info.name.c_str());
        SCPI_ResultText(context, system_update::getVersionText(file.info.firmwareVersion).c_str());
        SCPI_ResultText(context, file.info.build.c_str());
    }

    return SCPI_RES_OK;
}

// SYSTem:UPDate:MODule? <slot>
scpi_result_t scpi_cmd_systemUpdateModuleQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }
    return resultTargetInfo(context, slotIndex);
}

// SYSTem:UPDate:SYSMcu?
scpi_result_t scpi_cmd_systemUpdateSysmcuQ(scpi_t *context) {
    return resultTargetInfo(context, system_update::TARGET_SYSMCU);
}

// SYSTem:SAFemode?
scpi_result_t scpi_cmd_systemSafemodeQ(scpi_t *context) {
    SCPI_ResultBool(context, platform::isSafeMode());
    return SCPI_RES_OK;
}

// SYSTem:UPDate:STATe?
scpi_result_t scpi_cmd_systemUpdateStateQ(scpi_t *context) {
    static const char *const STATES[] = { "IDLE", "RUNN", "SUCC", "FAIL" };
    static const char *const FINISH_ACTIONS[] = { "NONE", "SHUT", "REST" };

    auto status = system_update::getStatus();
    SCPI_ResultMnemonic(context, STATES[status.state]);
    SCPI_ResultInt32(context, status.progress);
    SCPI_ResultText(context, status.step.c_str());
    SCPI_ResultMnemonic(context, FINISH_ACTIONS[status.finishAction]);

    return SCPI_RES_OK;
}

// SYSTem:UPDate:INFormation? <file>
scpi_result_t scpi_cmd_systemUpdateInformationQ(scpi_t *context) {
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    system_update::FirmwareImage image;
    std::string error;
    if (!system_update::loadFirmwareImage(filePath, system_update::FLASH_START_ADDRESS, image, error)) {
        SCPI_ErrorPush(context, storage::exists(filePath, nullptr) ? SCPI_ERROR_ILLEGAL_PARAMETER_VALUE : SCPI_ERROR_FILE_NOT_FOUND);
        return SCPI_RES_ERR;
    }

    system_update::FirmwareInfo info;
    if (!system_update::findFirmwareInfo(image, info)) {
        SCPI_ResultMnemonic(context, "NONE");
        return SCPI_RES_OK;
    }

    char version[16];
    snprintf(version, sizeof(version), "%u.%u", (unsigned)(info.firmwareVersion >> 8), (unsigned)(info.firmwareVersion & 0xFF));

    SCPI_ResultMnemonic(context, info.target == BB3_FIRMWARE_TARGET_SYSMCU ? "SYSM" : "MOD");
    SCPI_ResultText(context, info.name.c_str());
    SCPI_ResultText(context, info.brand.c_str());
    SCPI_ResultInt32(context, info.moduleType);
    SCPI_ResultInt32(context, info.moduleRevision);
    SCPI_ResultText(context, version);
    SCPI_ResultInt32(context, info.metadataVersion);
    SCPI_ResultText(context, info.build.c_str());

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// SYSTem:UPDate:SOFTware: BB3+ itself (software_update.h)

// SYSTem:UPDate:SOFTware?
scpi_result_t scpi_cmd_systemUpdateSoftwareQ(scpi_t *context) {
    static const char *const STATES[] = { "NSUP", "IDLE", "CHEC", "DOWN", "INST", "FAIL" };

    auto status = software_update::getStatus();
    SCPI_ResultMnemonic(context, STATES[status.state]);
    SCPI_ResultText(context, status.running.c_str());
    SCPI_ResultText(context, status.available.c_str());
    SCPI_ResultText(context, status.previous.c_str());
    SCPI_ResultBool(context, status.isDownloaded);
    SCPI_ResultBool(context, status.needsRestart);
    SCPI_ResultInt32(context, status.progress);
    SCPI_ResultText(context, status.message.c_str());

    return SCPI_RES_OK;
}

static scpi_result_t startSoftwareUpdate(scpi_t *context, bool (*start)()) {
    if (software_update::getStatus().state == software_update::STATE_NOT_SUPPORTED) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }
    if (!start()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }
    return SCPI_RES_OK;
}

// SYSTem:UPDate:SOFTware:CHECk
scpi_result_t scpi_cmd_systemUpdateSoftwareCheck(scpi_t *context) {
    return startSoftwareUpdate(context, software_update::check);
}

// SYSTem:UPDate:SOFTware:CHECk:AUTO <bool>
scpi_result_t scpi_cmd_systemUpdateSoftwareCheckAuto(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }
    persist_conf::setUpdateCheckEnabled(enable);
    return SCPI_RES_OK;
}

// SYSTem:UPDate:SOFTware:CHECk:AUTO?
scpi_result_t scpi_cmd_systemUpdateSoftwareCheckAutoQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::devConf.updateCheckEnabled);
    return SCPI_RES_OK;
}

// SYSTem:UPDate:SOFTware:DOWNload
scpi_result_t scpi_cmd_systemUpdateSoftwareDownload(scpi_t *context) {
    if (software_update::getStatus().available.empty()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }
    return startSoftwareUpdate(context, [] { return software_update::download(false); });
}

// they switch the outputs off without a question on the display
static scpi_result_t startInstallation(scpi_t *context, bool isPossible, bool (*start)()) {
    if (!persist_conf::devConf.developerMode) {
        SCPI_ErrorPush(context, SCPI_ERROR_COMMAND_PROTECTED);
        return SCPI_RES_ERR;
    }
    if (!isPossible) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }
    return startSoftwareUpdate(context, start);
}

// SYSTem:UPDate:SOFTware:INSTall
scpi_result_t scpi_cmd_systemUpdateSoftwareInstall(scpi_t *context) {
    auto status = software_update::getStatus();
    return startInstallation(context, !status.available.empty() && status.isDownloaded, software_update::install);
}

// SYSTem:UPDate:SOFTware:ROLLback
scpi_result_t scpi_cmd_systemUpdateSoftwareRollback(scpi_t *context) {
    return startInstallation(context, !software_update::getStatus().previous.empty(), software_update::rollback);
}

} // namespace scpi
} // namespace eez
