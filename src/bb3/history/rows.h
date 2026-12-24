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

/* The points of getData (history.h) as rows of an equal period, for the files that
have them (export.h). */

#include <stdint.h>

#include <vector>

#include <bb3/history/history.h>

namespace eez {
namespace history {

// The records of count rows, the first one starts at the time start. A point that is
// shorter than a row is added to the row its middle is in. A longer one, or as long, is
// the record of each row that has its middle in the point, so no row is left out because
// the points are not exactly at the period. A row without points is an EMPTY_RECORD.
// The points must be in the order of their time.
std::vector<Record> getRows(const std::vector<DataPoint> &data, double start, double period, uint32_t count, bool bits);

} // namespace history
} // namespace eez
