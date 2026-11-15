#
# EEZ BB3+ script: Op-Amp Calculator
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

# Calculates the values of an op-amp as an inverting, a non-inverting or a
# differential amplifier: one value from the others. Solve for selects the
# value that is calculated.

import bb3

ui = bb3.gui.open("Op-Amp Calculator.res")

# the values of each type, in the order of Solve for, and how each one is
# calculated from the others (v: the values)
TYPES = [
    # non-inverting: R1 from the output to -, R2 from - to ground
    {
        "Vin": lambda v: v["Vout"] * v["R2"] / (v["R1"] + v["R2"]),
        "R1": lambda v: v["R2"] * (v["Vout"] - v["Vin"]) / v["Vin"],
        "R2": lambda v: v["R1"] * v["Vin"] / (v["Vout"] - v["Vin"]),
        "Vout": lambda v: v["Vin"] * (1 + v["R1"] / v["R2"]),
    },
    # inverting: R2 from the input to -, R1 from the output to -
    {
        "Vin": lambda v: -v["Vout"] * v["R2"] / v["R1"],
        "R1": lambda v: -v["R2"] * v["Vout"] / v["Vin"],
        "R2": lambda v: -v["R1"] * v["Vin"] / v["Vout"],
        "Vout": lambda v: -v["Vin"] * v["R1"] / v["R2"],
    },
    # differential, simplified: R1 at the inputs, R2 to ground and in the
    # feedback
    {
        "Vin1": lambda v: v["Vout"] * v["R1"] / v["R2"] + v["Vin2"],
        "Vin2": lambda v: v["Vin1"] - v["Vout"] * v["R1"] / v["R2"],
        "R1": lambda v: v["R2"] * (v["Vin1"] - v["Vin2"]) / v["Vout"],
        "R2": lambda v: v["R1"] * v["Vout"] / (v["Vin1"] - v["Vin2"]),
        "Vout": lambda v: v["R2"] / v["R1"] * (v["Vin1"] - v["Vin2"]),
    },
    # differential: R1 and Rg at +, R2 and Rf at -
    {
        "Vin1": lambda v: (v["Vout"] + v["Vin2"] * v["Rf"] / v["R2"]) * ((v["R1"] + v["Rg"]) * v["R2"]) / (v["Rg"] * (v["R2"] + v["Rf"])),
        "Vin2": lambda v: ((v["Vin1"] * v["Rg"] * (v["R2"] + v["Rf"]) / (v["R1"] + v["Rg"])) - v["Vout"] * v["R2"]) / v["Rf"],
        "R1": lambda v: (v["Vin1"] * (v["R2"] + v["Rf"]) * v["Rg"]) / (v["Vout"] * v["R2"] + v["Vin2"] * v["Rf"]) - v["Rg"],
        "R2": lambda v: v["Rf"] * (v["Vin1"] * v["Rg"] - v["Vin2"] * (v["R1"] + v["Rg"])) / (v["Vout"] * (v["R1"] + v["Rg"]) - v["Vin1"] * v["Rg"]),
        "Rf": lambda v: (v["Vout"] * v["R2"] * (v["R1"] + v["Rg"]) - v["Vin1"] * v["R2"] * v["Rg"]) / (v["Vin1"] * v["Rg"] - v["Vin2"] * (v["R1"] + v["Rg"])),
        "Rg": lambda v: (lambda x: v["R1"] * x / (1 - x))((v["Vout"] * v["R2"] + v["Vin2"] * v["Rf"]) / (v["Vin1"] * (v["R2"] + v["Rf"]))),
        "Vout": lambda v: -v["Vin2"] * v["Rf"] / v["R2"] + v["Vin1"] * v["Rg"] / (v["R1"] + v["Rg"]) * (v["R2"] + v["Rf"]) / v["R2"],
    },
]

ALL_NAMES = ["Vin", "Vin1", "Vin2", "R1", "R2", "Rf", "Rg", "Vout"]


def unit_of(name):
    return "V" if name.startswith("V") else "Ω"


# the values the user entered or the script calculated, None until set
values = {name: None for name in ALL_NAMES}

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


def names_of(op_amp_type):
    return list(TYPES[op_amp_type])


def calculate(op_amp_type, solved):
    """(value, None) or (None, the reason)."""
    others = [name for name in names_of(op_amp_type) if name != solved]
    missing = [name for name in others if values[name] is None]
    if missing:
        return None, "Enter " + ", ".join(others[:-1]) + " and " + others[-1] + "."
    try:
        return TYPES[op_amp_type][solved](values), None
    except ZeroDivisionError:
        return None, f"{solved} can't be calculated from these values."


def update():
    op_amp_type = ui.type
    names = names_of(op_amp_type)
    # Solve for keeps its value when the type has fewer values
    if ui.solve_for >= len(names):
        ui.solve_for = len(names) - 1
    solved = names[ui.solve_for]
    ui.solved = solved
    result, reason = calculate(op_amp_type, solved)
    # the result stays when the user solves for another value
    if result is not None:
        values[solved] = result
    for name in ALL_NAMES:
        if name == solved and result is None:
            text = "—"
        else:
            text = fmt(values[name], unit_of(name))
        setattr(ui, name.lower(), text)
    ui.status = reason or ""


def make_input(name):
    def input_value():
        if name == ui.solved:
            return
        voltage = unit_of(name) == "V"
        default = values[name] if values[name] is not None else (1 if voltage else 1e3)
        low, high = (-1e6, 1e6) if voltage else (0, 1e15)
        value = bb3.gui.input_number(name, low, high, value=default, unit=unit_of(name))
        if value is not None:
            values[name] = value
            update()

    return input_value


for name in ALL_NAMES:
    ui.on_action(f"input_{name.lower()}")(make_input(name))


@ui.on_change("type")
def type_changed(value):
    # solve for Vout, the last value of every type
    ui.solve_for = len(names_of(value)) - 1
    update()


@ui.on_change("solve_for")
def solve_for_changed(value):
    update()


@ui.on_action("exit")
def exit_script():
    ui.close()


ui.type = 0
ui.solve_for = len(names_of(0)) - 1
update()
bb3.run()
