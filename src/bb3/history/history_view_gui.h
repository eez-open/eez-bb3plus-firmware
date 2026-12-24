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

// The page "history", for the other pages. Only in the GUI thread.

#include <string>

#include <bb3/history/history.h>

namespace eez {
namespace gui {

// Where Back goes from the recording or the file that is shown now: to the history, also after
// the list of the recordings is opened again, or to the recording it was made of. Otherwise to the
// page before.
enum HistoryBack {
    HISTORY_BACK_PAGE,
    HISTORY_BACK_HISTORY,
    HISTORY_BACK_RECORDINGS,
    HISTORY_BACK_RECORDING
};
void setHistoryBack(HistoryBack back);
HistoryBack getHistoryBack();

// Shows a page with the progress, then showSavedMessage or the error.
void exportHistory(const history::ExportParameters &parameters);

// "Saved as ..." with the button Open, which shows the file on the history page.
void showSavedMessage(const std::string &filePath);

} // namespace gui
} // namespace eez
