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

#include <stdint.h>

// The SPI link to SYSMCU (sysmcu.cpp).

// Opens the SPI device and waits for the first frame, which says which slots
// are empty.
void sysmcu_init();

// Exchanges a frame, at most 60 per second.
void sysmcu_tick();

// Sends the DIB pin action (SYSMCU_ACTION_DIBx_*, sysmcu_protocol.h) in the
// next frame and waits until SYSMCU has processed it. Not from the control
// thread (it exchanges the frames). False on timeout.
bool sysmcu_dibAction(uint32_t action, uint32_t timeoutMs);

// Resets the modules in all slots and waits until SYSMCU has started them again.
// In the control thread. False on timeout.
bool sysmcu_resetModules(uint32_t timeoutMs);

// Switches the AC power of the modules off (SYSMCU_HOST_AC_POWER cleared) and
// waits until SYSMCU has switched it off. In the control thread. False on
// timeout.
bool sysmcu_switchAcPowerOff(uint32_t timeoutMs);

// Switches the backlight of the display off (no SYSMCU_BACKLIGHT_ON) and
// waits until SYSMCU has got it. In the control thread. False on timeout.
bool sysmcu_switchBacklightOff(uint32_t timeoutMs);

// Plays the pattern on the buzzer (buzzer.h of SYSMCU): sent in the next
// frames with a new buzzer_seq. From any thread.
void sysmcu_playBuzzer(const uint16_t *steps, int numSteps);

// Tells SYSMCU that the CM5 is being powered off (SYSMCU_HOST_POWER_OFF) and
// waits until it has confirmed it. In the control thread. False on timeout.
bool sysmcu_sendPowerOff(uint32_t timeoutMs);
