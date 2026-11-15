#
# EEZ BB3+ script: Voltage Stepper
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

# Seven steps of voltage and current limit for channel 1 and for channel 2.
# The output has the values of the selected step; Previous and Next go
# through the steps, a touch on the number of a step selects it. The steps
# are kept in "Voltage Stepper.json" next to the script.

import json

import bb3

SETTINGS_FILE = "Voltage Stepper.json"
NUM_STEPS = 7

DEFAULT_SETTINGS = {
    "voltages": [[1.1, 2.2, 3.3, 4.4, 5.5, 6.6, 7.7], [11, 12, 13, 14, 15, 16, 17]],
    "currents": [[0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7], [0.11, 0.22, 0.33, 0.44, 0.55, 0.66, 0.77]],
    "positions": [0, 0],
}


def read_settings():
    try:
        with open(SETTINGS_FILE) as file:
            settings = json.load(file)
        assert all(len(settings[key]) == 2 for key in DEFAULT_SETTINGS)
        assert all(len(row) == NUM_STEPS for key in ("voltages", "currents") for row in settings[key])
        return settings
    except (OSError, ValueError, KeyError, AssertionError):
        return json.loads(json.dumps(DEFAULT_SETTINGS))


def write_settings():
    with open(SETTINGS_FILE, "w") as file:
        json.dump(settings, file, indent=1)


settings = read_settings()
voltages, currents, positions = settings["voltages"], settings["currents"], settings["positions"]
num_channels = bb3.scpi("SYST:CHAN:COUN?")

ui = bb3.gui.open("Voltage Stepper.res")

# both outputs off at the start
for channel in range(min(num_channels, 2), 0, -1):
    bb3.scpi(f"INST CH{channel}")
    bb3.scpi("OUTP OFF")

channel = 0
u_max = i_max = p_max = 0.0


def refuse(message):
    bb3.scpi("SYST:BEEP")
    bb3.gui.error(message)


def show_steps():
    for n in range(NUM_STEPS):
        setattr(ui, f"u{n + 1}", float(voltages[channel][n]))
        setattr(ui, f"i{n + 1}", float(currents[channel][n]))
    ui.position = positions[channel]


def apply():
    """The output gets the values of the selected step."""
    position = positions[channel]
    try:
        # the current first when it gets lower, so the power stays in the limit
        u, i = voltages[channel][position], currents[channel][position]
        if i < float(bb3.scpi("CURR?")):
            bb3.scpi(f"CURR {i:.3f}")
            bb3.scpi(f"VOLT {u:.2f}")
        else:
            bb3.scpi(f"VOLT {u:.2f}")
            bb3.scpi(f"CURR {i:.3f}")
    except bb3.ScpiError as error:
        bb3.gui.error(error.text)
    ui.position = position


def select_channel(index):
    global channel, u_max, i_max, p_max
    channel = index
    bb3.scpi(f"INST CH{channel + 1}")
    u_max = float(bb3.scpi("VOLT? MAX"))
    i_max = float(bb3.scpi("CURR? MAX"))
    p_max = float(bb3.scpi("POW:LIM?"))
    ui.channel = channel
    show_steps()
    apply()


@ui.on_change("channel")
def channel_changed(index):
    if index >= num_channels:
        refuse(f"BB3+ has no channel {index + 1}")
        ui.channel = channel
        return
    select_channel(index)


def make_select(n):
    def select_step():
        positions[channel] = n
        apply()

    return select_step


def make_input_u(n):
    def input_u():
        value = bb3.gui.input_number(f"Step {n + 1} voltage", 0, u_max, value=voltages[channel][n], unit="V")
        if value is None:
            return
        if value * currents[channel][n] > p_max:
            refuse(f"Step {n + 1}: at most {p_max / currents[channel][n]:.2f} V with {currents[channel][n]:.3f} A")
            return
        voltages[channel][n] = round(value, 2)
        show_steps()
        if n == positions[channel]:
            apply()

    return input_u


def make_input_i(n):
    def input_i():
        value = bb3.gui.input_number(f"Step {n + 1} current limit", 0, i_max, value=currents[channel][n], unit="A")
        if value is None:
            return
        if value * voltages[channel][n] > p_max:
            refuse(f"Step {n + 1}: at most {p_max / voltages[channel][n]:.3f} A with {voltages[channel][n]:.2f} V")
            return
        currents[channel][n] = round(value, 3)
        show_steps()
        if n == positions[channel]:
            apply()

    return input_i


for n in range(NUM_STEPS):
    ui.on_action(f"select_{n + 1}")(make_select(n))
    ui.on_action(f"input_u{n + 1}")(make_input_u(n))
    ui.on_action(f"input_i{n + 1}")(make_input_i(n))


@ui.on_action("set_all_u")
def set_all_u():
    value = bb3.gui.input_number("Voltage of all steps", 0, u_max, value=voltages[channel][positions[channel]], unit="V")
    if value is None:
        return
    reduced = []
    for n in range(NUM_STEPS):
        voltages[channel][n] = round(value, 2)
        if value > 0 and value * currents[channel][n] > p_max:
            # the current limit of the step is reduced to keep the power
            currents[channel][n] = int(p_max / value * 1000) / 1000
            reduced.append(str(n + 1))
    show_steps()
    apply()
    if reduced:
        bb3.gui.message(f"The current limit of step {', '.join(reduced)} was reduced to {currents[channel][int(reduced[0]) - 1]:.3f} A")


@ui.on_action("set_all_i")
def set_all_i():
    value = bb3.gui.input_number("Current limit of all steps", 0, i_max, value=currents[channel][positions[channel]], unit="A")
    if value is None:
        return
    reduced = []
    for n in range(NUM_STEPS):
        currents[channel][n] = round(value, 3)
        if value > 0 and value * voltages[channel][n] > p_max:
            # the voltage of the step is reduced to keep the power
            voltages[channel][n] = int(p_max / value * 100) / 100
            reduced.append(str(n + 1))
    show_steps()
    apply()
    if reduced:
        bb3.gui.message(f"The voltage of step {', '.join(reduced)} was reduced to {voltages[channel][int(reduced[0]) - 1]:.2f} V")


@ui.on_action("previous")
def previous():
    positions[channel] = (positions[channel] - 1) % NUM_STEPS
    apply()


@ui.on_action("next")
def next_step():
    positions[channel] = (positions[channel] + 1) % NUM_STEPS
    apply()


@ui.on_change("output")
def output_changed(on):
    bb3.scpi("OUTP ON" if on else "OUTP OFF")


@ui.on_action("exit")
def exit_script():
    ui.close()


try:
    select_channel(0)
    while ui.is_open:
        ui.u_mon = float(bb3.scpi("MEAS:VOLT?"))
        ui.i_mon = float(bb3.scpi("MEAS:CURR?"))
        ui.output = bb3.scpi("OUTP?") == 1
        bb3.sleep(0.1)
finally:
    write_settings()
