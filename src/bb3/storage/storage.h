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

#include <string>

#include <eez/core/os.h>

#include <bb3/storage/file_type.h>

// The BB3+ storage: the folder "storage" in the BB3+ data folder
// (platform::getDataFolderPath), ~/.bb3_plus/storage on CM5. BB3+ paths are
// absolute paths in it: "/" is the folder itself, "/Profiles/1.profile" a file
// in it. The functions that return false set *err (if not nullptr) to the
// SCPI error.

namespace eez {
namespace storage {

extern TestResult g_testResult;

// At the start of the boot: makes the storage folder and its standard folders
// (Lists, Profiles, Recordings, ...).
void init();
// The result of init; the SCPI error and QUES_MMEM if it failed.
bool test();

// The real path of a BB3+ path.
std::string getRealPath(const char *path);

bool exists(const char *path, int *err);
// The path, or if there is such a file, one with a number: "/Recordings/U (2).dlog".
std::string getFreeFilePath(const std::string &filePath);
// Makes the folder of the file, with its parents.
bool makeParentDir(const char *filePath, int *err);

struct CatalogEntry {
    const char *name;
    FileType type;
    size_t size; // 0 for a folder
    uint32_t modifiedTime; // BB3+ local time (datetime)
};
// Calls callback for each file and folder in the folder.
bool catalog(const char *dirPath, void *param, void (*callback)(void *param, const CatalogEntry &entry), int *numFiles, int *err);
bool catalogLength(const char *dirPath, size_t *length, int *err);

bool moveFile(const char *sourcePath, const char *destinationPath, int *err);
bool copyFile(const char *sourcePath, const char *destinationPath, bool showProgress, int *err);
bool deleteFile(const char *filePath, int *err);
// Makes the folder, with its parents.
bool makeDir(const char *dirPath, int *err);
// Removes an empty folder.
bool removeDir(const char *dirPath, int *err);

// The last write time of a file or folder, BB3+ local time (datetime).
bool getModifiedTime(const char *path, uint32_t &modifiedTime, int *err);

// The space of the file system the storage folder is on. fromCache: the
// result of the last call that wasn't fromCache.
bool getInfo(uint64_t &usedSpace, uint64_t &freeSpace, bool fromCache);

} // namespace storage

// A file or folder was added, changed, moved or removed through the storage
// functions. The file manager implements it (reloads its folder).
void onStorageFileChangeHook(const char *filePath1, const char *filePath2 = nullptr);

} // namespace eez
