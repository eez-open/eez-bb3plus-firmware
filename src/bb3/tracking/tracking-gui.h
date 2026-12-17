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

#include <bb3/gui/settings_page.h>
#include <bb3/module/module.h>

namespace eez {
namespace gui {

/// The tracking and coupling page (PAGE_ID_SYS_SETTINGS_TRACKING, System
/// Settings > Tracking & coupling): the coupling (a dropdown) and a switch per
/// power channel edit copies, Set applies them (coupling::setType, then
/// tracking::setGroup).
class SysSettingsTrackingPage : public SettingsPage {
public:
    void readSettings() override;

    int getDirty() override;
    void set() override;

    bool tracked[CH_MAX];
    int couplingType; // coupling::Type

private:
    bool trackedOrig[CH_MAX];
    int couplingTypeOrig;
};

} // namespace gui
} // namespace eez
