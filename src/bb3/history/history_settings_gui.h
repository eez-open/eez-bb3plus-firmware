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

// The pages System settings > History: the limits of the disk, the protected time ranges, and
// for each module the rules of the detail (rule.h) and its history. The names of the fields and
// their units are those of the module.

namespace eez {
namespace gui {

class Page;

// the page of a rule (PAGE_ID_SYS_SETTINGS_HISTORY_RULE)
Page *getHistoryRulePage();

// The GUI thread, in every frame: reads the sizes again while the first page is shown.
void tickHistorySettings();

} // namespace gui
} // namespace eez
