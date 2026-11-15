#
# EEZ BB3+ script: Output Stepper
# Copyright (C) 2026-present, Envox d.o.o.
# Based on the BB3 script by Mike G.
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

# Changes the voltage and the current limit of channel 1 in fixed steps
# (1, 0.1 and 0.01 V or A) and shows the measured values. A step that would
# exceed the power limit or the range of the channel is refused with a beep.

import bb3

ui = bb3.gui.open("Output Stepper.res")

bb3.scpi("INST CH1")
bb3.scpi("OUTP OFF")
U_MIN = float(bb3.scpi("VOLT? MIN"))
U_MAX = float(bb3.scpi("VOLT? MAX"))
I_MIN = float(bb3.scpi("CURR? MIN"))
I_MAX = float(bb3.scpi("CURR? MAX"))
P_MAX = float(bb3.scpi("POW:LIM?"))

voltage = 0.0
current = 0.0
bb3.scpi("VOLT 0")
bb3.scpi("CURR 0")


def refuse(message):
    bb3.scpi("SYST:BEEP")
    bb3.gui.error(message)


def set_output(u, i):
    """Sets the voltage and the current limit if they are allowed."""
    global voltage, current
    u = max(U_MIN, round(u, 2))
    i = max(I_MIN, round(i, 3))
    if u > U_MAX:
        refuse(f"The voltage can't be above {U_MAX:g} V")
        return
    if i > I_MAX:
        refuse(f"The current limit can't be above {I_MAX:g} A")
        return
    if u * i > P_MAX:
        refuse(f"Maximum power exceeded ({P_MAX:g} W)")
        return
    bb3.scpi(f"VOLT {u:.2f}")
    bb3.scpi(f"CURR {i:.3f}")
    voltage, current = u, i
    ui.u_set, ui.i_set = u, i


@ui.on_action("input_u_set")
def input_u_set():
    value = bb3.gui.input_number("Voltage", U_MIN, U_MAX, value=voltage, unit="V")
    if value is not None:
        set_output(value, current)


@ui.on_action("input_i_set")
def input_i_set():
    value = bb3.gui.input_number("Current limit", I_MIN, I_MAX, value=current, unit="A")
    if value is not None:
        set_output(voltage, value)


# the step buttons: u_up_0_1 adds 0.1 V, i_down_1 subtracts 1 A, ...
for quantity in ("u", "i"):
    for direction, sign in (("up", 1), ("down", -1)):
        for size in ("1", "0_1", "0_01"):
            step = sign * float(size.replace("_", "."))

            def handler(quantity=quantity, step=step):
                if quantity == "u":
                    set_output(voltage + step, current)
                else:
                    set_output(voltage, current + step)

            ui.on_action(f"{quantity}_{direction}_{size}")(handler)


@ui.on_change("output")
def output_changed(on):
    bb3.scpi("OUTP ON" if on else "OUTP OFF")


@ui.on_action("exit")
def exit_script():
    ui.close()


ui.u_set, ui.i_set = voltage, current
while ui.is_open:
    ui.u_mon = float(bb3.scpi("MEAS:VOLT?"))
    ui.i_mon = float(bb3.scpi("MEAS:CURR?"))
    ui.output = bb3.scpi("OUTP?") == 1
    bb3.sleep(0.1)
