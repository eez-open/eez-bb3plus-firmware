#
# EEZ BB3+ script: Hello World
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

# The smallest script with a GUI: the user enters a voltage, Set voltage sets
# it on channel 1 and ends the script.

import bb3

ui = bb3.gui.open("Hello World.res")

bb3.scpi("INST CH1")
ui.voltage = float(bb3.scpi("VOLT?"))
ui.can_set = False


# the user entered a new voltage on the keypad
@ui.on_change("voltage")
def voltage_changed(value):
    ui.can_set = True


@ui.on_action("set_voltage")
def set_voltage():
    try:
        bb3.scpi(f"VOLT {ui.voltage}")
    except bb3.ScpiError as error:
        # e.g. above the voltage limit of the channel
        bb3.gui.error(error.text)
        return
    ui.close()


@ui.on_action("exit")
def exit_script():
    ui.close()


while ui.is_open:
    ui.u_mon = float(bb3.scpi("MEAS:VOLT?"))
    bb3.sleep(0.2)
