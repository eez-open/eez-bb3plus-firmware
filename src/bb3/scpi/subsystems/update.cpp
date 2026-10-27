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

#include <bb3-module.h>

#include <bb3/persist_conf.h>
#include <bb3/scpi/params.h>
#include <bb3/scpi/scpi.h>
#include <bb3/storage/storage.h>
#include <bb3/system_update/firmware_image.h>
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
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    // it switches the outputs off without a question on the display
    if (!persist_conf::devConf.developerMode) {
        SCPI_ErrorPush(context, SCPI_ERROR_COMMAND_PROTECTED);
        return SCPI_RES_ERR;
    }

    if (!storage::exists(filePath, nullptr)) {
        SCPI_ErrorPush(context, SCPI_ERROR_FILE_NOT_FOUND);
        return SCPI_RES_ERR;
    }

    if (!system_update::start(target, filePath)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// SYSTem:UPDate:MODule <slot>, <file>
scpi_result_t scpi_cmd_systemUpdateModule(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }
    return startUpdate(context, slotIndex);
}

// SYSTem:UPDate:SYSMcu <file>
scpi_result_t scpi_cmd_systemUpdateSysmcu(scpi_t *context) {
    return startUpdate(context, system_update::TARGET_SYSMCU);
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

} // namespace scpi
} // namespace eez
