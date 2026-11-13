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

#include "json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace script_python {

////////////////////////////////////////////////////////////////////////////////
// Reader

namespace {

// arrays and objects inside arrays and objects, at most
const int MAX_DEPTH = 32;

class Parser {
public:
    Parser(const char *text, size_t length) : m_p(text), m_end(text + length) {}

    bool parseObject(JsonObject *object, int depth) {
        if (depth > MAX_DEPTH || !consume('{')) {
            return false;
        }
        skipSpace();
        if (consume('}')) {
            return true;
        }
        for (;;) {
            std::string name;
            skipSpace();
            if (!parseString(name)) {
                return false;
            }
            skipSpace();
            if (!consume(':')) {
                return false;
            }
            skipSpace();
            JsonValue value;
            if (!parseValue(value, depth)) {
                return false;
            }
            if (object) {
                (*object)[name] = value;
            }
            skipSpace();
            if (consume('}')) {
                return true;
            }
            if (!consume(',')) {
                return false;
            }
        }
    }

    bool atEnd() {
        skipSpace();
        return m_p == m_end;
    }

private:
    const char *m_p;
    const char *m_end;

    void skipSpace() {
        while (m_p < m_end && (*m_p == ' ' || *m_p == '\t' || *m_p == '\n' || *m_p == '\r')) {
            m_p++;
        }
    }

    bool consume(char c) {
        if (m_p < m_end && *m_p == c) {
            m_p++;
            return true;
        }
        return false;
    }

    bool consumeWord(const char *word) {
        size_t n = strlen(word);
        if ((size_t)(m_end - m_p) >= n && memcmp(m_p, word, n) == 0) {
            m_p += n;
            return true;
        }
        return false;
    }

    bool parseValue(JsonValue &value, int depth) {
        if (m_p == m_end) {
            return false;
        }
        char c = *m_p;
        if (c == '"') {
            value.type = JsonValue::STRING;
            return parseString(value.string);
        }
        if (c == '{') {
            value.type = JsonValue::OTHER;
            return parseObject(nullptr, depth + 1);
        }
        if (c == '[') {
            value.type = JsonValue::ARRAY;
            return parseArray(depth + 1, &value.strings);
        }
        if (consumeWord("true")) {
            value.type = JsonValue::BOOLEAN;
            value.boolean = true;
            return true;
        }
        if (consumeWord("false")) {
            value.type = JsonValue::BOOLEAN;
            value.boolean = false;
            return true;
        }
        if (consumeWord("null")) {
            value.type = JsonValue::NUL;
            return true;
        }
        return parseNumber(value);
    }

    bool parseArray(int depth, std::vector<std::string> *strings) {
        if (depth > MAX_DEPTH || !consume('[')) {
            return false;
        }
        skipSpace();
        if (consume(']')) {
            return true;
        }
        for (;;) {
            skipSpace();
            JsonValue value;
            if (!parseValue(value, depth)) {
                return false;
            }
            if (strings && value.type == JsonValue::STRING) {
                strings->push_back(value.string);
            }
            skipSpace();
            if (consume(']')) {
                return true;
            }
            if (!consume(',')) {
                return false;
            }
        }
    }

    bool parseNumber(JsonValue &value) {
        const char *start = m_p;
        while (m_p < m_end && (strchr("+-.eE", *m_p) || (*m_p >= '0' && *m_p <= '9'))) {
            m_p++;
        }
        if (m_p == start) {
            return false;
        }
        std::string text(start, m_p);
        char *end;
        value.number = strtod(text.c_str(), &end);
        value.type = JsonValue::NUMBER;
        return *end == 0;
    }

    bool parseHex4(uint32_t &code) {
        if (m_end - m_p < 4) {
            return false;
        }
        code = 0;
        for (int i = 0; i < 4; i++) {
            char c = *m_p++;
            code <<= 4;
            if (c >= '0' && c <= '9') {
                code |= c - '0';
            } else if (c >= 'a' && c <= 'f') {
                code |= c - 'a' + 10;
            } else if (c >= 'A' && c <= 'F') {
                code |= c - 'A' + 10;
            } else {
                return false;
            }
        }
        return true;
    }

