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

// The helpers that write the module SCPI requests and read the responses (see
// "Request", "Response" and "Values" in docs/module_protocol.md), shared by
// the SCPI dispatcher (bb3/scpi/dispatch.cpp) and the SCPI client
// (module-scpi-client.cpp).

#include <ctype.h>
#include <stdint.h>
#include <string.h>

#include <vector>

#include <bb3-protocol.h>

namespace eez {
namespace modules {

// appends the values to a request
struct ScpiWireWriter {
    std::vector<uint8_t> &data;

    void bytes(const void *value, size_t length) {
        const uint8_t *p = (const uint8_t *)value;
        data.insert(data.end(), p, p + length);
    }
    void u8(uint8_t value) { data.push_back(value); }
    void u16(uint16_t value) { bytes(&value, sizeof(value)); }
    void u32(uint32_t value) { bytes(&value, sizeof(value)); }
    void i32(int32_t value) { bytes(&value, sizeof(value)); }
    void f64(double value) { bytes(&value, sizeof(value)); }
};

// reads the values of a response, false at the end of the data
struct ScpiWireReader {
    const uint8_t *p;
    const uint8_t *end;

    bool bytes(void *value, size_t length) {
        if ((size_t)(end - p) < length) {
            return false;
        }
        memcpy(value, p, length);
        p += length;
        return true;
    }

    // data points to the next length bytes, which are skipped
    bool skip(size_t length, const uint8_t *&data) {
        if ((size_t)(end - p) < length) {
            return false;
        }
        data = p;
        p += length;
        return true;
    }
};

// the number of the numeric suffixes (#) in the command pattern, at most
// BB3_SCPI_MAX_SUFFIXES
inline int getNumSuffixes(const char *pattern) {
    int n = 0;
    for (; *pattern; pattern++) {
        if (*pattern == '#') {
            n++;
        }
    }
    return n > BB3_SCPI_MAX_SUFFIXES ? BB3_SCPI_MAX_SUFFIXES : n;
}

// SCPI short/long form match, e.g. "MINimum" matches MIN and MINIMUM
inline bool matchMnemonic(const char *pattern, const char *str, size_t len) {
    size_t patternLen = strlen(pattern);
    size_t shortLen = 0;
    while (shortLen < patternLen && !islower((unsigned char)pattern[shortLen])) {
        shortLen++;
    }
    if (len != shortLen && len != patternLen) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (toupper((unsigned char)pattern[i]) != toupper((unsigned char)str[i])) {
            return false;
        }
    }
    return true;
}

// wireTypeMask: the wire types a parameter or a response item can have
inline bool hasWireType(uint16_t wireTypeMask, bb3_scpi_wire_type_t wireType) {
    return (wireTypeMask & (1 << wireType)) != 0;
}

} // namespace modules
} // namespace eez
