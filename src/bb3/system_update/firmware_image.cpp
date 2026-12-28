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

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

#include <eez/core/util.h>

#include <bb3-protocol.h>

#include <bb3/storage/file.h>

#include <bb3/system_update/firmware_image.h>

namespace eez {
namespace system_update {

// the largest firmware file, 4 MB
static const uint32_t MAX_IMAGE_SIZE = 4 * 1024 * 1024;

static std::string format(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

static std::string format(const char *fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    return text;
}

static bool readFile(const char *filePath, std::vector<uint8_t> &content, std::string &error) {
    storage::File file;
    if (!file.open(filePath, storage::File::MODE_READ)) {
        error = "Cannot open the file";
        return false;
    }

    size_t size = file.size();
    // a .hex file is about 2.8 times the size of the image
    if (size == 0 || size > 3 * MAX_IMAGE_SIZE) {
        error = format("Invalid file size (%u bytes)", (unsigned)size);
        return false;
    }

    content.resize(size);
    if (file.read(content.data(), size) != size) {
        error = "Cannot read the file";
        return false;
    }

    return true;
}

// The flash is programmed in multiples of 16 bytes (quad word on STM32H5).
static bool allocateImage(FirmwareImage &image, uint32_t start, uint32_t end, std::string &error) {
    image.start = start;
    image.length = end - start;
    image.base = start & ~15U;
    uint32_t size = ((end - image.base) + 15U) & ~15U;
    if (size == 0 || size > MAX_IMAGE_SIZE) {
        error = format("Invalid firmware size (%u bytes)", (unsigned)size);
        return false;
    }
    image.data.assign(size, 0xFF);
    return true;
}

static bool loadBin(const std::vector<uint8_t> &content, uint32_t address, FirmwareImage &image, std::string &error) {
    if (content.size() > MAX_IMAGE_SIZE || (address & 15U) != 0) {
        error = format("Invalid firmware file (%u bytes at 0x%08X)", (unsigned)content.size(), (unsigned)address);
        return false;
    }
    if (!allocateImage(image, address, address + (uint32_t)content.size(), error)) {
        return false;
    }
    memcpy(image.data.data(), content.data(), content.size());
    return true;
}

static int hexDigit(uint8_t c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// Parses Intel HEX. In the first pass (fill is false) it finds the address
// range, in the second pass it fills the image.
static bool parseHex(const std::vector<uint8_t> &text, FirmwareImage &image, bool fill, uint32_t &start, uint32_t &end, std::string &error) {
    uint32_t upperAddress = 0;
    unsigned lineNumber = 0;
    size_t p = 0;
    size_t n = text.size();

    start = UINT32_MAX;
    end = 0;

    while (p < n) {
        ++lineNumber;
        while (p < n && (text[p] == ' ' || text[p] == '\t' || text[p] == '\r')) {
            ++p;
        }
        if (p < n && text[p] == '\n') {
            ++p;
            continue;
        }
        if (p == n) {
            break;
        }
        if (text[p] != ':') {
            error = format("Line %u: the record doesn't start with ':'", lineNumber);
            return false;
        }
        ++p;

        uint8_t record[5 + 255];
        size_t length = 0;
        while (p < n && hexDigit(text[p]) >= 0) {
            if (p + 1 >= n || hexDigit(text[p + 1]) < 0 || length == sizeof(record)) {
                error = format("Line %u: invalid record", lineNumber);
                return false;
            }
            record[length++] = (uint8_t)((hexDigit(text[p]) << 4) | hexDigit(text[p + 1]));
            p += 2;
        }
        while (p < n && (text[p] == ' ' || text[p] == '\t' || text[p] == '\r')) {
            ++p;
        }
        if (p < n && text[p] != '\n') {
            error = format("Line %u: invalid character in the record", lineNumber);
            return false;
        }

        if (length < 5 || length != (size_t)record[0] + 5) {
            error = format("Line %u: invalid record length", lineNumber);
            return false;
        }
        uint8_t sum = 0;
        for (size_t i = 0; i < length; ++i) {
            sum = (uint8_t)(sum + record[i]);
        }
        if (sum != 0) {
            error = format("Line %u: checksum error", lineNumber);
            return false;
        }

        uint8_t count = record[0];
        uint16_t offset = (uint16_t)((record[1] << 8) | record[2]);
        uint8_t type = record[3];
        const uint8_t *data = record + 4;

        if (type == 0x00) {
            uint32_t address = upperAddress + offset;
            if (count != 0) {
                if (fill) {
                    memcpy(image.data.data() + (address - image.base), data, count);
                } else {
                    if (address < start) {
                        start = address;
                    }
                    if (address + count > end) {
                        end = address + count;
                    }
                }
            }
        } else if (type == 0x01) {
            return true;
        } else if (type == 0x02 && count == 2) {
            upperAddress = (uint32_t)((data[0] << 8) | data[1]) << 4;
        } else if (type == 0x04 && count == 2) {
            upperAddress = (uint32_t)((data[0] << 8) | data[1]) << 16;
        } else if (type == 0x03 || type == 0x05) {
            // the start address, not needed
        } else {
            error = format("Line %u: unsupported record type %02X", lineNumber, type);
            return false;
        }
    }

    error = "Missing end of file record";
    return false;
}

static bool loadHex(const std::vector<uint8_t> &text, FirmwareImage &image, std::string &error) {
    uint32_t start, end;
    if (!parseHex(text, image, false, start, end, error)) {
        return false;
    }
    if (start >= end) {
        error = "No data in the file";
        return false;
    }
    if (!allocateImage(image, start, end, error)) {
        return false;
    }
    return parseHex(text, image, true, start, end, error);
}

static std::string getInfoString(const char *text, size_t size) {
    size_t length = 0;
    while (length < size && text[length] >= 0x20 && text[length] < 0x7F) {
        length++;
    }
    return std::string(text, length);
}

bool decodeFirmwareInfo(const uint8_t *data, size_t size, FirmwareInfo &info) {
    static const uint8_t MAGIC[BB3_FIRMWARE_INFO_MAGIC_SIZE] = BB3_FIRMWARE_INFO_MAGIC;

    if (size < BB3_FIRMWARE_INFO_MIN_SIZE || memcmp(data, MAGIC, sizeof(MAGIC)) != 0) {
        return false;
    }
    // the members this description doesn't have are 0
    bb3_firmware_info_t raw = {};
    memcpy(&raw, data, BB3_FIRMWARE_INFO_MIN_SIZE);
    if (raw.size > BB3_FIRMWARE_INFO_MIN_SIZE) {
        memcpy(&raw, data, std::min({ size, (size_t)raw.size, sizeof(raw) }));
    }
    if (raw.size < BB3_FIRMWARE_INFO_MIN_SIZE || (raw.target != BB3_FIRMWARE_TARGET_MODULE && raw.target != BB3_FIRMWARE_TARGET_SYSMCU)) {
        return false;
    }

    info.target = raw.target;
    info.moduleType = raw.module_type;
    info.moduleRevision = raw.module_revision;
    info.firmwareVersion = raw.firmware_version;
    info.metadataVersion = raw.metadata_version;
    info.name = getInfoString(raw.name, sizeof(raw.name));
    info.brand = getInfoString(raw.brand, sizeof(raw.brand));
    info.build = getInfoString(raw.build, sizeof(raw.build));
    info.mcu = raw.mcu;
    return true;
}

std::string getVersionText(uint16_t firmwareVersion) {
    return format("%u.%u", (unsigned)(firmwareVersion >> 8), (unsigned)(firmwareVersion & 0xFF));
}

std::string getRevisionText(uint16_t moduleRevision) {
    return format("R%uB%u", (unsigned)(moduleRevision >> 8), (unsigned)(moduleRevision & 0xFF));
}

bool findFirmwareInfo(const FirmwareImage &image, FirmwareInfo &info) {
    // aligned as the structure
    for (size_t pos = 0; pos + BB3_FIRMWARE_INFO_MIN_SIZE <= image.data.size(); pos += 2) {
        if (decodeFirmwareInfo(image.data.data() + pos, image.data.size() - pos, info)) {
            return true;
        }
    }
    return false;
}

std::string FirmwareInfo::getDescription() const {
    return name + " " + getVersionText(firmwareVersion) + " (" + build + ")";
}

bool isFirmwareFile(const char *fileName) {
    return endsWithNoCase(fileName, ".hex") || endsWithNoCase(fileName, ".bin");
}

// a file of the operating system
static bool readHostFile(const char *filePath, std::vector<uint8_t> &content, std::string &error) {
    std::ifstream file(std::filesystem::u8path(filePath), std::ios::binary | std::ios::ate);
    if (!file) {
        error = "Cannot open the file";
        return false;
    }

    std::streamoff size = file.tellg();
    if (size <= 0 || size > (std::streamoff)(3 * MAX_IMAGE_SIZE)) {
        error = "Invalid file size";
        return false;
    }

    content.resize((size_t)size);
    file.seekg(0);
    if (!file.read((char *)content.data(), size)) {
        error = "Cannot read the file";
        return false;
    }

    return true;
}

bool loadFirmwareImage(const char *filePath, uint32_t binAddress, FirmwareImage &image, std::string &error, bool isHostPath) {
    image = FirmwareImage();

    bool isHex = endsWithNoCase(filePath, ".hex");
    if (!isHex && !endsWithNoCase(filePath, ".bin")) {
        error = "Unknown firmware file type (expected .hex or .bin)";
        return false;
    }

    std::vector<uint8_t> content;
    if (!(isHostPath ? readHostFile(filePath, content, error) : readFile(filePath, content, error))) {
        return false;
    }

    return isHex ? loadHex(content, image, error) : loadBin(content, binAddress, image, error);
}

} // namespace system_update
} // namespace eez
