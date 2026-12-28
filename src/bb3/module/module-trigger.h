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
namespace modules {

// The modules in the BB3+ trigger (trigger.cpp), see "Trigger" in
// docs/module_protocol.md. The functions send the module SCPI commands, so they
// can't be called from the control thread (see runJob).

/// INITiate of all the modules, then the lists of their power channels
/// (power_channels::startLists). Returns 0 or the SCPI error (the modules are
/// aborted then), armed is true if some module waits for the trigger. The
/// power channel of the error is set in errorPowerChannelIndex: the channel of
/// a list error, else the first power channel of the module whose INITiate
/// failed (-1 if it has none).
int initiateModules(bool &armed, int &errorPowerChannelIndex);

/// *TRG to the initiated modules: they start together, at one sync
/// pulse. Their state is polled while they run (and the lists fed,
/// power_channels::runLists). With split rails of which only one is
/// initiated, the output of the other one switches at that pulse too.
void triggerModules();

/// ABORt to all the modules.
void abortModules();

/// All the modules started by triggerModules finished (TRIGger:STATe?
/// FINISHED; the function generator never finishes).
bool areModulesFinished();

} // namespace modules
} // namespace eez
