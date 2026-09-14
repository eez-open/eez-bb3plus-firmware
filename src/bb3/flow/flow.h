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

struct Assets;

namespace flow {
struct FlowState;
}

namespace flow {

void init();

// the SCPI component (components/scpi.cpp)
void scpiComponentInit();
void executeScpiComponent(FlowState *flowState, unsigned componentIndex);

// the debugger link (debugger.cpp)
void startToDebuggerMessage();
void writeDebuggerBuffer(const char *buffer, uint32_t length);
void finishToDebuggerMessage();
void onDebuggerInputAvailable();

// The flow states of the external assets (e.g. of a module) execute no more
// components, also those already queued in this flow tick. Safe while
// rendering.
void setExternalFlowError(Assets *assets);
// setExternalFlowError and the flow states are deleted at the end of the next
// flow tick. Not while rendering: a page that is still shown keeps its flow
// state.
void stopExternalFlow(Assets *assets);

} // namespace flow
} // namespace eez
