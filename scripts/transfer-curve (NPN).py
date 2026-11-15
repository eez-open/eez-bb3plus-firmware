#
# EEZ BB3+ script: transfer-curve (NPN)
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

# Plots the current transfer characteristic of an NPN transistor (Ic over
# Ube) into the recording /Recordings/<name>-transfer.dlog. Channel 1 drives
# the base (B-E), channel 2 the collector (C-E), common ground; both need a
# DCP405+. The settings of BB3+ are saved into profile 10 and restored at the
# end.

import time

import bb3

TIME_STEP = 0.015

# CH1 B-E
IB = 3e-3
UBE_MIN = 0.0
UBE_MAX = 1.2
NUM_UBE_STEPS = 400

# CH2 C-E
IC_MAX = 200e-3
UCE = 5


def channel_model(channel):
    try:
        return bb3.scpi(f"SYST:CHAN:MOD? CH{channel}")
    except bb3.ScpiError:
        return ""


def measure(device_name):
    ube_step = (UBE_MAX - UBE_MIN) / NUM_UBE_STEPS
    recording = f"/Recordings/{device_name}-transfer.dlog"
    try:
        bb3.scpi("*SAV 10")
        bb3.scpi("MEM:STAT:FREE ON")

        bb3.scpi("INST:COUP:TRAC CGND")

        bb3.scpi("INST CH1")
        bb3.scpi("OUTP 0")
        bb3.scpi(f"CURR {IB:g}")
        bb3.scpi("VOLT 0")
        bb3.scpi("SENS:CURR:RANG 0.05")

        bb3.scpi("INST CH2")
        bb3.scpi("OUTP 0")
        bb3.scpi(f"VOLT {UCE:g}")
        bb3.scpi(f"CURR {IC_MAX:g}")
        bb3.scpi("SENS:CURR:RANG BEST")

        bb3.scpi("SENS:DLOG:CLE")
        bb3.scpi(f'SENS:DLOG:TRAC:REM "NPN transfer curve for {device_name}"')
        bb3.scpi("SENS:DLOG:TRAC:X:UNIT VOLT")
        bb3.scpi(f"SENS:DLOG:TRAC:X:RANG:MIN {UBE_MIN + ube_step:g}")
        bb3.scpi(f"SENS:DLOG:TRAC:X:RANG:MAX {UBE_MAX:g}")
        bb3.scpi(f"SENS:DLOG:TRAC:X:STEP {ube_step:g}")
        bb3.scpi("SENS:DLOG:TRAC:X:SCAL LIN")
        bb3.scpi('SENS:DLOG:TRAC:X:LAB "Ube"')
        bb3.scpi("SENS:DLOG:TRAC:Y1:UNIT AMPER")
        bb3.scpi("SENS:DLOG:TRAC:Y1:RANG:MIN 0")
        bb3.scpi(f"SENS:DLOG:TRAC:Y1:RANG:MAX {IC_MAX * 1.1:g}")
        bb3.scpi('SENS:DLOG:TRAC:Y1:LAB "Ic"')
        bb3.scpi(f'INIT:DLOG:TRAC "{recording}"')

        bb3.scpi("INST CH1")
        bb3.scpi("OUTP 1")
        bb3.scpi("INST CH2")
        bb3.scpi("OUTP 1")

        bb3.scpi("DISP:DLOG")

        t = time.monotonic()
        for step in range(NUM_UBE_STEPS):
            ube = UBE_MIN + (step + 1) * ube_step
            bb3.scpi(f"INST CH1;VOLT {ube:.4f}")
            t += TIME_STEP
            delay = t - time.monotonic()
            if delay > 0:
                bb3.sleep(delay)
            try:
                bb3.scpi("SENS:DLOG:TRAC " + bb3.scpi("MEAS:CURR? CH2", raw=True))
            except bb3.ScpiError:
                # the user stopped the recording
                break
    finally:
        bb3.scpi("ABOR:DLOG")
        bb3.scpi("*RCL 10")
        bb3.scpi("MEM:STAT:FREE OFF")


if bb3.scpi("SYST:CHAN:COUN?") >= 2 and channel_model(1).startswith("DCP405") and channel_model(2).startswith("DCP405"):
    name = bb3.gui.input_text("Device name", "", 1, 20)
    if name is not None:
        measure(name)
else:
    bb3.gui.error("Needs a DCP405+ on channel 1 and on channel 2")
