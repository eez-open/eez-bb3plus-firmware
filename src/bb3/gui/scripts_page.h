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

// The Scripts page (Scripts in the main menu): the scripts of the folder
// /Scripts, the apps (.app) and the files a script plugin runs (.py). A touch
// starts a script, or shows the hidden GUI of the running script again; the
// running script has a Stop button.

#pragma once

namespace eez {
namespace gui {
namespace scripts_page {

// GUI thread: loads the list and shows the page.
void open();

// GUI thread: loads the list, the page is pushed next (a page swipe opens the
// pages closed by the swipe back again).
void reload();

// GUI thread, right before the user shows the hidden GUI of the running script
// again (Scripts in the main menu, the Scripts page): the Scripts page goes
// under it, unless it is the active page. Leaving the GUI (Exit, the end of
// the script) goes back to the Scripts page.
void pushBeforeScriptGui();

// Background thread, BACKGROUND_MESSAGE_SCRIPTS_LOAD: reads the folder.
void doLoad();

// Any thread: a file changed; the list is loaded again if it is in /Scripts
// and the page is on the page stack.
void onStorageFileChange(const char *filePath);

} // namespace scripts_page
} // namespace gui
} // namespace eez
