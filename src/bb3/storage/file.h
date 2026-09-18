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
#include <stdio.h>

namespace eez {
namespace storage {

// A file in the storage, by its BB3+ path (storage.h). Closed by the
// destructor.
class File {
public:
    enum Mode {
        MODE_READ,   // an existing file
        MODE_CREATE, // a new file, or an existing one made empty
        MODE_APPEND, // writes at the end, the file is made if it doesn't exist
        MODE_UPDATE  // an existing file, read and written from the start
    };

    File() = default;
    ~File();

    File(const File &) = delete;
    File &operator=(const File &) = delete;

    bool open(const char *path, Mode mode = MODE_READ);
    bool close();
    bool isOpen() const;

    size_t size();
    bool seek(size_t position);
    size_t tell();

    // one byte, -1 at the end of the file or on an error
    int read();
    size_t read(void *buffer, size_t size);
    size_t write(const void *buffer, size_t size);
    // writes the buffered data to the file
    bool sync();

private:
    FILE *m_fp = nullptr;
};

} // namespace storage
} // namespace eez
