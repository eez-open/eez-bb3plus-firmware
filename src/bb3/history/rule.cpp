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

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <sstream>

#include <bb3/history/rule.h>

namespace eez {
namespace history {

static const size_t MAX_RULE_NAME_LENGTH = 32;

static bool parseNumber(const std::string &text, float &value) {
    char *end;
    value = strtof(text.c_str(), &end);
    return !text.empty() && *end == 0 && isfinite(value);
}

static std::string toUpper(std::string text) {
    for (char &c : text) {
        if (c >= 'a' && c <= 'z') {
            c += 'A' - 'a';
        }
    }
    return text;
}

bool Condition::Term::evaluate(float fieldValue, bool state) const {
    if (isnan(fieldValue)) {
        return state;
    }
    if (bit > 0) {
        fieldValue = (float)(((int)fieldValue >> (bit - 1)) & 1);
    }
    switch (op) {
    case GREATER:
        return fieldValue > (state ? offValue : value);
    case LESS:
        return fieldValue < (state ? offValue : value);
    case EQUAL:
        return fieldValue == value;
    default:
        return fieldValue != value;
    }
}

bool Condition::parse(const std::string &text) {
    m_terms.clear();
    m_any = false;

    // the operators don't need spaces around them
    std::string spaced;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '!' && i + 1 < text.size() && text[i + 1] == '=') {
            spaced += " != ";
            i++;
        } else if (c == '>' || c == '<' || c == '=') {
            spaced += std::string(" ") + c + " ";
        } else {
            spaced += c;
        }
    }
    std::istringstream stream(spaced);
    std::vector<std::string> words;
    for (std::string word; stream >> word;) {
        words.push_back(word);
    }

    for (size_t i = 0; i < words.size();) {
        if (!m_terms.empty()) {
            std::string join = toUpper(words[i++]);
            bool any = join == "OR";
            if ((!any && join != "AND") || (m_terms.size() > 1 && any != m_any)) {
                return false;
            }
            m_any = any;
        }

        if (i + 3 > words.size()) {
            return false;
        }
        Term term;
        term.field = words[i];
        size_t hash = term.field.find('#');
        if (hash != std::string::npos) {
            std::string bit = term.field.substr(hash + 1);
            if (bit.size() != 1 || bit[0] < '1' || bit[0] > '8') {
                return false;
            }
            term.bit = bit[0] - '0';
            term.field.resize(hash);
        }
        const std::string &op = words[i + 1];
        if (op == ">") {
            term.op = Term::GREATER;
        } else if (op == "<") {
            term.op = Term::LESS;
        } else if (op == "=") {
            term.op = Term::EQUAL;
        } else if (op == "!=") {
            term.op = Term::NOT_EQUAL;
        } else {
            return false;
        }
        if (term.field.empty() || !parseNumber(words[i + 2], term.value)) {
            return false;
        }
        term.offValue = term.value;
        i += 3;

        if (i < words.size() && toUpper(words[i]) == "OFF") {
            if (i + 2 > words.size() || !parseNumber(words[i + 1], term.offValue)) {
                return false;
            }
            i += 2;
            // the other number is on the side where the term is false
            if (!(term.op == Term::GREATER && term.offValue <= term.value) &&
                !(term.op == Term::LESS && term.offValue >= term.value)) {
                return false;
            }
        }
        m_terms.push_back(term);
    }
    return true;
}

// with as few digits as the float needs
static std::string formatNumber(float value) {
    char text[32];
    for (int precision = 6; precision <= 9; precision++) {
        snprintf(text, sizeof(text), "%.*g", precision, value);
        if (strtof(text, nullptr) == value) {
            break;
        }
    }
    return text;
}

std::string Condition::format() const {
    static const char *const OPERATORS[] = { ">", "<", "=", "!=" };
    std::string text;
    for (const auto &term : m_terms) {
        if (!text.empty()) {
            text += m_any ? " OR " : " AND ";
        }
        text += term.field;
        if (term.bit > 0) {
            text += "#" + std::to_string(term.bit);
        }
        text += std::string(" ") + OPERATORS[term.op] + " " + formatNumber(term.value);
        if ((term.op == Term::GREATER || term.op == Term::LESS) && term.offValue != term.value) {
            text += " OFF " + formatNumber(term.offValue);
        }
    }
    return text;
}

bool Condition::evaluate(const std::vector<bool> &states) const {
    if (m_terms.empty()) {
        return true;
    }
    for (bool state : states) {
        if (state == m_any) {
            return m_any;
        }
    }
    return !m_any;
}

////////////////////////////////////////////////////////////////////////////////

bool isValidRuleName(const std::string &name) {
    if (name.empty() || name.size() > MAX_RULE_NAME_LENGTH) {
        return false;
    }
    for (char c : name) {
        if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') && c != '-' && c != '_') {
            return false;
        }
    }
    return true;
}

std::vector<std::string> splitFields(const std::string &text) {
    std::vector<std::string> fields;
    std::string field;
    std::istringstream stream(text);
    while (std::getline(stream, field, ',')) {
        size_t begin = field.find_first_not_of(' ');
        size_t end = field.find_last_not_of(' ');
        if (begin != std::string::npos) {
            fields.push_back(field.substr(begin, end - begin + 1));
        }
    }
    return fields;
}

std::string joinFields(const std::vector<std::string> &fields) {
    std::string text;
    for (const auto &field : fields) {
        text += (text.empty() ? "" : ",") + field;
    }
    return text;
}

int findRule(const std::vector<Rule> &rules, const std::string &field) {
    int found = -1;
    for (size_t i = 0; i < rules.size(); i++) {
        for (const auto &ruleField : rules[i].fields) {
            if (ruleField == field && (found < 0 || rules[i].fields.size() < rules[found].fields.size())) {
                found = (int)i;
            }
        }
    }
    return found;
}

} // namespace history
} // namespace eez
