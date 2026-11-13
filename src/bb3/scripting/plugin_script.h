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

// The scripts run by a script language plugin (script-plugin.h): each in its
// own thread, with its own SCPI context. For now one runs at a time, the state
// of scripting (scripting.h) says which.

#pragma once

#include <stdint.h>

#include <bb3/scripting/script-plugin.h>

namespace eez {
namespace scripting {

// the scripts that can run at the same time; for now one
static const uint32_t MAX_PLUGIN_SCRIPTS = 1;

// Starts the script in a new thread. Background thread.
bool startPluginScript(const char *filePath, const bb3_script_plugin_t *plugin, int *err);

// The running script is to stop. It ends later, its thread sends
// BACKGROUND_MESSAGE_SCRIPT_ENDED at the end.
void stopPluginScript();

// Background thread, BACKGROUND_MESSAGE_SCRIPT_ENDED: the thread of the
// script has ended, it is joined.
void joinPluginScript(uint32_t scriptIndex);

// SCPI thread, SCPI_MESSAGE_SCRIPT_EXECUTE: executes the SCPI message the
// script gave to scpi().
void executePluginScriptScpi(uint32_t scriptIndex);

// The shutdown: the running script is stopped, its end is waited for a few
// seconds.
void shutdownPluginScript();

} // scripting
} // eez
