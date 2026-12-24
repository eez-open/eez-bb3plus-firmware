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

// Shared by the pages of the history: the page of the chart, the recordings and the settings. The
// history thread reads and changes the history (history::post), the rest is done in the GUI
// thread. Everything here is for the GUI thread if it doesn't say otherwise.

#include <stdint.h>

#include <functional>
#include <string>

#include <eez/gui/gui.h>

#include <bb3/history/history.h>

namespace eez {
namespace gui {
namespace history_gui {

// Any thread, returns at once: the callback is called in the next frame.
void callInGui(const std::function<void()> &callback);
// in every frame
void tick();

// id: of the text, see Value::makeStringRef
Value makeText(const std::string &text, uint32_t id);
// in a smaller font if it doesn't fit, not cut off (a time with the date in the 12-hour format can be twice as long as without)
Value makeFittedText(const std::string &text, uint32_t id);

const char *getErrorText(history::Result result);
void showError(history::Result result);

// The history thread runs the function, then the GUI thread onDone with its result, also if the history
// is off.
void run(const std::function<history::Result()> &function, const std::function<void(history::Result result)> &onDone);

// a question with the buttons Yes and No
void ask(const std::string &question, void (*yes)());

std::string formatSize(uint64_t size);
// "/Recordings/<name>.dlog", with a number if there is such a file; the characters a file name can't have
// are replaced
std::string getRecordingFilePath(const std::string &name);
// "22 Dec 14:10:00", in the local time
std::string formatDateAndTime(double time, bool seconds = true);

} // namespace history_gui
} // namespace gui
} // namespace eez
