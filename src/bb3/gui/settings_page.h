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

/// A page that edits a copy of some settings, Set applies it. The page can stay
/// open while other pages are shown (page_stacks.h): when it is shown again the
/// settings are read again, unless the user has already changed something on it.
class SettingsPage : public SetPage {
public:
    void pageAlloc() override {
        readSettings();
    }

    void pageWillAppear() override {
        if (!getDirty()) {
            readSettings();
        }
    }

    /// makes the copy of the settings
    virtual void readSettings() = 0;
};

} // namespace gui
} // namespace eez
