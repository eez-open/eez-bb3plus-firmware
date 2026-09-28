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

#include <eez/conf-internal.h>

#include <mutex>

#include <eez/core/os.h>

#include <eez/flow/private.h>
#include <eez/flow/debugger.h>

#include <bb3/tasks.h>
#include <bb3/platform/ethernet.h>

namespace eez {
namespace flow {

static std::mutex g_toDebuggerMessageMutex;

// the messages to the debugger not sent yet
static const uint32_t FLOW_TO_DEBUGGER_MESSAGE_BUFFER_SIZE = 1024 * 1024;
static char g_toDebuggerMessage[FLOW_TO_DEBUGGER_MESSAGE_BUFFER_SIZE];
uint32_t g_toDebuggerMessagePosition = 0;

void startToDebuggerMessage() {
}

void flushToDebuggerMessage() {
	auto toDebuggerMessagePosition = g_toDebuggerMessagePosition;
    if (!toDebuggerMessagePosition) {
        return;
    }
	eez::platform::ethernet::writeDebuggerBuffer(g_toDebuggerMessage, toDebuggerMessagePosition);

	std::lock_guard<std::mutex> lock(g_toDebuggerMessageMutex);
	auto n = g_toDebuggerMessagePosition - toDebuggerMessagePosition;
	if (n > 0) {
		memmove(g_toDebuggerMessage, g_toDebuggerMessage + toDebuggerMessagePosition, n);
	}
	g_toDebuggerMessagePosition = n;
}

// The buffer is full: the background thread sends it to the debugger, this waits
// for the room. It runs inside the flow tick (the debugger messages are written
// while components execute), so it must not process the GUI queue: a nested
// flow tick or touch event would change the flow states and the message being
// written. A failed write empties the buffer too, so a disconnected debugger
// doesn't keep this waiting.
void dealWithCongestedBufferSituation(const char *buffer, uint32_t length) {
	if (length > FLOW_TO_DEBUGGER_MESSAGE_BUFFER_SIZE) {
		// can't fit even into an empty buffer
		return;
	}

	sendMessageToBackgroundThread(BACKGROUND_MESSAGE_FLOW_FLUSH_TO_DEBUGGER);

	while (g_debuggerIsConnected) {
		{
			std::lock_guard<std::mutex> lock(g_toDebuggerMessageMutex);
			if (g_toDebuggerMessagePosition + length <= FLOW_TO_DEBUGGER_MESSAGE_BUFFER_SIZE) {
				memcpy(g_toDebuggerMessage + g_toDebuggerMessagePosition, buffer, length);
				g_toDebuggerMessagePosition += length;
				return;
			}
		}
		sleepMs(1);
	}
}

void writeDebuggerBuffer(const char *buffer, uint32_t length) {
	if (!g_debuggerIsConnected) {
		return;
	}

	{
		std::lock_guard<std::mutex> lock(g_toDebuggerMessageMutex);
		if (g_toDebuggerMessagePosition + length <= FLOW_TO_DEBUGGER_MESSAGE_BUFFER_SIZE) {
			memcpy(g_toDebuggerMessage + g_toDebuggerMessagePosition, buffer, length);
			g_toDebuggerMessagePosition += length;
			return;
		}
	}

	dealWithCongestedBufferSituation(buffer, length);
}

void finishToDebuggerMessage() {
	if (g_debuggerIsConnected && g_toDebuggerMessagePosition > 0) {
		sendMessageToBackgroundThread(BACKGROUND_MESSAGE_FLOW_FLUSH_TO_DEBUGGER);
	}
}

void onDebuggerInputAvailable() {
	char *buffer;
	uint32_t length;
	eez::platform::ethernet::getDebuggerInputBuffer(&buffer, &length);
	if (buffer && length) {
		processDebuggerInput(buffer, length);
		eez::platform::ethernet::releaseDebuggerInputBuffer();
	}
}

} // namespace flow
} // namespace eez
