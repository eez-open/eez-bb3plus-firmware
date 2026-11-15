#
# EEZ BB3+ script: Voltage Divider Calculator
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

# Calculates one value of a voltage divider (Vin, R1, R2, Vout) from the
# other three. Solve for selects the value that is calculated; the user
# enters the others.

import bb3

ui = bb3.gui.open("Voltage Divider Calculator.res")

NAMES = ["Vin", "R1", "R2", "Vout"]
UNITS = {"Vin": "V", "R1": "Ω", "R2": "Ω", "Vout": "V"}
RANGES = {"Vin": (-1e6, 1e6), "R1": (0, 1e15), "R2": (0, 1e15), "Vout": (-1e6, 1e6)}

# the values the user entered, None until entered
values = {name: None for name in NAMES}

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
    decimals = max(0, 3 - len(str(int(abs(round(scaled, 3))))) + 1)
    return f"{scaled:.{decimals}f} {prefix}{unit}"


def calculate(solved):
    """The value of solved from the others: (value, None) or (None, the
    reason)."""
    vin, r1, r2, vout = (values[name] for name in NAMES)
    if solved == "Vout":
        if None in (vin, r1, r2):
            return None, "Enter Vin, R1 and R2."
        if r1 + r2 == 0:
            return None, "R1 + R2 must not be 0."
        return vin * r2 / (r1 + r2), None
    if solved == "Vin":
        if None in (r1, r2, vout):
            return None, "Enter R1, R2 and Vout."
        if r2 == 0:
            return None, "R2 must not be 0."
        return vout * (r1 + r2) / r2, None
    if None in (vin, vout, r2 if solved == "R1" else r1):
        return None, "Enter Vin, R2 and Vout." if solved == "R1" else "Enter Vin, R1 and Vout."
    if vout >= vin or vout == 0:
        return None, "Vout must be less than Vin."
    if solved == "R1":
        return r2 * (vin - vout) / vout, None
    return r1 * vout / (vin - vout), None


def update():
    solved = NAMES[ui.solve_for]
    ui.solved = solved
    result, reason = calculate(solved)
    # the result stays when the user solves for another value
    if result is not None:
        values[solved] = result
    for name in NAMES:
        if name == solved and result is None:
            text = "—"
        else:
            text = fmt(values[name], UNITS[name])
        setattr(ui, name.lower(), text)
    ui.status = reason or ""


def make_input(name):
    def input_value():
        if name == NAMES[ui.solve_for]:
            return
        low, high = RANGES[name]
        default = values[name] if values[name] is not None else (1 if UNITS[name] == "V" else 1e3)
        value = bb3.gui.input_number(name, low, high, value=default, unit=UNITS[name])
        if value is not None:
            values[name] = value
            update()

    return input_value


for name in NAMES:
    ui.on_action(f"input_{name.lower()}")(make_input(name))


@ui.on_change("solve_for")
def solve_for_changed(value):
    update()


@ui.on_action("exit")
def exit_script():
    ui.close()


ui.solve_for = NAMES.index("Vout")
update()
bb3.run()
