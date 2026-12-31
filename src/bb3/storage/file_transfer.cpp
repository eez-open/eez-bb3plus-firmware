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

#include <atomic>

#include <eez/core/util.h>

#include <bb3/event_queue.h>
#include <bb3/firmware.h>
#include <bb3/tasks.h>

#include <bb3/scpi/scpi.h>
#include <bb3/scpi/sequencing.h>

#include <bb3/storage/file.h>
#include <bb3/storage/file_transfer.h>
#include <bb3/storage/storage.h>

#include <bb3/gui/app_context.h>

namespace eez {
namespace file_transfer {

////////////////////////////////////////////////////////////////////////////////
// Upload

bool upload(const char *filePath, scpi_t *context, int *err) {
    storage::File file;
    if (!file.open(filePath, storage::File::MODE_READ)) {
        if (err)
            *err = SCPI_ERROR_FILE_NAME_NOT_FOUND;
        return false;
    }

    bool result = true;

    // The size at the start: a file that grows during the upload (the debug
    // log) is sent up to it, the header of the block has it.
    size_t totalSize = file.size();
    size_t uploaded = 0;

    gui::showProgressPage("Uploading...");

    if (err) {
        *err = SCPI_ERROR_NO_ERROR;
    }

    SCPI_ResultArbitraryBlockHeader(context, totalSize);

    const size_t CHUNK_SIZE = 512;
    uint8_t buffer[CHUNK_SIZE];

    while (true) {
        size_t chunkSize = MIN(CHUNK_SIZE, totalSize - uploaded);
        size_t size = file.read(buffer, chunkSize);

        SCPI_ResultArbitraryBlockData(context, buffer, size);

        uploaded += size;

        // the client is gone, the rest would go nowhere
        if (scpi::hasOutputFailed(context)) {
            event_queue::pushEvent(event_queue::EVENT_ERROR_FILE_UPLOAD_FAILED);
            if (err) {
                *err = SCPI_ERROR_FILE_TRANSFER_ABORTED;
            }
            result = false;
            break;
        }

        if (!gui::updateProgressPage(uploaded, totalSize)) {
            event_queue::pushEvent(event_queue::EVENT_WARNING_FILE_UPLOAD_ABORTED);
            if (err) {
                *err = SCPI_ERROR_FILE_TRANSFER_ABORTED;
            }
            result = false;
            break;
        }

        if (size < chunkSize) {
            if (err) {
                *err = SCPI_ERROR_MASS_STORAGE_ERROR;
            }
            result = false;
            break;
        }

        if (uploaded == totalSize) {
            break;
        }
    }

    file.close();

    context->interface->flush(context);

    gui::hideProgressPage();

    return result;
}

////////////////////////////////////////////////////////////////////////////////
// Download

// the largest file MMEMory:DOWNload accepts, 2 GiB
static const uint32_t DOWNLOAD_SIZE_MAX = 2147483648u;

// how long a block write is retried, the file is reopened between the tries
static const uint32_t DOWNLOAD_WRITE_TIMEOUT_MS = 10000;

static char g_downloadFilePath[MAX_PATH_LENGTH + 1];
static uint32_t g_downloadSize;
static bool g_downloading;
static bool g_aborted;
static uint32_t g_downloaded;

static storage::File g_downloadFile;

// the client of the download in progress
static std::atomic<scpi_t *> g_downloadClient;

static void startDownload(scpi_t *context) {
    g_downloading = true;
    g_downloadClient = context;
    g_downloaded = 0;
    gui::showProgressPage("Downloading...", abortDownload);
}

static void finishDownload(int16_t eventId) {
    g_downloadFile.close();
    onStorageFileChangeHook(g_downloadFilePath);

    if (eventId != event_queue::EVENT_INFO_FILE_DOWNLOAD_SUCCEEDED) {
        storage::deleteFile(g_downloadFilePath, 0);
    }
    event_queue::pushEvent(eventId);
    gui::hideProgressPage();
    g_downloading = false;
    g_downloadClient = nullptr;
    g_downloadFilePath[0] = 0;
}

// Appends the block to the file (create: the first block, the file is created
// or truncated).
static bool writeBlock(bool create, const void *buffer, size_t size, int *perr) {
    if (create) {
        if (!g_downloadFile.open(g_downloadFilePath, storage::File::MODE_CREATE)) {
            if (perr) {
                *perr = SCPI_ERROR_FILE_NAME_NOT_FOUND;
            }
            return false;
        }
    }

    int err = SCPI_ERROR_MASS_STORAGE_ERROR;

    uint32_t timeout = millis() + DOWNLOAD_WRITE_TIMEOUT_MS;
    while (millis() < timeout) {
        size_t written = g_downloadFile.write((const uint8_t *)buffer, size);
        if (written == size) {
            if (g_downloadFile.sync()) {
                return true;
            }
        }

        bool ropened = false;

        while (millis() < timeout) {
            if (g_downloadFile.open(g_downloadFilePath, storage::File::MODE_UPDATE)) {
                if (g_downloadFile.seek(g_downloaded)) {
                    ropened = true;
                    break;
                }
            }
        }

        if (!ropened) {
            break;
        }
    }

    if (perr) {
        *perr = err;
    }
    return false;
}

void setDownloadFileName(const char *filePath) {
    // the download in progress is finished, the name is for the next one
    if (g_downloading) {
        finishDownload(event_queue::EVENT_INFO_FILE_DOWNLOAD_SUCCEEDED);
    }

    stringCopy(g_downloadFilePath, sizeof(g_downloadFilePath), filePath);
    g_downloadSize = 0;
    g_aborted = false;
}

bool setDownloadSize(uint32_t size) {
    if (size > DOWNLOAD_SIZE_MAX) {
        return false;
    }
    g_downloadSize = size;
    return true;
}

int checkDownloadData() {
    if (g_aborted) {
        return SCPI_ERROR_FILE_TRANSFER_ABORTED;
    }

    if (g_downloadFilePath[0] == 0) {
        return SCPI_ERROR_FILE_NAME_ERROR;
    }

    return SCPI_ERROR_NO_ERROR;
}

bool downloadData(scpi_t *context, const void *buffer, size_t size, int *err) {
    bool create = !g_downloading;
    if (create) {
        startDownload(context);
    }

    if (!writeBlock(create, buffer, size, err)) {
        finishDownload(event_queue::EVENT_ERROR_FILE_DOWNLOAD_FAILED);
        return false;
    }

    g_downloaded += (uint32_t)size;
    gui::updateProgressPage(g_downloaded, g_downloadSize);

    return true;
}

void abortDownload() {
    if (!isBackgroundThread()) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_ABORT_DOWNLOADING);
    } else if (g_downloading) {
        // the file of this download (made by its first block) is deleted;
        // nothing to do before the first block
        finishDownload(event_queue::EVENT_WARNING_FILE_DOWNLOAD_ABORTED);
        g_aborted = true;
    }
}

void onClientDisconnected(scpi_t *context) {
    if (g_downloadClient != context) {
        return;
    }

    // in the background thread, like the commands of the download
    scpi::runBuiltin(context, [](scpi_t *context) {
        // it can be aborted on the display meanwhile
        if (g_downloadClient == context) {
            finishDownload(event_queue::EVENT_ERROR_FILE_DOWNLOAD_FAILED);
            g_aborted = true;
        }
        return SCPI_RES_OK;
    });
}

} // namespace file_transfer
} // namespace eez
