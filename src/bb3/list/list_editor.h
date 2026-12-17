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

#include <eez/gui/gui.h>

namespace eez {
namespace gui {

/// The list editor page (PAGE_ID_EDIT_LIST) edits a copy of the lists of the
/// selected slot. The page can stay open while other pages are shown
/// (page_stacks.h): when it is shown again the lists are read again if they
/// were changed meanwhile, unless the user has already changed them on it.
class ListEditorPage : public Page {
public:
    void pageAlloc() override;
    void pageWillAppear() override;

private:
    // of the lists that were read (list::getVersion)
    uint32_t m_listsVersion;

    void readLists();
};

} // namespace gui
} // namespace eez
