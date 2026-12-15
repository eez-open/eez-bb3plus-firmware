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

namespace eez {
namespace gui {

// The page is the settings page of a slot: the slot_settings page of its
// module, or PAGE_ID_SLOT_SETTINGS while the module isn't OK.
bool isSlotSettingsPage(int pageId);
// A settings page of a slot is on the page stack.
bool isSlotSettingsPageOnStack();

// Of the slots the main page shows, the first one after the slot (-1: the first
// one) that has a module, -1 if there is none. An empty slot has no settings.
int getNextShownModuleSlot(int slotIndex);

// The slot whose view of the main page is at the point of the display, -1 if
// there is none. Not to be called while the widgets are drawn.
int getMainPageSlotAt(int x, int y);

// The settings page of the slot: the slot_settings page of its module, or
// PAGE_ID_SLOT_SETTINGS while the module isn't OK.
int getSlotSettingsPageId(int slotIndex);

// Shows the settings page of the slot, as its slot button of the main menu
// does.
void showSlotSettings(int slotIndex);

// Shows a settings page of the selected slot (the slot_settings page of its
// module or PAGE_ID_SLOT_SETTINGS). The settings page of a slot is always
// over the main page, alone: closed, also by a swipe, it uncovers the main
// page as it is.
void showSlotSettingsPage(int pageId);

} // namespace gui
} // namespace eez
