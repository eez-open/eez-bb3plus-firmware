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

#include <bb3-module-library.h>

#include "module-bridge.h"

// The module libraries (module-*.dll, .so next to the simulator) it loads at
// most, also the number of the module types of the simulator front panel
// (ENUM_DEFINITION_MODULE_TYPE) besides None.
static const int MAX_MODULE_LIBRARIES = 16;

extern ModuleBridge g_moduleBridgeLocal;

// Loads the module libraries next to the simulator, once.
void loadDynamicModuleLibraries();

// the module libraries loaded so far, also the copies loaded for a second
// slot with the same module type
int getNumModuleLibraries();
const bb3_module_library_t *getModuleLibrary(int index);