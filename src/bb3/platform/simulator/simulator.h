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

#include <stddef.h>
#include <string>

// Simulator only (SIMUlator SCPI subsystem).

namespace eez {
namespace simulator {

void setTemperature(int sensor, float value);
float getTemperature(int sensor);

// SIMUlator:EXIT, the same as closing the window
void exit();

// SIMUlator:UART: the bytes as if the UART of the IO port received them,
// dropped while the UART is closed (platform::uartOpen).
void uartReceive(const char *text, size_t textLen);
// SIMUlator:UART?: the bytes the UART transmitted since the last call.
std::string uartTakeTransmitted();

// The command line options (main.cpp), used by the tests (tests/README.md):
//
//   --state <folder>     the data folder (platform::getDataFolderPath)
//                        instead of ~/.bb3_plus_sim_64bit
//   --push-port <port>   the push port instead of PUSH_PORT
//   --debugger-port <port>  the flow debugger port instead of DEBUGGER_TCP_PORT
//   --safe-mode          platform::isSafeMode
//   --localhost          the TCP servers listen only on 127.0.0.1
//
// The SCPI port is in config.txt of the data folder. Prints the usage and
// exits on an unknown option.
void parseCommandLine(int argc, char **argv);

// Windows 11 may ignore the 1 ms timer resolution SDL asks for, e.g. while the
// window is minimized or covered. A wait of the control thread then takes 16 ms,
// too long for the streams of the modules at the maximum rate (half of the
// readings is lost). This tells Windows to keep the resolution.
void keepTimerResolution();

} // namespace simulator
} // namespace eez
