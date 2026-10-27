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

namespace eez {
namespace platform {

// The command line options of BB3+ on CM5 (main.cpp):
//
//   --state <folder>  the data folder (platform::getDataFolderPath) instead
//                     of ~/.bb3_plus
//   --version         prints the version and exits
//   --help            prints the options and exits
//
// Prints the usage and exits on an unknown option.
void parseCommandLine(int argc, char **argv);

} // namespace platform
} // namespace eez
