#
# EEZ BB3+ script: Curve Tracer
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

# Plots the output characteristics of a BJT (Ic over Uce for several base
# currents) or a MOSFET (Id over Uds for several gate voltages) into a
# recording (/Recordings/<name>.dlog). Needs a DCP405+ on channel 1 (base or
# gate) and on channel 2 (collector or drain), wired as the picture shows.
# The settings of BB3+ are saved into profile 10 and restored at the end.

import math
import time

import bb3

NPN, PNP, N_CH, P_CH = range(4)

# BJT: the base currents, the number of steps of Uce, the time of one point
IB = [50e-6, 100e-6, 150e-6, 200e-6, 250e-6, 300e-6, 350e-6, 400e-6]
UBE = 10.0
UCE_MIN = 0.1
BJT_STEPS = 400
BJT_TIME_ON = 0.030

# MOSFET: the gate voltages, the gate current limit, the steps of Uds (on a
# logarithmic scale), the time of one point and the time the gate is off
UGS = [3.5, 4, 4.5, 5, 5.5, 6]
IG = 5.0
UDS_MIN = 0.1
MOSFET_STEPS = 400
MOSFET_TIME_ON = 0.015
MOSFET_TIME_OFF = 0.006


def channel_model(channel):
    try:
        return bb3.scpi(f"SYST:CHAN:MOD? CH{channel}")
    except bb3.ScpiError:
        return ""


if bb3.scpi("SYST:CHAN:COUN?") < 2 or not (channel_model(1).startswith("DCP405") and channel_model(2).startswith("DCP405")):
    bb3.gui.error("Curve Tracer needs a DCP405+ on channel 1 and on channel 2")
    raise SystemExit

ui = bb3.gui.open("Curve Tracer.res")

ui.device_type = NPN
ui.device_name = "Not set"
ui.uce_max = 15.0
ui.ic_max = 0.2
ui.uds_max = 15.0
ui.id_max = 2.0
ui.state = "Enter the name of the device."

device_name = None
recording = None
stop_requested = False


class Stopped(Exception):
    """The user stopped the measurement or the recording."""


@ui.on_action("input_device_name")
def input_device_name():
    global device_name
    value = bb3.gui.input_text("Device name", device_name or "", 1, 20)
    if value is not None:
        device_name = value
        ui.device_name = value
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


def wait_until(t):
    """Waits until the time t (time.monotonic()); the handlers (Stop) run
    meanwhile."""
    delay = t - time.monotonic()
    if delay > 0:
        bb3.sleep(delay)
    if stop_requested:
        raise Stopped


def trace_data(values):
    try:
        bb3.scpi("SENS:DLOG:TRAC " + ",".join(f"{value:g}" for value in values))
    except bb3.ScpiError:
        # the user stopped the recording
        raise Stopped


def init_recording(remark, x_label, y_label, y_max, y_labels, x_range, x_step, x_log, y_log):
    bb3.scpi("SENS:DLOG:CLE")
    bb3.scpi(f'SENS:DLOG:TRAC:REM "{remark}"')
    bb3.scpi("SENS:DLOG:TRAC:X:UNIT VOLT")
    bb3.scpi(f"SENS:DLOG:TRAC:X:RANG:MIN {x_range[0]:g}")
    bb3.scpi(f"SENS:DLOG:TRAC:X:RANG:MAX {x_range[1]:g}")
    bb3.scpi(f"SENS:DLOG:TRAC:X:STEP {x_step:g}")
    bb3.scpi("SENS:DLOG:TRAC:X:SCAL " + ("LOG" if x_log else "LIN"))
    bb3.scpi(f'SENS:DLOG:TRAC:X:LAB "{x_label}"')
    # the default Y axis, then a column per curve (a copy of it)
    bb3.scpi("SENS:DLOG:TRAC:Y:UNIT AMPER")
    bb3.scpi("SENS:DLOG:TRAC:Y:RANG:MIN 0")
    bb3.scpi(f"SENS:DLOG:TRAC:Y:RANG:MAX {y_max:g}")
    bb3.scpi(f'SENS:DLOG:TRAC:Y:LAB "{y_label}"')
    bb3.scpi("SENS:DLOG:TRAC:Y:SCAL " + ("LOG" if y_log else "LIN"))
    for index, label in enumerate(y_labels):
        bb3.scpi(f'SENS:DLOG:TRAC:Y{index + 1}:LAB "{label}"')
    bb3.scpi(f'INIT:DLOG:TRAC "{recording}"')


def outputs_on():
    bb3.scpi("INST CH1")
    bb3.scpi("OUTP 1")
    bb3.scpi("INST CH2")
    bb3.scpi("OUTP 1")
    # the curves while they are recorded
    bb3.scpi("DISP:DLOG")


