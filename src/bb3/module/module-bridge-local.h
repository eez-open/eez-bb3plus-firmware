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

#include <string>
#include <vector>

#include <bb3-module-library.h>

#include "module-bridge.h"

// The module libraries (module-*.dll, .so next to the simulator) it loads at
// most, also the number of the module types of the simulator front panel
// (front_panel_module_types) besides None.
static const int MAX_MODULE_LIBRARIES = 16;

extern ModuleBridge g_moduleBridgeLocal;

// Loads the module libraries next to the simulator, once.
void loadDynamicModuleLibraries();

// What a module library says about its module (bb3_module_library_t), a copy: it
// stays valid while the library is loaded again for a slot.
struct ModuleLibraryInfo {
    uint16_t moduleType = 0;
    // module-<libraryName>.dll
    std::string libraryName;
    std::string name;

    // the front of the module (bb3_sim_front_t), a plain one if hasFront is false
    bool hasFront = false;
    // in half places of the front panel, 1 or 2
    int width = 1;
    // QOI, empty if none
    std::vector<uint8_t> mask;
    struct Led {
        std::string name;
        float x;
        float y;
        float size;
        std::vector<uint32_t> colors;
    };
    std::vector<Led> leds;
};

int getNumModuleLibraries();
const ModuleLibraryInfo *getModuleLibrary(int index);
// by the module type, nullptr if there is none
const ModuleLibraryInfo *findModuleLibrary(uint16_t moduleType);

// The states of the LEDs of the module in the slot (bb3_sim_front_t::get_leds), 4
// bits for each LED, the first one in the lowest bits. 0 for an empty slot. Any
// thread.
uint32_t getModuleLeds(int slotIndex);
