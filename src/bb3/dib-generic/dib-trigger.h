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
namespace dib_generic {

// The modules in the BB3+ trigger (trigger.cpp), see "Trigger" in
// bb3p-dib-module.h. The functions send the module SCPI commands, so they
// can't be called from the high priority thread (see runJob).

/// INITiate of all the modules, then the lists of the power channels in the
/// trigger mode LIST are defined in the modules and their first steps sent.
/// Returns 0 or the SCPI error (the modules are aborted then), armed is true
/// if some module waits for the trigger.
int initiateModules(bool &armed);

/// *TRG to the initiated modules: they start together, at one DIB SYNC
/// pulse. Their state is polled and the lists are fed while they run.
void triggerModules();

/// ABORt to all the modules.
void abortModules();

/// All the modules started by triggerModules finished (TRIGger:STATe?
/// FINISHED; the function generator never finishes).
bool areModulesFinished();

/// A power channel in the trigger mode LIST has the exit condition STANDBY
/// (read by initiateModules).
bool isListExitStandby();

} // namespace dib_generic
} // namespace eez