def measure_bjt(npn):
    u_max, i_max = ui.uce_max, ui.ic_max
    u_step = (u_max - UCE_MIN) / BJT_STEPS

    # CH1 B-E: the base current; CH2 C-E: Uce. NPN: common ground.
    bb3.scpi("INST:COUP:TRAC " + ("CGND" if npn else "NONE"))
    bb3.scpi("INST CH1")
    bb3.scpi("OUTP 0")
    bb3.scpi(f"VOLT {UBE:g}")
    bb3.scpi("CURR 0")
    bb3.scpi("SENS:CURR:RANG 0.05")
    bb3.scpi("INST CH2")
    bb3.scpi("OUTP 0")
    bb3.scpi("VOLT 0")
    bb3.scpi(f"CURR {i_max:g}")
    bb3.scpi("SENS:CURR:RANG BEST")

    init_recording(
        f"Device name = {device_name}; Uce,max = {u_max:g}; Ic,max = {i_max:g}",
        "Uce",
        "Ic",
        i_max * 1.1,
        [f"Ib={ib * 1e6:g}uA" for ib in IB],
        (UCE_MIN, u_max),
        u_step,
        False,
        False,
    )
    outputs_on()

    t = time.monotonic()
    for step in range(BJT_STEPS):
        bb3.scpi(f"INST CH2;VOLT {UCE_MIN + step * u_step:.4f}")
        currents = []
        for ib in IB:
            bb3.scpi(f"INST CH1;CURR {ib:g}")
            t += BJT_TIME_ON
            wait_until(t)
            currents.append(float(bb3.scpi("MEAS:CURR? CH2")))
        trace_data(currents)
        ui.state = f"Measuring: {step + 1} of {BJT_STEPS}"


def measure_mosfet(n_channel):
    u_max, i_max = ui.uds_max, ui.id_max
    log_min = math.log10(UDS_MIN)
    log_max = math.log10(u_max)
    log_step = (log_max - log_min) / (MOSFET_STEPS - 1)

    # CH1 G-S: the gate voltage; CH2 D-S: Uds. N-channel: common ground.
    bb3.scpi("INST:COUP:TRAC " + ("CGND" if n_channel else "NONE"))
    bb3.scpi("INST CH1")
    bb3.scpi("OUTP 0")
    bb3.scpi("VOLT 0")
    bb3.scpi(f"CURR {IG:g}")
    bb3.scpi("INST CH2")
    bb3.scpi("OUTP 0")
    bb3.scpi("VOLT 0")
    bb3.scpi(f"CURR {i_max:g}")

    init_recording(
        f"Device name = {device_name}; Uds,max = {u_max:g}; Id,max = {i_max:g}",
        "Uds",
        "Id",
        i_max * 1.1,
        [f"Ugs={ugs:g}V" for ugs in UGS],
        (log_min, log_max),
        log_step,
        True,
        True,
    )
    outputs_on()

    t = time.monotonic()
    for step in range(MOSFET_STEPS):
        bb3.scpi(f"INST CH2;VOLT {10 ** (log_min + step * log_step):.4f}")
        currents = []
        for ugs in UGS:
            bb3.scpi(f"INST CH1;VOLT {ugs:g}")
            t += MOSFET_TIME_ON
            wait_until(t)
            currents.append(float(bb3.scpi("MEAS:CURR? CH2")))
            bb3.scpi("INST CH1;VOLT 0")
            t += MOSFET_TIME_OFF
            wait_until(t)
        trace_data(currents)
        ui.state = f"Measuring: {step + 1} of {MOSFET_STEPS}"


@ui.on_action("start")
def start():
    global recording, stop_requested
    if device_name is None:
        bb3.gui.error("Enter the name of the device")
        return

    recording = f"/Recordings/{device_name}.dlog"
    stop_requested = False
    ui.running = True
    ui.state = "Measuring"
    device_type = ui.device_type
    done = False
    try:
        # the settings of BB3+, restored at the end
        bb3.scpi("*SAV 10")
        bb3.scpi("MEM:STAT:FREE ON")
        if device_type in (NPN, PNP):
            measure_bjt(device_type == NPN)
        else:
            measure_mosfet(device_type == N_CH)
        done = True
    except Stopped:
        pass
    except bb3.ScpiError as error:
        bb3.gui.error(f"{error.command}: {error.text}")
    finally:
        bb3.scpi("ABOR:DLOG")
        bb3.scpi("*RCL 10")
        bb3.scpi("MEM:STAT:FREE OFF")
        ui.running = False

    ui.has_recording = True
    ui.state = f"Recorded: {recording}" if done else f"Stopped, recorded: {recording}"


@ui.on_action("exit")
def exit_script():
    ui.close()


bb3.run()
