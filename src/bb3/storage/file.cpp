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

#include <bb3/storage/file.h>
#include <bb3/storage/storage.h>

#include <stdint.h>

// 64-bit file offsets (dlog files can be larger than 2 GB)
#ifdef _WIN32
#define FSEEK _fseeki64
#define FTELL _ftelli64
#else
#define FSEEK fseeko
#define FTELL ftello
#endif

namespace eez {
namespace storage {

File::~File() {
    close();
}

bool File::open(const char *path, Mode mode) {
    close();

    static const char *const FOPEN_MODES[] = { "rb", "wb", "ab", "r+b" };

    m_fp = fopen(getRealPath(path).c_str(), FOPEN_MODES[mode]);
    return m_fp != nullptr;
}

bool File::close() {
    if (!m_fp) {
        return true;
    }
    int result = fclose(m_fp);
    m_fp = nullptr;
    return result == 0;
}

bool File::isOpen() const {
    return m_fp != nullptr;
}

size_t File::size() {
    int64_t position = FTELL(m_fp);
    FSEEK(m_fp, 0, SEEK_END);
    int64_t size = FTELL(m_fp);
    FSEEK(m_fp, position, SEEK_SET);
    return size < 0 ? 0 : (size_t)size;
}

bool File::seek(size_t position) {
    return FSEEK(m_fp, (int64_t)position, SEEK_SET) == 0;
}

size_t File::tell() {
    int64_t position = FTELL(m_fp);
    return position < 0 ? 0 : (size_t)position;
}

int File::read() {
    return getc(m_fp);
}

size_t File::read(void *buffer, size_t size) {
    return fread(buffer, 1, size, m_fp);
}

size_t File::write(const void *buffer, size_t size) {
    return fwrite(buffer, 1, size, m_fp);
}

bool File::sync() {
    return fflush(m_fp) == 0;
}

} // namespace storage
} // namespace eez
