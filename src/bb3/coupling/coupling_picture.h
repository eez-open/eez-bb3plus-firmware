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

#include <stdint.h>

#include <eez/gui/gui.h>

#include <bb3/coupling/coupling.h>

namespace eez {
namespace coupling {

/// Draws in the canvas how the relays of the mainboard connect the outputs of the
/// slots 1, 2 and 4 in a coupling of this type: the power stage and the terminals
/// of each module, the connections that the coupling makes and the terminals that
/// can't be used.
void drawPicture(const gui::WidgetCursor &widgetCursor, Type type);

/// Changes when the picture changes: the type, the modules in the slots, the colors
/// of the slots.
uint32_t getPictureState(Type type);

/// What the coupling gives, the text next to the picture.
const char *getDescription(Type type);

} // namespace coupling
} // namespace eez
