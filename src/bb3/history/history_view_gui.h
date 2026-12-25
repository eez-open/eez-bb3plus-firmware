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

#include <functional>
#include <string>

#include <bb3/history/history.h>

namespace eez {
namespace gui {

// Opens the page with what the function shows (showStoredRecording ... of history_view.h). If the page is
// open Back shows again what it shows now.
void showOnHistoryPage(const std::function<void()> &show);
// The same when it is not the user who shows it, e.g. a recording starts: Back does the same as before,
// only the history is shown again.
void replaceOnHistoryPage(const std::function<void()> &show);
// The recording was deleted: if it is shown the page goes back, and Back doesn't show it any more.
void closeDeletedRecording(int64_t id);

// Shows a page with the progress, then showSavedMessage or the error.
void exportHistory(const history::ExportParameters &parameters);

// "Saved as ..." with the button Open, which shows the file on the history page.
void showSavedMessage(const std::string &filePath);

} // namespace gui
} // namespace eez
