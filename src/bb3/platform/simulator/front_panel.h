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

using namespace eez::gui;

namespace eez {
namespace gui {

class FrontPanelAppContext : public AppContext {
public:
    FrontPanelAppContext();

    void stateManagment() override;

    int getLongTouchActionHook(const WidgetCursor &widgetCursor) override;

protected:
    int getMainPageId() override;
};

extern FrontPanelAppContext g_frontPanelAppContext;

// the module types of the module type dropdowns of the slots, after the module
// libraries are loaded
void initModuleTypes();

} // namespace gui
} // namespace eez