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

#include <string.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include <eez/core/util.h>

#include <bb3/history/chunk_file.h>

namespace eez {
namespace history {

// a longer chunk is damaged
static const uint32_t MAX_CHUNK_LENGTH = 4 * 1024 * 1024;

////////////////////////////////////////////////////////////////////////////////

// Howard Hinnant, days_from_civil and civil_from_days
int64_t getDays(int year, unsigned month, unsigned day) {
    year -= month <= 2;
    int64_t era = (year >= 0 ? year : year - 399) / 400;
    unsigned yoe = (unsigned)(year - era * 400);
    unsigned doy = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

void getDate(int64_t days, int &year, unsigned &month, unsigned &day) {
    days += 719468;
    int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    unsigned doe = (unsigned)(days - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    day = doy - (153 * mp + 2) / 5 + 1;
    month = mp < 10 ? mp + 3 : mp - 9;
    year = (int)(yoe + era * 400) + (month <= 2);
}

////////////////////////////////////////////////////////////////////////////////

static FILE *openFile(const std::string &path, const char *mode) {
#ifdef _WIN32
    std::wstring wideMode(mode, mode + strlen(mode));
    return _wfopen(std::filesystem::u8path(path).c_str(), wideMode.c_str());
#else
    return fopen(path.c_str(), mode);
#endif
}

static uint32_t getChunkCrc(ChunkHeader header, const void *payload) {
    struct {
        ChunkHeader header;
        uint64_t payloadCrc;
    } data;
    header.crc = 0;
    data.header = header;
    data.payloadCrc = header.length > 0 ? crc32((const uint8_t *)payload, header.length) : 0;
    return crc32((const uint8_t *)&data, sizeof(data));
}

static void putText(std::string &payload, const std::string &text) {
    payload.append(text.c_str(), text.size() + 1);
}

// the next text of the payload (each ends with a zero)
static std::string getText(const uint8_t *&p, const uint8_t *end) {
    const uint8_t *textEnd = std::find(p, end, 0);
    std::string text((const char *)p, textEnd - p);
    p = textEnd < end ? textEnd + 1 : end;
    return text;
}

struct FieldHeader {
    uint16_t unit;
    uint8_t bits;
    uint8_t channel;
};

////////////////////////////////////////////////////////////////////////////////

bool ChunkPayload::read(void *data, uint32_t offset, uint32_t size) {
    if (m_damaged || offset > m_header.length || size > m_header.length - offset) {
        return false;
    }
    if (offset != m_position && fseek(m_fp, (long)offset - (long)m_position, SEEK_CUR) != 0) {
        m_damaged = true;
        return false;
    }
    m_position = offset + size;
    m_damaged = fread(data, 1, size, m_fp) != size;
    return !m_damaged;
}

bool ChunkPayload::readAll(std::vector<uint8_t> &data) {
    data.resize(m_header.length);
    if (!read(data.data(), 0, m_header.length) || getChunkCrc(m_header, data.data()) != m_header.crc) {
        m_damaged = true;
    }
    return !m_damaged;
}

static bool readFile(const std::string &path, FileKind kind, const ChunkReader &reader, bool check, uint64_t &size) {
    FILE *fp = openFile(path, "rb");
    if (!fp) {
        return false;
    }

    FileHeader fileHeader;
    if (fread(&fileHeader, 1, sizeof(fileHeader), fp) != sizeof(fileHeader) || fileHeader.magic != FILE_MAGIC ||
        fileHeader.version != FILE_VERSION || fileHeader.kind != kind) {
        fclose(fp);
        return false;
    }

    // to find a skipped chunk that is not complete
    long start = ftell(fp);
    fseek(fp, 0, SEEK_END);
    long fileSize = ftell(fp);
    fseek(fp, start, SEEK_SET);

    size = sizeof(fileHeader);
    std::vector<FieldInfo> fields;
    std::vector<uint8_t> data;
    ChunkHeader header;
    while (fread(&header, 1, sizeof(header), fp) == sizeof(header)) {
        if (header.magic != CHUNK_MAGIC || header.length > MAX_CHUNK_LENGTH ||
            size + sizeof(header) + header.length > (uint64_t)fileSize) {
            break;
        }

        ChunkPayload payload(fp, header);
        bool isData = header.type != CHUNK_SOURCE && header.type != CHUNK_FIELD;
        if ((check || !isData) && !payload.readAll(data)) {
            break;
        }

        if (header.type == CHUNK_SOURCE) {
            const uint8_t *p = data.data();
            const uint8_t *end = p + header.length;
            SourceInfo source;
            source.moduleName = getText(p, end);
            source.serialNumber = getText(p, end);
            if (reader.onSource) {
                reader.onSource(source);
            }
        } else if (header.type == CHUNK_FIELD) {
            FieldHeader fieldHeader;
            if (header.field != fields.size() || header.length < sizeof(fieldHeader)) {
                break;
            }
            const uint8_t *p = data.data();
            const uint8_t *end = p + header.length;
            memcpy(&fieldHeader, p, sizeof(fieldHeader));
            p += sizeof(fieldHeader);
            FieldInfo field;
            field.unit = fieldHeader.unit;
            field.bits = fieldHeader.bits;
            field.channel = fieldHeader.channel;
            field.name = getText(p, end);
            field.label = getText(p, end);
            field.color = getText(p, end);
            fields.push_back(field);
            if (reader.onField) {
                reader.onField(field);
            }
        } else {
            if (header.field >= fields.size()) {
                break;
            }
            if (reader.onChunk) {
                reader.onChunk(fields[header.field], header.type, header.time, payload);
                if (payload.isDamaged()) {
                    break;
                }
            }
        }

        size += sizeof(header) + header.length;
        if (fseek(fp, (long)size, SEEK_SET) != 0) {
            break;
        }
    }

    fclose(fp);
    return true;
}

bool readChunkFile(const std::string &path, FileKind kind, const ChunkReader &reader) {
    uint64_t size;
    return readFile(path, kind, reader, false, size);
}

bool checkChunkFile(const std::string &path, FileKind kind, uint64_t &validSize, std::vector<FieldInfo> *fields) {
    ChunkReader reader;
    if (fields) {
        reader.onField = [fields](const FieldInfo &field) { fields->push_back(field); };
    }
    return readFile(path, kind, reader, true, validSize);
}

////////////////////////////////////////////////////////////////////////////////

ChunkWriter::~ChunkWriter() {
    close();
}

bool ChunkWriter::open(const std::string &path, FileKind kind, int64_t start, uint32_t period, const SourceInfo &source) {
    close();
    m_fields.clear();

    std::error_code ec;
    std::filesystem::path fsPath = std::filesystem::u8path(path);
    std::filesystem::create_directories(fsPath.parent_path(), ec);

    uint64_t size = std::filesystem::file_size(fsPath, ec);
    // a file cut in its header has nothing in it
    if (!ec && size >= sizeof(FileHeader)) {
        if (!checkChunkFile(path, kind, m_size, &m_fields)) {
            return false;
        }
        if (m_size < size) {
            std::filesystem::resize_file(fsPath, m_size, ec);
            if (ec) {
                return false;
            }
        }
        m_fp = openFile(path, "ab");
        return m_fp != nullptr;
    }

    m_fp = openFile(path, "wb");
    if (!m_fp) {
        return false;
    }

    FileHeader fileHeader = {};
    fileHeader.magic = FILE_MAGIC;
    fileHeader.version = FILE_VERSION;
    fileHeader.kind = (uint16_t)kind;
    fileHeader.period = period;
    fileHeader.start = start;
    m_size = sizeof(fileHeader);
    std::string payload;
    putText(payload, source.moduleName);
    putText(payload, source.serialNumber);
    if (fwrite(&fileHeader, 1, sizeof(fileHeader), m_fp) != sizeof(fileHeader) ||
        !writeChunk(CHUNK_SOURCE, 0, 0, payload.data(), (uint32_t)payload.size())) {
        close();
        return false;
    }
    return true;
}

bool ChunkWriter::writeChunk(uint16_t type, uint16_t field, int64_t time, const void *payload, uint32_t length) {
    ChunkHeader header;
    header.magic = CHUNK_MAGIC;
    header.type = type;
    header.field = field;
    header.length = length;
    header.crc = 0;
    header.time = time;
    header.crc = getChunkCrc(header, payload);
    m_size += sizeof(header) + length;
    return fwrite(&header, 1, sizeof(header), m_fp) == sizeof(header) && fwrite(payload, 1, length, m_fp) == length;
}

bool ChunkWriter::write(const FieldInfo &field, uint16_t type, int64_t time, const void *payload, uint32_t length) {
    if (!m_fp) {
        return false;
    }

    size_t index = 0;
    while (index < m_fields.size() && !m_fields[index].isSame(field)) {
        index++;
    }
    if (index == m_fields.size()) {
        FieldHeader fieldHeader = { field.unit, field.bits, field.channel };
        std::string description((const char *)&fieldHeader, sizeof(fieldHeader));
        putText(description, field.name);
        putText(description, field.label);
        putText(description, field.color);
        if (!writeChunk(CHUNK_FIELD, (uint16_t)index, 0, description.data(), (uint32_t)description.size())) {
            return false;
        }
        m_fields.push_back(field);
    }

    return writeChunk(type, (uint16_t)index, time, payload, length);
}

bool ChunkWriter::flush() {
    return m_fp && fflush(m_fp) == 0;
}

bool ChunkWriter::sync() {
    if (!flush()) {
        return false;
    }
#ifdef _WIN32
    return _commit(_fileno(m_fp)) == 0;
#else
    return fsync(fileno(m_fp)) == 0;
#endif
}

void ChunkWriter::close() {
    if (m_fp) {
        fclose(m_fp);
        m_fp = nullptr;
    }
}

} // namespace history
} // namespace eez
