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

// How a DLOG file is shown: the view of the history page (saved_view.h) from the edits of the file
// (dlog/dlog_edits.h) and back.

#include <functional>
#include <string>
#include <vector>

#include <bb3/dlog/dlog_edits.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/history/saved_view.h>

namespace eez {
namespace history_view {

// what is measured if nothing is chosen
uint32_t getDefaultMeasurements(Unit unit);

// The colors that are kept with a trace as a number, for each theme: labels_and_colors::getColorPerTheme.
using GetPaletteColor = std::function<std::string(int color)>;

// What is not in the edits stays as it is in the view. False: the edits have no view.
bool readDlogView(const dlog_file::Edits &edits, const dlog_file::Parameters &parameters, const GetPaletteColor &getPaletteColor,
                  SavedView &view);

// The columns of the file that a column of the view has.
struct FileColumns {
    int first;
    // more than one: a bit field
    int count;
};
// of a view that has the columns of the file
std::vector<FileColumns> getFileColumns(int numColumns);
// What only EEZ Studio has stays as it is in the edits.
void writeDlogView(const SavedView &view, const dlog_file::Parameters &parameters, const std::vector<FileColumns> &columns,
                   const GetPaletteColor &getPaletteColor, dlog_file::Edits &edits);

} // namespace history_view
} // namespace eez
