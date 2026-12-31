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

#include <stdio.h>

#include <bb3/storage/file_type.h>

#include <bb3/firmware.h>

#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/storage/file_transfer.h>
#include <bb3/list/list_program.h>
#include <bb3/profile.h>
#include <bb3/scpi/scpi.h>
#include <bb3/trigger.h>

#include <bb3/storage/storage.h>

#include <bb3/gui/app_context.h>

#include <bb3/system.h>

namespace eez {

using namespace scpi;

namespace scpi {

////////////////////////////////////////////////////////////////////////////////

static void addExtension(char *filePath, const char *ext) {
    if (!endsWith(filePath, ext)) {
        stringAppendString(filePath, MAX_PATH_LENGTH, ext);
    }
}

// Pushes the error of a failed file operation (storage, list, profile), a
// mass storage error if the operation didn't set one.
static scpi_result_t fileError(scpi_t *context, int err) {
    SCPI_ErrorPush(context, err != SCPI_ERROR_NO_ERROR ? err : SCPI_ERROR_MASS_STORAGE_ERROR);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_mmemoryCdirectory(scpi_t *context) {
    char dirPath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, dirPath, true)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!storage::exists(dirPath, &err)) {
        return fileError(context, err);
    }

    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;
    stringCopy(userContext->currentDirectory, sizeof(userContext->currentDirectory), dirPath);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryCdirectoryQ(scpi_t *context) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;
    if (userContext->currentDirectory[0]) {
        SCPI_ResultText(context, userContext->currentDirectory);
    } else {
        SCPI_ResultText(context, "/");
    }

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

// "<name>,<type>,<size>,<modified>"
static void catalogCallback(void *param, const storage::CatalogEntry &entry) {
    scpi_t *context = (scpi_t *)param;
    const char *name = entry.name;

    char buffer[MAX_PATH_LENGTH + 64];

    // max. MAX_PATH_LENGTH characters
    size_t nameLength = strlen(name);
    size_t position;
    if (nameLength > MAX_PATH_LENGTH) {
        memcpy(buffer, name, MAX_PATH_LENGTH);
        position = MAX_PATH_LENGTH;
    } else {
        memcpy(buffer, name, nameLength);
        position = nameLength;
    }

    // max. 10 characters
    const char *scpiTypeName = getFileTypeScpiName(entry.type);

    buffer[position++] = ',';
    stringCopy(buffer + position, sizeof(buffer) - position, scpiTypeName);
    position += strlen(scpiTypeName);
    buffer[position++] = ',';

    // max. 10 characters (for 4294967296)
    position += snprintf(buffer + position, sizeof(buffer) - position, "%lu", (unsigned long)entry.size);

    // local time, 2026-12-04T13:45:10; empty if not known
    buffer[position++] = ',';
    buffer[position] = 0;
    if (entry.modifiedTime) {
        int year, month, day, hour, minute, second;
        datetime::breakTime(entry.modifiedTime, year, month, day, hour, minute, second);
        snprintf(buffer + position, sizeof(buffer) - position, "%04d-%02d-%02dT%02d:%02d:%02d", year, month, day, hour,
                 minute, second);
    }

    SCPI_ResultText(context, buffer);
}

scpi_result_t scpi_cmd_mmemoryCatalogQ(scpi_t *context) {
    char dirPath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, dirPath, false)) {
        return SCPI_RES_ERR;
    }

    int numFiles;
    int err;
    if (!storage::catalog(dirPath, context, catalogCallback, &numFiles, &err)) {
        return fileError(context, err);
    }

    if (numFiles == 0) {
    	SCPI_ResultText(context, "");
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryCatalogLengthQ(scpi_t *context) {
    char dirPath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, dirPath, false)) {
        return SCPI_RES_ERR;
    }

    size_t length;
    int err;
    if (!storage::catalogLength(dirPath, &length, &err)) {
        return fileError(context, err);
    }

