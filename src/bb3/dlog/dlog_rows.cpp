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

#include <string.h>

#include <bb3/dlog/dlog_rows.h>

namespace eez {
namespace dlog_file {

static const uint8_t FIRST_BIT = 0x80;

bool RowLayout::init(const Parameters &parameters) {
    m_columns.clear();
    m_hasValidityBit = parameters.dataContainsSampleValidityBit;

    uint32_t offset = 0;
    // the last used bit of the byte at the offset, 0: none
    uint8_t mask = m_hasValidityBit ? FIRST_BIT : 0;

    for (int i = 0; i < parameters.numYAxes; i++) {
        const YAxis &yAxis = parameters.yAxes[i];
        Column column = { yAxis.dataType, 0, 0, yAxis.transformOffset, yAxis.transformScale };

        if (yAxis.dataType == DATA_TYPE_BIT) {
            if (mask == 1) {
                offset++;
                mask = 0;
            }
            mask = mask ? mask >> 1 : FIRST_BIT;
            column.offset = offset;
            column.mask = mask;
        } else {
            if (mask) {
                offset++;
                mask = 0;
            }
            column.offset = offset;
            if (yAxis.dataType == DATA_TYPE_INT16_BE) {
                offset += 2;
            } else if (yAxis.dataType == DATA_TYPE_INT24_BE) {
                offset += 3;
            } else if (yAxis.dataType == DATA_TYPE_FLOAT) {
                offset += sizeof(float);
            } else if (yAxis.dataType == DATA_TYPE_DOUBLE) {
                offset += sizeof(double);
            } else {
                return false;
            }
        }
        m_columns.push_back(column);
    }

    m_rowSize = offset + (mask ? 1 : 0);
    return !m_columns.empty();
}

float RowLayout::getValue(const uint8_t *row, int index) const {
    if (m_hasValidityBit && !(*row & FIRST_BIT)) {
        return NAN;
    }

    const Column &column = m_columns[index];
    const uint8_t *data = row + column.offset;

    switch (column.dataType) {
    case DATA_TYPE_BIT:
        return *data & column.mask ? 1.0f : 0.0f;
    case DATA_TYPE_INT16_BE: {
        auto value = (int16_t)((data[0] << 8) | data[1]);
        return (float)(column.transformOffset + column.transformScale * value);
    }
    case DATA_TYPE_INT24_BE: {
        auto value = (int32_t)(((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8)) >> 8;
        return (float)(column.transformOffset + column.transformScale * value);
    }
    case DATA_TYPE_DOUBLE: {
        double value;
        memcpy(&value, data, sizeof(value));
        return (float)value;
    }
    default: {
        float value;
        memcpy(&value, data, sizeof(value));
        return value;
    }
    }
}

static void addValue(ColumnSum &sum, float value) {
    if (isfinite(value)) {
        sum.min = fminf(sum.min, value);
        sum.max = fmaxf(sum.max, value);
        sum.sum += value;
        sum.count++;
    }
}

void RowLayout::add(const uint8_t *rows, uint32_t count, int column, ColumnSum &sum) const {
    if (!m_hasValidityBit && m_columns[column].dataType == DATA_TYPE_FLOAT) {
        // most of the recordings, a big one has hundreds of millions of rows
        const uint8_t *data = rows + m_columns[column].offset;
        for (uint32_t i = 0; i < count; i++, data += m_rowSize) {
            float value;
            memcpy(&value, data, sizeof(value));
            addValue(sum, value);
        }
        return;
    }
    for (uint32_t i = 0; i < count; i++, rows += m_rowSize) {
        addValue(sum, getValue(rows, column));
    }
}

} // namespace dlog_file
} // namespace eez
