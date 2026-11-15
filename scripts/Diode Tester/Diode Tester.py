#
# EEZ BB3+ script: Diode Tester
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

# Finds the reverse breakdown voltage of a diode: the voltage of channel 1
# rises in steps until the current reaches 10 mA. The current at each step
# goes into a recording (/Recordings/<name>.dlog). With a DCP405+ on channel
# 1 and on channel 2 the channels are coupled in series (up to 80 V). The
# settings of BB3+ are saved into profile 10 and restored at the end.

import time

import bb3

I_SET = 0.01
TIME_STEP = 0.020


def channel_model(channel):
    try:
        return bb3.scpi(f"SYST:CHAN:MOD? CH{channel}")
    except bb3.ScpiError:
        return ""


ui = bb3.gui.open("Diode Tester.res")

ui.series = bb3.scpi("SYST:CHAN:COUN?") >= 2 and channel_model(1).startswith("DCP405") and channel_model(2).startswith("DCP405")
ui.diode_name = "Not set"
ui.u_step = 0.1
ui.state = "Enter the name of the diode."

diode_name = None
recording = None
stop_requested = False


class Stopped(Exception):
    """The user stopped the measurement or the recording."""


@ui.on_action("input_diode_name")
def input_diode_name():
    global diode_name
    value = bb3.gui.input_text("Diode name", diode_name or "", 1, 20)
    if value is not None:
        diode_name = value
        ui.diode_name = value
        ui.can_start = True
        ui.state = "Ready"


@ui.on_action("view_recording")
def view_recording():
    if recording:
        bb3.scpi(f'DISP:DLOG "{recording}"')


@ui.on_action("stop")
def stop():
    global stop_requested
    stop_requested = True


def measure(u_step):
    """The breakdown voltage, None if the current didn't reach I_SET."""
    bb3.scpi("INST:COUP:TRAC " + ("SER" if ui.series else "NONE"))
    bb3.scpi("INST CH1")
    u_max = float(bb3.scpi("VOLT? MAX"))
    bb3.scpi("OUTP 0")
    if not ui.series:
        # coupled channels keep the range BEST
        bb3.scpi("SENS:CURR:RANG LOW")
    bb3.scpi("VOLT 0")
    bb3.scpi(f"CURR {I_SET:g}")

    bb3.scpi("SENS:DLOG:CLE")
    bb3.scpi(f'SENS:DLOG:TRAC:REM "Diode name = {diode_name}; U step = {u_step:g}"')
    bb3.scpi("SENS:DLOG:TRAC:X:UNIT VOLT")
    bb3.scpi(f"SENS:DLOG:TRAC:X:STEP {u_step:g}")
    bb3.scpi(f"SENS:DLOG:TRAC:X:RANG:MAX {u_max:g}")
    bb3.scpi('SENS:DLOG:TRAC:X:LAB "Uset"')
    bb3.scpi("SENS:DLOG:TRAC:Y1:UNIT AMPER")
    bb3.scpi("SENS:DLOG:TRAC:Y1:RANG:MIN 0")
    bb3.scpi(f"SENS:DLOG:TRAC:Y1:RANG:MAX {I_SET:g}")
    bb3.scpi('SENS:DLOG:TRAC:Y1:LAB "Imon"')
    bb3.scpi(f'INIT:DLOG:TRAC "{recording}"')

    bb3.scpi("OUTP 1")
    # the curve while it is recorded
    bb3.scpi("DISP:DLOG")

    t = time.monotonic()
    step = 0
    while True:
        u_set = step * u_step
        if u_set > u_max:
            return None
        bb3.scpi(f"VOLT {u_set:.4f}")
        t += TIME_STEP
        delay = t - time.monotonic()
        if delay > 0:
            bb3.sleep(delay)
        if stop_requested:
            raise Stopped
        i_mon = float(bb3.scpi("MEAS:CURR?"))
        try:
            bb3.scpi(f"SENS:DLOG:TRAC {i_mon:g}")
        except bb3.ScpiError:
            # the user stopped the recording
            raise Stopped
        if i_mon >= I_SET:
            return u_set
        ui.state = f"Measuring: {u_set:.2f} V"
        step += 1


@ui.on_action("start")
def start():
    global recording, stop_requested
    if diode_name is None:
        bb3.gui.error("Enter the name of the diode")
        return

    recording = f"/Recordings/{diode_name}.dlog"
    stop_requested = False
    ui.running = True
    ui.state = "Measuring"
    result = "Stopped"
    try:
        # the settings of BB3+, restored at the end
        bb3.scpi("*SAV 10")
        bb3.scpi("MEM:STAT:FREE ON")
        u_breakdown = measure(ui.u_step)
        if u_breakdown is None:
            result = "Breakdown voltage not found"
        else:
            result = f"Breakdown voltage: {u_breakdown:.2f} V"
    except Stopped:
        result = "Stopped, breakdown voltage not found"
    except bb3.ScpiError as error:
        result = f"{error.command}: {error.text}"
    finally:
        bb3.scpi("ABOR:DLOG")
        bb3.scpi("*RCL 10")
        bb3.scpi("MEM:STAT:FREE OFF")
        ui.running = False

    ui.has_recording = True
    ui.state = result
    bb3.gui.message(result)


@ui.on_action("exit")
def exit_script():
    ui.close()


bb3.run()
