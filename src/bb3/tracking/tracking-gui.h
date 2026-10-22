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

#include <bb3/module/module.h>

namespace eez {
namespace gui {

/// The tracking page (PAGE_ID_SYS_SETTINGS_TRACKING, System Settings >
/// Tracking): a switch per power channel edits a copy of the group, Set
/// applies it (tracking::setGroup).
class SysSettingsTrackingPage : public SetPage {
public:
    void pageAlloc() override;

    int getDirty() override;
    void set() override;

    bool tracked[CH_MAX];

private:
    bool trackedOrig[CH_MAX];
};

} // namespace gui
} // namespace eez
