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

// The rows of a recording (dlog_file.h): where the columns are in a row, and
// their values.

#include <math.h>
#include <stdint.h>

#include <vector>

#include <bb3/dlog/dlog_file.h>

namespace eez {
namespace dlog_file {

// The values of a column in some rows. Of a bit column the min is 0 if it was 0
// in one of them, the max is 1 if it was 1.
struct ColumnSum {
    float min = INFINITY;
    float max = -INFINITY;
    double sum = 0;
    // the rows with a value
    uint32_t count = 0;
};

class RowLayout {
public:
    // False if the rows can't be read: a data type that is not supported, or no
    // columns.
    bool init(const Parameters &parameters);

    uint32_t getRowSize() const {
        return m_rowSize;
    }
    int getNumColumns() const {
        return (int)m_columns.size();
    }
    bool isBit(int column) const {
        return m_columns[column].dataType == DATA_TYPE_BIT;
    }

    // row: the start of the row. NAN if it has no value.
    float getValue(const uint8_t *row, int column) const;
    // Adds the values of the column in the rows, one after the other.
    void add(const uint8_t *rows, uint32_t count, int column, ColumnSum &sum) const;

private:
    struct Column {
        DataType dataType;
        // in the row
        uint32_t offset;
        // of a bit column
        uint8_t mask;
        double transformOffset;
        double transformScale;
    };
    std::vector<Column> m_columns;
    uint32_t m_rowSize = 0;
    // the first bit of a row tells if it has values
    bool m_hasValidityBit = false;
};

} // namespace dlog_file
} // namespace eez
