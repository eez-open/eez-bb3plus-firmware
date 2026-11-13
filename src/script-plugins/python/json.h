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

// The JSON of the messages between the plugin and the Python helper: an
// object with named fields. The reader keeps the strings, numbers, booleans
// and nulls of the top level, and the strings of an array of the top level;
// objects and the rest are read but not kept.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <string>
#include <vector>

namespace script_python {

struct JsonValue {
    enum Type { NUL, BOOLEAN, NUMBER, STRING, ARRAY, OTHER };

    Type type = NUL;
    bool boolean = false;
    double number = 0;
    std::string string;
    // ARRAY: its strings
    std::vector<std::string> strings;
};

typedef std::map<std::string, JsonValue> JsonObject;

// false if the text isn't one JSON object
bool parseJsonObject(const char *text, size_t length, JsonObject &object);

// the string field, empty if missing or not a string
std::string getString(const JsonObject &object, const char *name);

// the number field, defaultValue if missing or not a number
double getNumber(const JsonObject &object, const char *name, double defaultValue);

// Writes one JSON object, the fields in the order of the calls.
class JsonWriter {
public:
    JsonWriter();

    JsonWriter &field(const char *name, const char *value);
    JsonWriter &field(const char *name, const char *value, size_t length);
    JsonWriter &field(const char *name, const std::string &value);
    JsonWriter &field(const char *name, int64_t value);
    JsonWriter &field(const char *name, bool value);
    // a float: with a decimal point, null if not finite
    JsonWriter &field(const char *name, double value);
    JsonWriter &nullField(const char *name);

    // the object, closed
    const std::string &text();

private:
    std::string m_text;
    bool m_closed = false;

    void name(const char *name);
};

} // namespace script_python
