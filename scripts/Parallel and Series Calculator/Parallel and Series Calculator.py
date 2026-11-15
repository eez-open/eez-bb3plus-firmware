#
# EEZ BB3+ script: Parallel and Series Calculator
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

# Calculates resistors (or inductors) in parallel and capacitors in series:
# one of the two values and the total from the other two. Solve for selects
# the value that is calculated.

import bb3

ui = bb3.gui.open("Parallel and Series Calculator.res")

# the circuits: the names of the values and their unit
CIRCUITS = [
    {"names": ["R1", "R2", "Rtotal"], "unit": "Ω", "default": 1e3},
    {"names": ["C1", "C2", "Ctotal"], "unit": "F", "default": 1e-6},
]
# the variables of the GUI, in the order of the names
VARIABLES = ["x1", "x2", "xtot"]

# the values the user entered (None until entered), per circuit
values = [[None, None, None], [None, None, None]]

PREFIXES = [(1e12, "T"), (1e9, "G"), (1e6, "M"), (1e3, "k"), (1, ""), (1e-3, "m"), (1e-6, "µ"), (1e-9, "n"), (1e-12, "p")]


def fmt(value, unit):
    """The value with 4 significant digits and a prefix: "4.700 kΩ"."""
    if value is None:
        return "Not set"
    if value == 0:
        return f"0 {unit}"
    for factor, prefix in PREFIXES:
        if abs(value) >= factor * 0.99995:
            break
    scaled = value / factor
    decimals = max(0, 4 - len(str(int(abs(round(scaled, 3))))))
    return f"{scaled:.{decimals}f} {prefix}{unit}"


def calculate(circuit, solved):
    """(value, None) or (None, the reason). The total is x1 * x2 / (x1 + x2)
    for both circuits."""
    names = CIRCUITS[circuit]["names"]
    x1, x2, total = values[circuit]
    if solved == 2:
        if x1 is None or x2 is None:
            return None, f"Enter {names[0]} and {names[1]}."
        if x1 + x2 == 0:
            return None, f"{names[0]} + {names[1]} must not be 0."
        return x1 * x2 / (x1 + x2), None
    other = x2 if solved == 0 else x1
    if other is None or total is None:
        return None, f"Enter {names[1 - solved]} and {names[2]}."
    if other <= total:
        return None, f"{names[2]} must be less than {names[1 - solved]}."
    return other * total / (other - total), None


def update():
    circuit, solved = ui.type, ui.solve_for
    ui.solved = VARIABLES[solved]
    result, reason = calculate(circuit, solved)
    # the result stays when the user solves for another value
    if result is not None:
        values[circuit][solved] = result
    unit = CIRCUITS[circuit]["unit"]
    for index, variable in enumerate(VARIABLES):
        if index == solved and result is None:
            text = "—"
        else:
            text = fmt(values[circuit][index], unit)
        setattr(ui, variable, text)
    ui.status = reason or ""


def make_input(index):
    def input_value():
        circuit = ui.type
        if index == ui.solve_for:
            return
        circuit_info = CIRCUITS[circuit]
        current = values[circuit][index]
        value = bb3.gui.input_number(
            circuit_info["names"][index],
            0,
            1e15,
            value=current if current is not None else circuit_info["default"],
            unit=circuit_info["unit"],
        )
        if value is not None:
            values[circuit][index] = value
            update()

    return input_value


for index, variable in enumerate(VARIABLES):
    ui.on_action(f"input_{variable}")(make_input(index))


@ui.on_change("type")
def type_changed(value):
    update()


@ui.on_change("solve_for")
def solve_for_changed(value):
    update()


@ui.on_action("exit")
def exit_script():
    ui.close()


ui.type = 0
ui.solve_for = 2
update()
bb3.run()
