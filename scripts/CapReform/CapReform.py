#
# EEZ BB3+ script: CapReform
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

# Reforms an electrolytic capacitor on channel 1: the voltage rises to 25 %,
# 60 % and 100 % of the capacitor voltage in three equal parts of the reform
# time, the current limited to the charge current. The voltage and the
# current go into the recording /Recordings/ReformCap.dlog. The capacitor is
# discharged before and after. With a DCP405+ on channel 1 and on channel 2
# the channels are coupled in series (up to 80 V). The settings of BB3+ are
# saved into profile 10 at the start and restored at the end.

import time

import bb3

RECORDING = "/Recordings/ReformCap.dlog"
TIME_STEP = 0.05  # the measurement interval in seconds; longer: a smaller recording
STEPS = [0.25, 0.60, 1.00]  # the voltage in each third of the reform time
DISCHARGED = 0.5  # V


def channel_model(channel):
    try:
        return bb3.scpi(f"SYST:CHAN:MOD? CH{channel}")
    except bb3.ScpiError:
        return ""


ui = bb3.gui.open("CapReform.res")

# the settings of BB3+, restored at the end
bb3.scpi("*SAV 10")
bb3.scpi("MEM:STAT:FREE ON")
bb3.scpi("*RST")

stop_requested = False


@ui.on_action("input_cap_voltage")
def input_cap_voltage():
    value = bb3.gui.input_number("Capacitor voltage", 1, module_max_voltage, value=ui.cap_voltage, unit="V")
    if value is not None:
        ui.cap_voltage = value


@ui.on_action("view_recording")
def view_recording():
    bb3.scpi(f'DISP:DLOG "{RECORDING}"')


@ui.on_action("stop")
def stop():
    global stop_requested
    stop_requested = True


def measure():
    return float(bb3.scpi("MEAS:VOLT?")), float(bb3.scpi("MEAS:CURR?"))


def discharge():
    """Discharges the capacitor through the output at 0 V (the down
    programmer sinks the current)."""
    ui.state = "Discharging"
    bb3.scpi("VOLT 0")
    bb3.scpi("CURR 0.1")
    ovp = bb3.scpi("VOLT:PROT:STAT?") == 1
    if ovp:
        bb3.scpi("VOLT:PROT:STAT OFF")
    bb3.scpi("OUTP 1")
    try:
        bb3.sleep(1)
        while True:
            u_mon, i_mon = measure()
            ui.u_mon, ui.i_mon = u_mon, i_mon
            if u_mon <= DISCHARGED:
                break
            bb3.sleep(0.1)
    finally:
        bb3.scpi("OUTP 0")
        if ovp:
            bb3.scpi("VOLT:PROT:STAT ON")


def reform(cap_voltage, charge_current, reform_time):
    """Returns True when the reform time is over, False after Stop."""
    if not series:
        # coupled channels keep the range BEST
        bb3.scpi("SENS:CURR:RANG BEST")
    bb3.scpi("VOLT 0")
    bb3.scpi(f"CURR {charge_current:g}")

    bb3.scpi("SENS:DLOG:CLE")
    bb3.scpi(f'SENS:DLOG:TRAC:REM "Icharge = {charge_current:g}"')
    bb3.scpi("SENS:DLOG:TRAC:X:UNIT SECOND")
    bb3.scpi(f"SENS:DLOG:TRAC:X:STEP {TIME_STEP:g}")
    bb3.scpi(f"SENS:DLOG:TRAC:X:RANG:MAX {reform_time:g}")
    bb3.scpi('SENS:DLOG:TRAC:X:LAB "Time"')
    bb3.scpi("SENS:DLOG:TRAC:Y1:UNIT VOLT")
    bb3.scpi("SENS:DLOG:TRAC:Y1:RANG:MIN 0")
    bb3.scpi(f"SENS:DLOG:TRAC:Y1:RANG:MAX {cap_voltage * 1.1:g}")
    bb3.scpi('SENS:DLOG:TRAC:Y1:LAB "Vmon"')
    bb3.scpi("SENS:DLOG:TRAC:Y2:UNIT AMPER")
    bb3.scpi("SENS:DLOG:TRAC:Y2:RANG:MIN 0")
    bb3.scpi(f"SENS:DLOG:TRAC:Y2:RANG:MAX {charge_current * 2:g}")
    bb3.scpi('SENS:DLOG:TRAC:Y2:LAB "Imon"')
    bb3.scpi(f'INIT:DLOG:TRAC "{RECORDING}"')
    ui.has_recording = True

    bb3.scpi("OUTP 1")

    start_time = time.monotonic()
    t = start_time
    try:
        while True:
            # measure first, as close as possible to the time of the step
            u_mon, i_mon = measure()
            elapsed = time.monotonic() - start_time
            if elapsed >= reform_time:
                return True
            third = min(int(3 * elapsed / reform_time), 2)
            bb3.scpi(f"VOLT {STEPS[third] * cap_voltage:.4f}")
            try:
                bb3.scpi(f"SENS:DLOG:TRAC {u_mon:g},{i_mon:g}")
            except bb3.ScpiError:
                # the user stopped the recording
                return False

            ui.u_mon, ui.i_mon = u_mon, i_mon
            ui.progress = int(100 * elapsed / reform_time)
            ui.state = f"Reforming: {STEPS[third] * 100:.0f} %, {reform_time - elapsed:.0f} s left"

            t += TIME_STEP
            delay = t - time.monotonic()
            # the handlers (Stop) run while the script waits
            bb3.sleep(max(delay, 0.001))
            if stop_requested:
                return False
    finally:
        bb3.scpi("OUTP 0")
        bb3.scpi("ABOR:DLOG")


@ui.on_action("start")
def start():
    global stop_requested
    stop_requested = False
    ui.running = True
    ui.progress = 0
    result = "Stopped"
    try:
        bb3.scpi("OUTP:PROT:CLE")
        discharge()
        if not stop_requested:
            if reform(ui.cap_voltage, ui.charge_current, ui.reform_time):
                ui.progress = 100
                result = "Done"
        discharge()
    except bb3.ScpiError as error:
        result = f"{error.command}: {error.text}"
    finally:
        ui.running = False
    ui.state = result


@ui.on_action("exit")
def exit_script():
    ui.close()


try:
    series = bb3.scpi("SYST:CHAN:COUN?") >= 2 and channel_model(1).startswith("DCP405") and channel_model(2).startswith("DCP405")
    bb3.scpi("INST:COUP:TRAC " + ("SER" if series else "NONE"))
    ui.series = series
    bb3.scpi("INST CH1")
    bb3.scpi("OUTP 0")
    module_max_voltage = float(bb3.scpi("VOLT? MAX"))

    ui.cap_voltage = min(25.0, module_max_voltage)
    ui.charge_current = 0.0001
    ui.reform_time = 20.0
    ui.state = "Connect the capacitor."

    bb3.run()
finally:
    bb3.scpi("OUTP 0")
    bb3.scpi("*RCL 10")
    bb3.scpi("MEM:STAT:FREE OFF")
