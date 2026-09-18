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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <eez/core/util.h>

#include <bb3/storage/buffered_file.h>

namespace eez {
namespace storage {

BufferedFileRead::BufferedFileRead(File &file_, size_t bufferSize_)
    : file(file_)
    , bufferSize((uint32_t)bufferSize_)
    , position(bufferSize_)
    , end(bufferSize_)
{
}

void BufferedFileRead::readNextChunk() {
    if (position == end && end == bufferSize) {
        position = 0;
        end = file.read(buffer, bufferSize);
    }
}

int BufferedFileRead::peek() {
    readNextChunk();
    return position < end ? buffer[position] : -1;
}

int BufferedFileRead::read() {
    readNextChunk();
    int ch = peek();
    if (ch != -1) {
        position++;
    }
    return ch;
}

int BufferedFileRead::read(void *buf, uint32_t nbyte) {
    uint8_t *pBegin = (uint8_t *)buf;
    uint8_t *pEnd = pBegin + nbyte;
    uint8_t *p;
    for (p = pBegin; p < pEnd; p++) {
        if (!available()) {
            break;
        }
        *p = (uint8_t)read();
    }
    return p - pBegin;
}

bool BufferedFileRead::available() {
    return peek() != -1;
}

size_t BufferedFileRead::size() {
    return file.size();
}

size_t BufferedFileRead::tell() {
    return file.tell();
}

////////////////////////////////////////////////////////////////////////////////

BufferedFileWrite::BufferedFileWrite(File &file_)
    : file(file_)
    , position(0)
{
}

bool BufferedFileWrite::write(const uint8_t *buf, size_t size) {
    size_t written = 0;

    while (position + size >= BUFFER_SIZE) {
        size_t partialSize = BUFFER_SIZE - position;
        memcpy(buffer + position, buf, partialSize);
        position += partialSize;
        written += partialSize;
        if (!flush()) {
            return false;
        }
        buf += partialSize;
        size -= partialSize;
    }

    if (size > 0) {
        memcpy(buffer + position, buf, size);
        position += size;
        written += size;
    }

    return true;
}

bool BufferedFileWrite::print(float value, int numDecimalDigits) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.*f", numDecimalDigits, value);
    int len = (int)strlen(buf);
    return write((const uint8_t *)buf, len);
}

bool BufferedFileWrite::print(char value) {
    return write((const uint8_t *)&value, 1);
}

bool BufferedFileWrite::flush() {
    if (position == 0) {
        return true;
    }
    if (file.write(buffer, position) == position) {
        position = 0;
        return true;
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////

#ifndef isSpace
bool isSpace(int c) {
    return c == '\r' || c == '\n' || c == '\t' || c == ' ';
}
#endif

void matchZeroOrMoreSpaces(BufferedFileRead &file) {
    while (true) {
        int c = file.peek();
        if (!isSpace(c)) {
            return;
        }
        file.read();
    }
}

bool match(BufferedFileRead &file, char ch) {
    matchZeroOrMoreSpaces(file);
    if (file.peek() == ch) {
        file.read();
        return true;
    }
    return false;
}

bool match(BufferedFileRead &file, const char *str) {
    matchZeroOrMoreSpaces(file);

    for (; *str; str++) {
        if (file.peek() != *str) {
            return false;
        }
        file.read();
    }

    return true;
}

bool matchUntil(BufferedFileRead &file, char ch, char *result, int count) {
    char *end = count == -1 ? (char *)UINTPTR_MAX : result + count;

    while (true) {
        int next = file.peek();
        if (next == -1) {
            return false;
        }

        file.read();

        if (next == ch) {
            *result = 0;
            return true;
        }

        if (result < end) {
            *result++ = (char)next;
        }
    }

    return true;
}

void skipUntil(BufferedFileRead &file, const char *str) {
    while (true) {
        int next = file.peek();
        if (next == -1) {
            return;
        }
        file.read();
        if (next == *str) {
            bool match = true;
            for (const char *p = str + 1; *p; p++) {
                if (file.peek() != *p) {
                    match = false;
                    break;
                }
                file.read();
            }
            if (match) {
                return;
            }
        }
    }
}

void skipUntilEOL(BufferedFileRead &file) {
    while (true) {
        int next = file.peek();
        if (next == -1 || next == '\r' || next == '\n') {
            return;
        }
        file.read();
    }
}

bool matchQuotedString(BufferedFileRead &file, char *str, unsigned int strLength) {
    if (!match(file, '"')) {
        return false;
    }

    bool escape = false;

    while (true) {
        int next = file.peek();
        if (next == -1) {
            return false;
        }

        file.read();

        if (escape) {
            escape = false;
        } else {
            if (next == '"') {
                *str = 0;
                return true;
            } else if (next == '\\') {
                next = file.peek();
                if (next == -1) {
                    return false;
                }
                *str = next;
                escape = true;
                continue;
            }
        }

        if (strLength-- == 0) {
            return false;
        }

        *str++ = (char)next;
    }
}

bool match(BufferedFileRead &file, int &result) {
    matchZeroOrMoreSpaces(file);

    int c = file.peek();
    if (c == -1) {
        return false;
    }

	bool isNegative;
	if (c == '-') {
		file.read();
		isNegative = true;
		c = file.peek();
	} else {
		isNegative = false;
	}

    bool isNumber = false;
    int value = 0;

    while (true) {
        if (c >= '0' && c <= '9') {
            value = value * 10 + (c - '0');
            isNumber = true;
        } else {
            if (isNumber) {
                result = isNegative ? -value : value;
            }
            return isNumber;
        }
        file.read();
        c = file.peek();
    }
}

bool match(BufferedFileRead &file, unsigned int &result) {
	matchZeroOrMoreSpaces(file);

	int c = file.peek();
	if (c == -1) {
		return false;
	}

	bool isNumber = false;
	unsigned int value = 0;

	while (true) {
		if (c >= '0' && c <= '9') {
			value = value * 10 + (c - '0');
			isNumber = true;
		} else {
			if (isNumber) {
				result = value;
			}
			return isNumber;
		}
		file.read();
		c = file.peek();
	}
}

bool match(BufferedFileRead &file, int64_t &result) {
    matchZeroOrMoreSpaces(file);

    int c = file.peek();
    if (c == -1) {
        return false;
    }

    bool isNegative;
    if (c == '-') {
        file.read();
        isNegative = true;
        c = file.peek();
    } else {
        isNegative = false;
    }

    bool isNumber = false;
    uint64_t value = 0;

    while (true) {
        if (c >= '0' && c <= '9') {
            value = value * 10 + (c - '0');
            isNumber = true;
        } else {
            if (isNumber) {
                result = isNegative ? -(int64_t)value : (int64_t)value;
            }
            return isNumber;
        }
        file.read();
        c = file.peek();
    }
}

bool match(BufferedFileRead &file, uint64_t &result) {
    matchZeroOrMoreSpaces(file);

    int c = file.peek();
    if (c == -1) {
        return false;
    }

    bool isNumber = false;
    uint64_t value = 0;

    while (true) {
        if (c >= '0' && c <= '9') {
            value = value * 10 + (c - '0');
            isNumber = true;
        } else {
            if (isNumber) {
                result = value;
            }
            return isNumber;
        }
        file.read();
        c = file.peek();
    }
}

bool match(BufferedFileRead &file, double &result) {
    matchZeroOrMoreSpaces(file);

    char str[64];
    size_t i = 0;

    while (true) {
        int c = file.peek();

        if (c == ',' || isSpace(c) || c == -1) {
            if (i == 0) {
                return false;
            }

            str[i] = 0;

            char *endptr;
            double value = strtod(str, &endptr);
            if (endptr != str + i) {
                return false;
            }

            if (value != value) {
                return false;
            }

            result = value;
            return true;
        }

        if (i == sizeof(str) - 1) {
            return false;
        }

        str[i++] = c;
        file.read();
    }
}

bool match(BufferedFileRead &file, float &result) {
    matchZeroOrMoreSpaces(file);

    char str[64];
    size_t i = 0;

    while (true) {
        int c = file.peek();

        if (c == ',' || isSpace(c) || c == -1) {
            if (i == 0) {
                return false;
            }

            str[i] = 0;

            char *endptr;
            float value = strtof(str, &endptr);
            if (endptr != str + i) {
                return false;
            }

            if (isNaN(value)) {
                return false;
            }

            result = value;
            return true;
        }

        if (i == sizeof(str) - 1) {
            return false;
        }

        str[i++] = c;
        file.read();
    }
}

} // namespace storage
} // namespace eez
