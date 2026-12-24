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

// The page "recordings" (the recordings of the history), the menu of the one that is shown on the
// history page, and saving a part of the history as one. Only in the GUI thread.

#include <stdint.h>

namespace eez {
namespace gui {

// In every frame: reads the list again while the page is shown.
void tickRecordings();

// The recording on the history page, or says that it was deleted. Back then goes to the history.
void openRecordingOfEvent(int64_t id);

} // namespace gui
} // namespace eez