    SCPI_ResultUInt32(context, (uint32_t)length);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryInformationQ(scpi_t *context) {
    uint64_t usedSpace, freeSpace;
    if (!storage::getInfo(usedSpace, freeSpace, false)) { // "false" means **do not** get storage info from cache
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt64(context, usedSpace);
    SCPI_ResultUInt64(context, freeSpace);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_mmemoryUploadQ(scpi_t *context) {
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!file_transfer::upload(filePath, context, &err)) {
        if (err != SCPI_ERROR_FILE_TRANSFER_ABORTED) {
            event_queue::pushEvent(event_queue::EVENT_ERROR_FILE_UPLOAD_FAILED);
        }

        return fileError(context, err);
    }

    event_queue::pushEvent(event_queue::EVENT_INFO_FILE_UPLOAD_SUCCEEDED);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_mmemoryDownloadFname(scpi_t *context) {
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    file_transfer::setDownloadFileName(filePath);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryDownloadSize(scpi_t *context) {
    uint32_t size;
    if (!SCPI_ParamUInt32(context, &size, true)) {
        return SCPI_RES_ERR;
    }

    if (!file_transfer::setDownloadSize(size)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryDownloadData(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    int err = file_transfer::checkDownloadData();
    if (err != SCPI_ERROR_NO_ERROR) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    const char *buffer;
    size_t size;
    if (!SCPI_ParamArbitraryBlock(context, &buffer, &size, true)) {
        return SCPI_RES_ERR;
    }

    if (!file_transfer::downloadData(context, buffer, size, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryDownloadAbort(scpi_t *context) {
    file_transfer::abortDownload();
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_mmemoryMove(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    char sourcePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, sourcePath, true)) {
        return SCPI_RES_ERR;
    }

    char destinationPath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, destinationPath, true)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!storage::moveFile(sourcePath, destinationPath, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryCopy(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    char sourcePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, sourcePath, true)) {
        return SCPI_RES_ERR;
    }

    char destinationPath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, destinationPath, true)) {
        return SCPI_RES_ERR;
    }

    gui::showProgressPage("Copying...");

    int err = 0;
    bool result = storage::copyFile(sourcePath, destinationPath, true, &err);

    gui::hideProgressPage();

    if (!result) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryDelete(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!storage::deleteFile(filePath, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryMdirectory(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    char dirPath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, dirPath, false)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!storage::makeDir(dirPath, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryRdirectory(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    char dirPath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, dirPath, false)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!storage::removeDir(dirPath, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_mmemoryDateQ(scpi_t *context) {
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    uint32_t modifiedTime;
    int err;
    if (!storage::getModifiedTime(filePath, modifiedTime, &err)) {
        return fileError(context, err);
    }

    int year, month, day, hour, minute, second;
    datetime::breakTime(modifiedTime, year, month, day, hour, minute, second);

    char buffer[16] = { 0 };
    snprintf(buffer, sizeof(buffer), "%d, %d, %d", year, month, day);
    SCPI_ResultCharacters(context, buffer, strlen(buffer));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryTimeQ(scpi_t *context) {
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    uint32_t modifiedTime;
    int err;
    if (!storage::getModifiedTime(filePath, modifiedTime, &err)) {
        return fileError(context, err);
    }

    int year, month, day, hour, minute, second;
    datetime::breakTime(modifiedTime, year, month, day, hour, minute, second);

    char buffer[16] = { 0 };
    snprintf(buffer, sizeof(buffer), "%d, %d, %d", hour, minute, second);
    SCPI_ResultCharacters(context, buffer, strlen(buffer));

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_mmemoryLock(scpi_t *context) {
    if (!checkPassword(context, persist_conf::PASSWORD_TYPE_SYSTEM)) {
        return SCPI_RES_ERR;
    }

    persist_conf::setStorageLocked(true);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryLockQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::isStorageLocked());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryUnlock(scpi_t *context) {
    if (!checkPassword(context, persist_conf::PASSWORD_TYPE_SYSTEM)) {
        return SCPI_RES_ERR;
    }

    persist_conf::setStorageLocked(false);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_mmemoryLoadList(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (!trigger::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
        return SCPI_RES_ERR;
    }

    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!list::loadList(power_channels::getPowerChannelIndex(channelAddress), filePath, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryStoreList(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (!list::areListLengthsEquivalent(power_channels::getPowerChannelIndex(channelAddress))) {
        SCPI_ErrorPush(context, SCPI_ERROR_LIST_LENGTHS_NOT_EQUIVALENT);
        return SCPI_RES_ERR;
    }

    char filePath[MAX_PATH_LENGTH + sizeof(LIST_EXT) + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    addExtension(filePath, LIST_EXT);

    int err;
    if (!list::saveList(power_channels::getPowerChannelIndex(channelAddress), filePath, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_mmemoryLoadProfile(scpi_t *context) {
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!profile::recallFromFile(filePath, 0, false, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mmemoryStoreProfile(scpi_t *context) {
    if (persist_conf::isStorageLocked()) {
        SCPI_ErrorPush(context, SCPI_ERROR_MEDIA_PROTECTED);
        return SCPI_RES_ERR;
    }

    char filePath[MAX_PATH_LENGTH + sizeof(PROFILE_EXT) + 1];
    if (!getFilePath(context, filePath, true)) {
        return SCPI_RES_ERR;
    }

    addExtension(filePath, PROFILE_EXT);

    int err;
    if (!profile::saveToFile(filePath, false, &err)) {
        return fileError(context, err);
    }

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
