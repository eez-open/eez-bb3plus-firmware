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

// The places of the GUI and how the user moves between them.
//
// The main page is on the main stack. The main menu and the settings of every
// slot are places beside it, each on a page stack of its own
// (eez/gui/page_stack.h) with the pages opened from it. They slide in and push
// the main page out, and back. Where the slots are side by side on the main
// page (3 columns, 2 columns and max) the main menu comes from above and the
// settings of a slot from below; where they are one below the other (3 rows
// and 2 rows) the main menu comes from the left and the settings from the
// right.
//
// The user goes there and back with a page swipe, the user switches 1 and 3
// (user_switches.cpp), the menu and slot icons and the Home and Back icons. A
// place keeps its pages, also with unsaved changes: the next time it is shown as
// it was left. Not kept are the popups, the pages of the scripts, the Reset and
// power page and the pages that don't want it (Page::closeWhenHidden: the
// calibration). Of the main stack only the main page is kept.

#pragma once

#include <eez/gui/gui.h>

namespace eez {
namespace gui {

// From any page, can be called on any thread.
void showMainPage();
// the main page is the active page
bool isMainPageShown();

void showMainMenu();
// the main menu or a page opened from it is shown
bool isMainMenuShown();

// The settings of a slot with a module.
void showSlotSettings(int slotIndex);
// the slot whose settings, or a page opened from them, are shown, -1: none
int getShownSlotSettings();
// The module is taken out of the slot: its settings and the pages opened from
// them are closed. GUI thread.
void closeSlotSettings(int slotIndex);

// The place of the module settings while there is no module to show
// (isAnyModuleToShow): a page with a message.
void showNoModuleSettings();
bool isNoModuleSettingsShown();

// One page deeper. A page that covers the display comes in from the right, a
// popup (a smaller page) fades in, they go out the opposite way.
void pushPage(int pageId);
void pushPage(int pageId, PageAnimation animation, Page *page = nullptr);
// As pushPage(pageId), but back to the page if it is under the active page. Can be
// called on any thread.
void openPage(int pageId);

bool isPageOnShownStack(int pageId);

// Pages with unsaved changes would be closed if the user went to another place
// now: ask first.
bool hasChangesToDiscard();

// the popups above the page that covers the display are closed
void closePopups();

// the pages of the running script above the pages of BB3+ are closed
void closeScriptPages();

} // namespace gui
} // namespace eez
