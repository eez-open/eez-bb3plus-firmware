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

// What the tab Measure of the history page shows, in rows: the cursors, then the chosen measurements of
// every trace. Only in the GUI thread.

#include <string>
#include <vector>

#include <bb3/dlog/dlog_edits.h>
#include <bb3/history/history_view.h>

namespace eez {
namespace history_view {

// in the order they are shown
extern const dlog_file::Measurement MEASUREMENTS[dlog_file::NUM_MEASUREMENTS];
const char *getMeasurementName(dlog_file::Measurement measurement);

struct MeasureRow {
    enum Kind {
        VALUE,
        // the name of the trace
        HEADING,
        // only the name
        HINT
    };
    Kind kind;
    std::string name;
    std::string value;
    // -1: of no trace
    int trace = -1;
    // -1: it is not of a value cursor
    int valueCursor = -1;
};
std::vector<MeasureRow> makeMeasureRows();

} // namespace history_view
} // namespace eez
