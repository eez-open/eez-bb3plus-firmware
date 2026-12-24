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

// Of the slots the main page shows, the first one after the slot (-1: the first
// one) that has a module, -1 if there is none. An empty slot has no settings.
int getNextShownModuleSlot(int slotIndex);

// false: no module is installed, or the slots of all of them are hidden (Show
// only working slots). The module settings are PAGE_ID_NO_MODULE_SETTINGS then.
bool isAnyModuleToShow();

// The slot whose view of the main page is at the point of the display, -1 if
// there is none. Not to be called while the widgets are drawn.
int getMainPageSlotAt(int x, int y);

// The settings page of the slot: the slot_settings page of its module, or
// PAGE_ID_SLOT_SETTINGS while the module isn't OK.
int getSlotSettingsPageId(int slotIndex);

// The slot view configuration (a popup) over the main page.
void showSlotViewConfiguration();

} // namespace gui
} // namespace eez
