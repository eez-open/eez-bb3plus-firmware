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

// The rules of the detail: which fields are recorded with their samples, when
// and how fast.

#include <stdint.h>

#include <string>
#include <vector>

namespace eez {
namespace history {

// When the detail is recorded, e.g.
//
//     output_enable = 1 AND i.mon > 0.01 OFF 0.008
//
// The terms are joined by AND or by OR, not both. A term compares a field of the
// source with a number: >, <, = or !=. With OFF a > or < term that became true
// stays true until the value is at the other number (or past it). <field>#<n> is
// the bit n (1 - 8) of a bit field. No terms: always.
class Condition {
public:
    struct Term {
        std::string field;
        int bit = 0; // 1 - 8, 0: not of a bit
        enum Operator { GREATER, LESS, EQUAL, NOT_EQUAL } op = EQUAL;
        float value = 0;
        float offValue = 0; // value without OFF

        // The term with the new value of the field, state is the one before. An
        // unknown value (NAN) changes nothing.
        bool evaluate(float fieldValue, bool state) const;
    };

    // false if the text is not a condition
    bool parse(const std::string &text);
    // the text of the terms, parse gives the same ones
    std::string format() const;

    const std::vector<Term> &getTerms() const {
        return m_terms;
    }
    // one true term is enough (OR)
    bool isAny() const {
        return m_any;
    }
    void set(const std::vector<Term> &terms, bool any) {
        m_terms = terms;
        m_any = any && terms.size() > 1;
    }
    bool evaluate(const std::vector<bool> &states) const;

private:
    std::vector<Term> m_terms;
    bool m_any = false;
};

// Each rule records its fields on its own, also a field that other rules have.
struct Rule {
    // unique in the source, the name of its folder
    std::string name;
    std::vector<std::string> fields;
    std::string condition;
    // seconds per sample, 0: every reading, at the max sample rate of the field
    double period = 0.01;
    // seconds that are recorded before the condition is true and after it
    double before = 5;
    double after = 5;
    // the detail is deleted after this many seconds, or when there is more of
    // it (bytes), 0: no limit
    double keep = 7 * 86400;
    int64_t maxSize = 0;
};

static const double MAX_RULE_PERIOD = 1;
// A sample that is this long or longer has also the minimum and the maximum of its readings, so a
// short change is not lost. They need three times the space, so shorter samples are without them.
static const double MIN_RANGE_PERIOD = 0.1;
static const double MAX_RULE_BEFORE = 60;
static const double MAX_RULE_AFTER = 3600;

// 1 - 32 letters, digits, - and _
bool isValidRuleName(const std::string &name);
// fields separated by commas
std::vector<std::string> splitFields(const std::string &text);
std::string joinFields(const std::vector<std::string> &fields);

} // namespace history
} // namespace eez
