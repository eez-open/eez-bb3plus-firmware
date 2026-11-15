#
# EEZ BB3+ example script (scripts/demo-py-script)
#
# MIT License
# Copyright 2026 Envox d.o.o.
# Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
# The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
# THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#

# Voltage ramp: the example Python script of BB3+ (see README.md).
#
# Steps the voltage of channel 1 of the module in slot 1 (a power supply, e.g.
# the Demo PSU of the simulator or a DCP405+) from one value to another and
# shows the measured voltage. The GUI is demo-py-script.res, which EEZ Studio
# builds from demo-py-script.eez-project. The script serves the variables of the
# GUI and handles its actions (Start, Stop, Exit).

import time

import bb3

ui = bb3.gui.open("demo-py-script.res")

# the values the GUI starts with
ui.module = bb3.scpi("SYST:SLOT:MOD? 1") or "-"
ui.u_from = 1.0
ui.u_to = 10.0
ui.steps = 9
ui.step_time = 0.5
ui.state = "Ready"

# The commands of the script go to channel 1. The script has its own SCPI
# context: the channel other clients have selected doesn't change.
bb3.scpi("INST CH1")

# the voltages of the ramp still to be set, the number of steps and when the
# next step is due (time.monotonic())
ramp = []
ramp_steps = 0
next_step_time = 0.0


def output_on():
    return bb3.scpi("OUTP?") == 1


# the user touched Start
@ui.on_action("start")
def start():
    global ramp, ramp_steps, next_step_time
    if ramp:
        return
    u_from, u_to, steps = ui.u_from, ui.u_to, ui.steps
    # a dialog of BB3+; the script waits for the answer
    if not output_on() and not bb3.gui.confirm(f"Turn the output on and ramp from {u_from:.2f} V to {u_to:.2f} V?"):
        return
    try:
        bb3.scpi(f"VOLT {u_from:.2f}")
        bb3.scpi("OUTP ON")
    except bb3.ScpiError as error:
        bb3.gui.error(error.text or str(error))
        return
    ramp = [u_from + (u_to - u_from) * step / steps for step in range(1, steps + 1)]
    ramp_steps = steps
    next_step_time = time.monotonic() + ui.step_time
    ui.state = f"Step 0 of {steps}"


# the user touched Stop
@ui.on_action("stop")
def stop():
    global ramp
    if ramp:
        ramp = []
        ui.state = "Stopped"


# the user touched Exit
@ui.on_action("exit")
def exit_script():
    ui.close()


# the user switched the output on or off
@ui.on_change("output")
def output_changed(on):
    bb3.scpi("OUTP ON" if on else "OUTP OFF")
    if not on:
        stop()


def next_step():
    global ramp, next_step_time
    voltage = ramp.pop(0)
    try:
        bb3.scpi(f"VOLT {voltage:.2f}")
    except bb3.ScpiError as error:
        # e.g. above the voltage limit of the channel
        ramp = []
        ui.state = "Failed"
        bb3.gui.error(f"{voltage:.2f} V: {error.text or error}")
        return
    print(f"step {ramp_steps - len(ramp)}: {voltage:.2f} V")   # the debug log of BB3+
    if ramp:
        ui.state = f"Step {ramp_steps - len(ramp)} of {ramp_steps}"
        next_step_time += ui.step_time
    else:
        ui.state = "Done"
        bb3.gui.message("The ramp is done")


try:
    # until Exit (the ramp goes on while the GUI is in the background)
    while ui.is_open:
        ui.u_mon = float(bb3.scpi("MEAS:VOLT?"))
        ui.output = output_on()
        if ramp and time.monotonic() >= next_step_time:
            next_step()
        # the handlers above run while the script waits here
        bb3.sleep(0.1)
finally:
    # Runs also after a stop (SCRipt:STOP, Stop on the Scripts page), which raises
    # KeyboardInterrupt in the script.
    bb3.scpi("OUTP OFF")