    static void appendUtf8(std::string &out, uint32_t code) {
        if (code < 0x80) {
            out += (char)code;
        } else if (code < 0x800) {
            out += (char)(0xC0 | (code >> 6));
            out += (char)(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += (char)(0xE0 | (code >> 12));
            out += (char)(0x80 | ((code >> 6) & 0x3F));
            out += (char)(0x80 | (code & 0x3F));
        } else {
            out += (char)(0xF0 | (code >> 18));
            out += (char)(0x80 | ((code >> 12) & 0x3F));
            out += (char)(0x80 | ((code >> 6) & 0x3F));
            out += (char)(0x80 | (code & 0x3F));
        }
    }

    bool parseString(std::string &out) {
        if (!consume('"')) {
            return false;
        }
        while (m_p < m_end) {
            char c = *m_p++;
            if (c == '"') {
                return true;
            }
            if ((unsigned char)c < 0x20) {
                return false;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (m_p == m_end) {
                return false;
            }
            c = *m_p++;
            switch (c) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t code;
                if (!parseHex4(code)) {
                    return false;
                }
                if (code >= 0xD800 && code <= 0xDBFF) {
                    // a surrogate pair; a lone surrogate (Python writes
                    // the undecodable bytes of a file name as one) is
                    // U+FFFD
                    const char *afterHigh = m_p;
                    uint32_t low;
                    if (consume('\\') && consume('u') && parseHex4(low) && low >= 0xDC00 && low <= 0xDFFF) {
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    } else {
                        m_p = afterHigh;
                        code = 0xFFFD;
                    }
                } else if (code >= 0xDC00 && code <= 0xDFFF) {
                    code = 0xFFFD;
                }
                appendUtf8(out, code);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }
};

} // namespace

bool parseJsonObject(const char *text, size_t length, JsonObject &object) {
    Parser parser(text, length);
    return parser.parseObject(&object, 0) && parser.atEnd();
}

std::string getString(const JsonObject &object, const char *name) {
    auto it = object.find(name);
    return it != object.end() && it->second.type == JsonValue::STRING ? it->second.string : std::string();
}

double getNumber(const JsonObject &object, const char *name, double defaultValue) {
    auto it = object.find(name);
    return it != object.end() && it->second.type == JsonValue::NUMBER ? it->second.number : defaultValue;
}

////////////////////////////////////////////////////////////////////////////////
// Writer

namespace {

// the length of the valid UTF-8 sequence at p, 0 if it isn't one
size_t utf8SequenceLength(const unsigned char *p, const unsigned char *end) {
    size_t n;
    unsigned char min = 0x80, max = 0xBF;
    if (p[0] >= 0xC2 && p[0] <= 0xDF) {
        n = 2;
    } else if (p[0] >= 0xE0 && p[0] <= 0xEF) {
        n = 3;
        if (p[0] == 0xE0) {
            min = 0xA0;
        } else if (p[0] == 0xED) {
            max = 0x9F;
        }
    } else if (p[0] >= 0xF0 && p[0] <= 0xF4) {
        n = 4;
        if (p[0] == 0xF0) {
            min = 0x90;
        } else if (p[0] == 0xF4) {
            max = 0x8F;
        }
    } else {
        return 0;
    }
    if ((size_t)(end - p) < n || p[1] < min || p[1] > max) {
        return 0;
    }
    for (size_t i = 2; i < n; i++) {
        if (p[i] < 0x80 || p[i] > 0xBF) {
            return 0;
        }
    }
    return n;
}

// a JSON string; a byte that isn't valid UTF-8 (binary data in a SCPI
// response) becomes U+FFFD
void appendString(std::string &out, const char *value, size_t length) {
    out += '"';
    const unsigned char *p = (const unsigned char *)value;
    const unsigned char *end = p + length;
    while (p < end) {
        unsigned char c = *p;
        if (c == '"') {
            out += "\\\"";
            p++;
        } else if (c == '\\') {
            out += "\\\\";
            p++;
        } else if (c == '\n') {
            out += "\\n";
            p++;
        } else if (c == '\r') {
            out += "\\r";
            p++;
        } else if (c == '\t') {
            out += "\\t";
            p++;
        } else if (c < 0x20 || c == 0x7F) {
            char escape[8];
            snprintf(escape, sizeof(escape), "\\u%04x", c);
            out += escape;
            p++;
        } else if (c < 0x80) {
            out += (char)c;
            p++;
        } else {
            size_t n = utf8SequenceLength(p, end);
            if (n == 0) {
                out += "\\ufffd";
                p++;
            } else {
                out.append((const char *)p, n);
                p += n;
            }
        }
    }
    out += '"';
}

} // namespace

JsonWriter::JsonWriter() : m_text("{") {}

void JsonWriter::name(const char *name) {
    if (m_text.size() > 1) {
        m_text += ',';
    }
    appendString(m_text, name, strlen(name));
    m_text += ':';
}

JsonWriter &JsonWriter::field(const char *name, const char *value) {
    return field(name, value, strlen(value));
}

JsonWriter &JsonWriter::field(const char *name, const char *value, size_t length) {
    this->name(name);
    appendString(m_text, value, length);
    return *this;
}

JsonWriter &JsonWriter::field(const char *name, const std::string &value) {
    return field(name, value.data(), value.size());
}

JsonWriter &JsonWriter::field(const char *name, int64_t value) {
    this->name(name);
    m_text += std::to_string(value);
    return *this;
}

JsonWriter &JsonWriter::field(const char *name, bool value) {
    this->name(name);
    m_text += value ? "true" : "false";
    return *this;
}

JsonWriter &JsonWriter::field(const char *name, double value) {
    this->name(name);
    if (!isfinite(value)) {
        m_text += "null";
        return *this;
    }
    char text[32];
    snprintf(text, sizeof(text), "%.17g", value);
    m_text += text;
    if (!strpbrk(text, ".eE")) {
        m_text += ".0";
    }
    return *this;
}

JsonWriter &JsonWriter::nullField(const char *name) {
    this->name(name);
    m_text += "null";
    return *this;
}

const std::string &JsonWriter::text() {
    if (!m_closed) {
        m_text += '}';
        m_closed = true;
    }
    return m_text;
}

} // namespace script_python
