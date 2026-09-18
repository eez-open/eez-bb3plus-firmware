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

#include <bb3/storage/file.h>

// Buffered reading and writing of a File, and the parsing helpers of the text
// files (profiles, lists, events).

namespace eez {
namespace storage {

class BufferedFileRead {
public:
    BufferedFileRead(File &file, size_t bufferSize = BUFFER_SIZE);

    int peek();
    int read();
    int read(void *buf, uint32_t nbyte);
    bool available();

    size_t size();
    size_t tell();

private:
    File &file;
    static const size_t BUFFER_SIZE = 512;
    uint8_t buffer[BUFFER_SIZE];
    uint32_t bufferSize;
    size_t position;
    size_t end;

    void readNextChunk();
};

class BufferedFileWrite {
public:
    BufferedFileWrite(File &file);

    bool write(const uint8_t *buf, size_t size);

    bool print(float value, int numDecimalDigits);
    bool print(char value);

    bool flush();

private:
    File &file;
    static const size_t BUFFER_SIZE = 512;
    uint8_t buffer[BUFFER_SIZE];
    size_t position;
};

void matchZeroOrMoreSpaces(BufferedFileRead &file);
bool match(BufferedFileRead &file, char c);
bool match(BufferedFileRead &file, const char *str);
bool matchUntil(BufferedFileRead &file, char c, char *result, int count = -1);
void skipUntil(BufferedFileRead &file, const char *str);
void skipUntilEOL(BufferedFileRead &file);
bool matchQuotedString(BufferedFileRead &file, char *str, unsigned int strLength);
bool match(BufferedFileRead &file, int &result);
bool match(BufferedFileRead &file, unsigned int &result);
bool match(BufferedFileRead &file, int64_t &result);
bool match(BufferedFileRead &file, uint64_t &result);
bool match(BufferedFileRead &file, float &result);
bool match(BufferedFileRead &file, double &result);

} // namespace storage
} // namespace eez
