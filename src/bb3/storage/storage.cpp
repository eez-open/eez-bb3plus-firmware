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

#include <sys/stat.h>
#include <sys/types.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>

#include <eez/core/util.h>

#include <bb3/datetime.h>
#include <bb3/firmware.h>
#include <bb3/history/history.h>
#include <bb3/persist_conf.h>
#include <bb3/platform/platform.h>
#include <bb3/scpi/regs.h>
#include <bb3/scpi/scpi.h>
#include <bb3/storage/file.h>
#include <bb3/storage/storage.h>

#include <bb3/gui/app_context.h>

namespace eez {
namespace storage {

TestResult g_testResult = TEST_FAILED;

static void setError(int *err, int error) {
    if (err) {
        *err = error;
    }
}

static const std::string &getRootPath() {
    // made once, the first caller can be any thread
    static const std::string rootPath = platform::getDataFolderPath() + "/storage";
    return rootPath;
}

std::string getRealPath(const char *path) {
    std::string realPath = getRootPath();

    if (*path && *path != '/') {
        realPath += '/';
    }
    realPath += path;

    while (realPath.size() > getRootPath().size() && (realPath.back() == '/' || realPath.back() == '\\')) {
        realPath.pop_back();
    }

    return realPath;
}

// The last write time of a real path, UTC.
static bool getModifiedTimeUtc(const std::string &realPath, uint32_t &modifiedTime) {
#ifdef _WIN32
    struct _stat64 st;
    if (_stat64(realPath.c_str(), &st) != 0) {
        return false;
    }
#else
    struct stat st;
    if (stat(realPath.c_str(), &st) != 0) {
        return false;
    }
#endif
    modifiedTime = (uint32_t)st.st_mtime;
    return true;
}

static uint32_t utcToLocal(uint32_t utc) {
    return datetime::utcToLocal(utc);
}

////////////////////////////////////////////////////////////////////////////////

void init() {
    static const char *const STANDARD_DIRS[] = {
        LISTS_DIR,
        PROFILES_DIR,
        RECORDINGS_DIR,
        SCREENSHOTS_DIR,
        SCRIPTS_DIR,
        UPDATES_DIR,
        LOGS_DIR,
        DEBUG_LOGS_DIR
    };

    bool result = true;

    std::error_code ec;
    std::filesystem::create_directories(getRootPath(), ec);
    if (ec) {
        result = false;
    }

    for (const char *dirPath : STANDARD_DIRS) {
        std::filesystem::create_directories(getRealPath(dirPath), ec);
        if (ec) {
            result = false;
        }
    }

    g_testResult = result ? TEST_OK : TEST_FAILED;
}

bool test() {
    bool result = g_testResult != TEST_FAILED;

    setQuesBits(QUES_MMEM, !result);
    if (!result) {
        scpi::generateError(SCPI_ERROR_MASS_STORAGE_ERROR);
    }

    return result;
}

////////////////////////////////////////////////////////////////////////////////

bool exists(const char *path, int *err) {
    std::error_code ec;
    if (!std::filesystem::exists(getRealPath(path), ec)) {
        setError(err, SCPI_ERROR_FILE_NAME_NOT_FOUND);
        return false;
    }
    return true;
}

std::string getFreeFilePath(const std::string &filePath) {
    std::string freePath = filePath;
    size_t nameEnd = std::min(filePath.rfind('.'), filePath.size());
    for (int i = 2; exists(freePath.c_str(), nullptr); i++) {
        freePath = filePath.substr(0, nameEnd) + " (" + std::to_string(i) + ")" + filePath.substr(nameEnd);
    }
    return freePath;
}

bool makeParentDir(const char *filePath, int *err) {
    char dirPath[MAX_PATH_LENGTH + 1];
    getParentDir(filePath, dirPath);

    std::string realPath = getRealPath(dirPath);

    std::error_code ec;
    if (!std::filesystem::exists(realPath, ec)) {
        std::filesystem::create_directories(realPath, ec);
        if (ec) {
            setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
            return false;
        }
        onStorageFileChangeHook(dirPath);
    }

    return true;
}

bool catalog(const char *dirPath, void *param, void (*callback)(void *param, const CatalogEntry &entry), int *numFiles, int *err) {
    *numFiles = 0;

    std::error_code ec;
    std::filesystem::directory_iterator it(getRealPath(dirPath), ec);
    if (ec) {
        setError(err, SCPI_ERROR_FILE_NAME_NOT_FOUND);
        return false;
    }

    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        try {
            std::string name = it->path().filename().string();
            std::string realPath = it->path().string();

            CatalogEntry entry;
            entry.name = name.c_str();

            std::error_code entryEc;
            if (it->is_directory(entryEc)) {
                entry.type = FILE_TYPE_DIRECTORY;
                entry.size = 0;
            } else {
                entry.type = getFileTypeFromExtension(entry.name);
                uintmax_t size = it->file_size(entryEc);
                entry.size = entryEc ? 0 : (size_t)size;
            }

            uint32_t modifiedTime;
            entry.modifiedTime = getModifiedTimeUtc(realPath, modifiedTime) ? utcToLocal(modifiedTime) : 0;

            (*numFiles)++;
            callback(param, entry);
        } catch (...) {
            // a name that can't be converted (Windows): the entry is skipped
        }
    }

