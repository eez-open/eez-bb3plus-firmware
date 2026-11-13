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

// The script language plugins (script-plugin.h). They are loaded the first
// time one is asked for. The web simulator has none.

#pragma once

#include <bb3/scripting/script-plugin.h>
#include <bb3/storage/file_type.h>

namespace eez {
namespace scripting {

// the plugin of the file's extension, nullptr if none
const bb3_script_plugin_t *findPlugin(const char *filePath);

// a plugin runs the files of this type (FILE_TYPE_MICROPYTHON: the .py files)
bool hasPluginForFileType(FileType fileType);

} // scripting
} // eez
