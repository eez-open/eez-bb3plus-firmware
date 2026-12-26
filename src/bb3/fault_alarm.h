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

// The alarm of a fault the user must see, e.g. a protection that tripped
// (BB3_EVENT_TYPE_FAULT of a module): a message above all the pages with a
// Confirm button, and a sound repeated for 15 s or until all the messages are
// confirmed. A message that is closed in another way (a touch outside of it)
// comes back. One that can't be shown (e.g. standby) is shown when it can be.

namespace eez {
namespace fault_alarm {

// All in the control thread.

// channelIndex: -1 for a fault of the whole module. The same fault again
// while its message is shown only starts the sound again.
void start(int slotIndex, int channelIndex, const char *text);

// The protections of the channel were cleared, e.g. over SCPI: that also
// confirms its faults.
void onProtectionCleared(int slotIndex, int channelIndex);

void tick();

} // namespace fault_alarm
} // namespace eez
