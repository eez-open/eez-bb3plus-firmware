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

// The loads of the slots (board.h) are kept in the text file simulated_loads.txt in the
// root of the storage, with a group for each slot:
//
//   [slot1]
//   	load="CAPacitor"
//   	connected=1
//   	LEAD="0.05"
//   	CAPacitor.CAPacitance="0.00047"
//   	WAVeform.SHAPe="SQUare"
//
// load is the selected type, LEAD the lead resistance, the same for all the types. The other
// lines are the parameters of the types that differ from their default values, with the
// SCPI names (load.cpp), in the base unit.

namespace eez {
namespace simulator {

// At the start, after storage::init.
void readLoadsFile();

// Writes the file if a load is changed since the last call. Called by the background thread
// and, when that one has ended, at the shutdown.
void writeLoadsFileIfChanged();

} // namespace simulator
} // namespace eez
