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

#include <stddef.h>
#include <stdint.h>

#include <scpi/scpi.h>

// File transfer between BB3+ and a SCPI client, with a progress page.
// MMEMory:UPLoad? and MMEMory:DOWNload are its SCPI commands (mmem.cpp); the
// file manager and the history page upload files too.

namespace eez {
namespace file_transfer {

// Sends the file as an arbitrary block result of the context. The progress
// page can abort it (SCPI_ERROR_FILE_TRANSFER_ABORTED), and it ends with the
// same error when the client is gone (EVENT_ERROR_FILE_UPLOAD_FAILED).
bool upload(const char *filePath, scpi_t *context, int *err);

// A download is MMEMory:DOWNload:FNAMe, SIZE, one DATA for each block and
// FNAMe again, which finishes it. ABORt or the progress page abort it, and a
// failed or aborted download deletes the file. It fails when its client, the
// one that sent the first block, disconnects.

// FNAMe: finishes the running download, or sets the file of the next one.
void setDownloadFileName(const char *filePath);
// SIZE: the size the progress page shows; false if it is over the limit.
bool setDownloadSize(uint32_t size);
// DATA, before its block is read: 0 or the SCPI error (the download was
// aborted, or there is no file name).
int checkDownloadData();
// DATA: writes the block, the first one creates the file. An error ends the
// download.
bool downloadData(scpi_t *context, const void *buffer, size_t size, int *err);
// ABORt, also the abort button of the progress page (any thread).
void abortDownload();
// The connection of the context is closed (SCPI thread).
void onClientDisconnected(scpi_t *context);

} // namespace file_transfer
} // namespace eez
