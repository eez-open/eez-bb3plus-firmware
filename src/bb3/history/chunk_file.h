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

/* The format of the sample files of the field history

All the numbers are little endian. A file is a FileHeader, then chunks: a
ChunkHeader and its payload. A chunk is written at once and never changed, new
ones are added to the end of the file:

    CHUNK_SOURCE    the first one: the module name and the serial number
    CHUNK_FIELD     describes a field (FieldHeader, then its texts), its index
                    in the file is ChunkHeader::field, from 0
    the data        the chunks of the kind of the file: summary_file.h,
                    detail_file.h

After a power cut the end of a file can be damaged: open cuts it at the first
chunk that isn't complete.
*/

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <functional>
#include <string>
#include <vector>

namespace eez {
namespace history {

static const uint32_t FILE_MAGIC = 0x485A4545;  // "EEZH"
static const uint32_t CHUNK_MAGIC = 0x4B4E4843; // "CHNK"
static const uint16_t FILE_VERSION = 1;

enum FileKind {
    FILE_SUMMARY = 0,
    FILE_DETAIL = 1
};

struct FileHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t kind; // FileKind
    uint32_t period; // of a summary file: seconds in a record
    uint32_t reserved;
    int64_t start; // UTC, seconds since 1970: the start of the day of a summary file
};
static_assert(sizeof(FileHeader) == 24, "FileHeader");

enum ChunkType {
    CHUNK_SOURCE = 1,
    CHUNK_FIELD = 2,
    CHUNK_RECORDS = 3,
    CHUNK_DETAIL = 4
};

struct ChunkHeader {
    uint32_t magic;
    uint16_t type;
    uint16_t field;
    uint32_t length; // of the payload, bytes
    uint32_t crc;    // CRC-32 of the header with crc 0 and the CRC-32 of the payload
    int64_t time;    // of the first record or sample, in the unit of the chunk type
};
static_assert(sizeof(ChunkHeader) == 24, "ChunkHeader");

struct SourceInfo {
    std::string moduleName;
    std::string serialNumber;
};

// A field is the same field as long as its name, unit and bits are the same.
struct FieldInfo {
    std::string name;
    std::string label;
    // per theme, labels_and_colors::getColorPerTheme
    std::string color;
    uint16_t unit = 0;
    uint8_t bits = 0;
    // the module channel index
    uint8_t channel = 0;

    bool isSame(const FieldInfo &field) const {
        return name == field.name && unit == field.unit && bits == field.bits;
    }
};

// Writes the file.
class ChunkWriter {
public:
    ChunkWriter() = default;
    ~ChunkWriter();
    ChunkWriter(const ChunkWriter &) = delete;
    ChunkWriter &operator=(const ChunkWriter &) = delete;

    // Opens the file, or makes it. The damaged end of the file is cut off.
    // False if it can't be written or is of another version or kind.
    bool open(const std::string &path, FileKind kind, int64_t start, uint32_t period, const SourceInfo &source);
    bool isOpen() const {
        return m_fp != nullptr;
    }
    uint64_t getSize() const {
        return m_size;
    }
    // Adds a chunk of the field, and before the first one its description.
    bool write(const FieldInfo &field, uint16_t type, int64_t time, const void *payload, uint32_t length);
    // The file can be read up to here (not yet on the disk).
    bool flush();
    // Writes everything to the disk.
    bool sync();
    void close();

private:
    FILE *m_fp = nullptr;
    uint64_t m_size = 0;
    std::vector<FieldInfo> m_fields;

    bool writeChunk(uint16_t type, uint16_t field, int64_t time, const void *payload, uint32_t length);
};

// The payload of a data chunk that is being read.
class ChunkPayload {
public:
    ChunkPayload(FILE *fp, const ChunkHeader &header) : m_fp(fp), m_header(header) {
    }
    uint32_t getLength() const {
        return m_header.length;
    }
    // Reads a part of it, without the check of its CRC.
    bool read(void *data, uint32_t offset, uint32_t size);
    // Reads all of it, false if it is damaged.
    bool readAll(std::vector<uint8_t> &data);
    bool isDamaged() const {
        return m_damaged;
    }

private:
    FILE *m_fp;
    ChunkHeader m_header;
    uint32_t m_position = 0;
    bool m_damaged = false;
};

struct ChunkReader {
    std::function<void(const SourceInfo &source)> onSource;
    std::function<void(const FieldInfo &field)> onField;
    // a data chunk, it reads what it needs of the payload
    std::function<void(const FieldInfo &field, uint16_t type, int64_t time, ChunkPayload &payload)> onChunk;
};

// Reads the file up to the first damaged chunk, false if there is no such file
// or it is of another version or kind. The callbacks can be empty.
bool readChunkFile(const std::string &path, FileKind kind, const ChunkReader &reader);
// The size of the file up to the first damaged chunk (all of them are checked)
// and its fields. False as readChunkFile.
bool checkChunkFile(const std::string &path, FileKind kind, uint64_t &validSize, std::vector<FieldInfo> *fields = nullptr);

// the date of the days since 1970
void getDate(int64_t days, int &year, unsigned &month, unsigned &day);
int64_t getDays(int year, unsigned month, unsigned day);

} // namespace history
} // namespace eez
