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

// Simulator only (SIMulator SCPI subsystem).

namespace eez {
namespace simulator {

void setTemperature(int sensor, float value);
float getTemperature(int sensor);

// SIMulator:EXIT, the same as closing the window
void exit();

// The command line options (main.cpp), used by the tests (tests/README.md):
//
//   --state <folder>     the data folder (platform::getDataFolderPath)
//                        instead of ~/.bb3_plus_sim_64bit
//   --push-port <port>   the push port instead of PUSH_PORT
//   --debugger-port <port>  the flow debugger port instead of DEBUGGER_TCP_PORT
//   --localhost          the TCP servers listen only on 127.0.0.1
//
// The SCPI port is in config.txt of the data folder. Prints the usage and
// exits on an unknown option.
void parseCommandLine(int argc, char **argv);

} // namespace simulator
} // namespace eez