    return true;
}

bool catalogLength(const char *dirPath, size_t *length, int *err) {
    *length = 0;

    std::error_code ec;
    std::filesystem::directory_iterator it(getRealPath(dirPath), ec);
    if (ec) {
        setError(err, SCPI_ERROR_FILE_NAME_NOT_FOUND);
        return false;
    }

    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        ++(*length);
    }

    return true;
}

bool moveFile(const char *sourcePath, const char *destinationPath, int *err) {
    if (!exists(sourcePath, err)) {
        return false;
    }

    std::error_code ec;
    std::filesystem::rename(getRealPath(sourcePath), getRealPath(destinationPath), ec);
    if (ec) {
        setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
        return false;
    }

    history::onFileMoved(sourcePath, destinationPath);
    onStorageFileChangeHook(sourcePath, destinationPath);

    return true;
}

bool copyFile(const char *sourcePath, const char *destinationPath, bool showProgress, int *err) {
    File sourceFile;
    if (!sourceFile.open(sourcePath, File::MODE_READ)) {
        setError(err, SCPI_ERROR_FILE_NAME_NOT_FOUND);
        return false;
    }

    File destinationFile;
    if (!destinationFile.open(destinationPath, File::MODE_CREATE)) {
        sourceFile.close();
        setError(err, SCPI_ERROR_FILE_NAME_NOT_FOUND);
        return false;
    }

    const size_t CHUNK_SIZE = 512;
    uint8_t buffer[CHUNK_SIZE];
    // the size at the start, also of a file that grows during the copying (the
    // debug log)
    size_t totalSize = sourceFile.size();
    size_t totalWritten = 0;

    while (true) {
        size_t chunkSize = std::min(CHUNK_SIZE, totalSize - totalWritten);
        size_t size = sourceFile.read(buffer, chunkSize);

        size_t written = destinationFile.write(buffer, size);
        if (written != size) {
            sourceFile.close();
            destinationFile.close();
            deleteFile(destinationPath, nullptr);
            setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
            return false;
        }

        totalWritten += written;

        if (showProgress) {
            if (!gui::updateProgressPage(totalWritten, totalSize)) {
                sourceFile.close();
                destinationFile.close();
                deleteFile(destinationPath, nullptr);
                setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
                gui::hideProgressPage();
                return false;
            }
        }

        if (size < chunkSize || totalWritten == totalSize) {
            break;
        }
    }

    sourceFile.close();
    destinationFile.close();

    if (totalWritten != totalSize) {
        deleteFile(destinationPath, nullptr);
        setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
        return false;
    }

    onStorageFileChangeHook(destinationPath);

    return true;
}

bool deleteFile(const char *filePath, int *err) {
    if (!exists(filePath, err)) {
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::remove(getRealPath(filePath), ec) || ec) {
        setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
        return false;
    }

    history::onFileDeleted();
    onStorageFileChangeHook(filePath);

    return true;
}

bool makeDir(const char *dirPath, int *err) {
    std::error_code ec;
    std::filesystem::create_directories(getRealPath(dirPath), ec);
    if (ec) {
        setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
        return false;
    }

    onStorageFileChangeHook(dirPath);

    return true;
}

bool removeDir(const char *dirPath, int *err) {
    std::string realPath = getRealPath(dirPath);

    std::error_code ec;
    if (!std::filesystem::is_directory(realPath, ec) || !std::filesystem::remove(realPath, ec) || ec) {
        setError(err, SCPI_ERROR_MASS_STORAGE_ERROR);
        return false;
    }

    onStorageFileChangeHook(dirPath);

    return true;
}

bool getModifiedTime(const char *path, uint32_t &modifiedTime, int *err) {
    uint32_t utc;
    if (!getModifiedTimeUtc(getRealPath(path), utc)) {
        setError(err, SCPI_ERROR_FILE_NAME_NOT_FOUND);
        return false;
    }
    modifiedTime = utcToLocal(utc);
    return true;
}

////////////////////////////////////////////////////////////////////////////////

bool getInfo(uint64_t &usedSpace, uint64_t &freeSpace, bool fromCache) {
    static bool g_result;
    static uint64_t g_usedSpace;
    static uint64_t g_freeSpace;

    if (!g_result || !fromCache) {
        std::error_code ec;
        std::filesystem::space_info info = std::filesystem::space(getRootPath(), ec);
        g_result = !ec;
        if (g_result) {
            // free: what BB3+ can write (without the blocks reserved for root)
            g_usedSpace = info.capacity - info.available;
            g_freeSpace = info.available;
        }
    }

    usedSpace = g_usedSpace;
    freeSpace = g_freeSpace;
    return g_result;
}

} // namespace storage
} // namespace eez
