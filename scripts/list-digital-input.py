#
# EEZ BB3+ script: list-digital-input
# Copyright (C) 2026-present, Envox d.o.o.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
#

# Steps the voltage of channel 1 through a list with two buttons on the
# digital inputs: DIN1 (pin 1) goes to the next voltage, DIN2 (pin 2) to the
# previous one. The script runs until it is stopped (Stop on the Scripts
# page or SCRipt:STOP).

import bb3

VOLTS = [1.0, 2.0, 3.0, 4.0, 5.0]
PINS = [1, 2]

for pin in PINS:
    bb3.scpi(f"SYST:DIG:PIN{pin}:FUNC DINP")

bb3.scpi("DISP:HOME")
bb3.gui.message("DIN1: next voltage, DIN2: previous voltage")

bb3.scpi("INST CH1")

old_states = [bb3.scpi(f"SYST:DIG:INP:DATA? {pin}") for pin in PINS]


def pressed(index):
    """True when the input went from low to high."""
    state = bb3.scpi(f"SYST:DIG:INP:DATA? {PINS[index]}")
    was_low = old_states[index] == 0
    old_states[index] = state
    return state == 1 and was_low


position = 0
while True:
    if pressed(0):
        position = (position + 1) % len(VOLTS)
    elif pressed(1):
        position = (position - 1) % len(VOLTS)
    else:
        bb3.sleep(0.02)
        continue
    bb3.scpi(f"VOLT {VOLTS[position]}")
