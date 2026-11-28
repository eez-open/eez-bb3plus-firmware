#
# EEZ BB3+ Python package (bb3)
#
# MIT License
# Copyright 2026 Envox d.o.o.
# Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
# The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
# THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#

"""Python scripts for the EEZ BB3+.

    import bb3

    bb3.scpi("INST CH1")
    bb3.scpi("VOLT 5")
    bb3.scpi("OUTP ON")
    try:
        for _ in range(10):
            print(bb3.scpi("MEAS:VOLT?"))    # 4.998
            bb3.sleep(0.5)
    finally:
        bb3.scpi("OUTP OFF")

The GUI of the script (a "BB3+ Script" project of EEZ Studio): bb3.gui.

BB3+ runs a script with SCRipt:RUN, from the Scripts page or as the auto
start script. The stop (SCRipt:STOP, Stop on the Scripts page) raises
KeyboardInterrupt in the script, and
its cleanup code (finally) can still use bb3.scpi(); 2 s after the stop BB3+
ends the script. print() and sys.stderr go to the debug log of BB3+.

The same script also runs on a PC, connected to the SCPI port of BB3+ or the
simulator: bb3.connect("host") or "host:port", or the environment variable
BB3_ADDRESS (localhost if neither).
"""

from . import _connection, gui
from ._common import ScpiError, convert_response

ScpiError.__module__ = "bb3"

__all__ = ["scpi", "sleep", "run", "log", "connect", "gui", "ScpiError"]


def scpi(message, raw=False):
    """Executes a SCPI program message: a command, a query, or several
    separated by ';'.

    Returns None if the message has no response, otherwise the response
    converted: an int, a float, a quoted string without its quotes, or the
    response text as it is (a list, e.g. '1.0,2.0'). raw=True: always the
    response text ('' if none).

    A SCPI error raises ScpiError, with the first error of the message; the
    errors are then no longer in the error queue (SYSTem:ERRor?)."""
    error, text, response = _connection.get().scpi(message)
    if error != 0:
        raise ScpiError(error, text, message)
    return response if raw else convert_response(response)


def sleep(seconds):
    """Waits. A stop of the script raises KeyboardInterrupt, also during
    bb3.sleep(). (In a thread other than the main one, bb3.sleep() isn't
    ended by the stop.)"""
    _connection.get().sleep(seconds)


def run():
    """Runs the handlers of the GUI (bb3.gui) until the GUI is closed;
    without a GUI until the script is stopped, which raises
    KeyboardInterrupt."""
    _connection.get().run()


def log(message, severity="info"):
    """A message in the debug log of BB3+: severity "info", "warning" or
    "error"."""
    if severity not in ("info", "warning", "error"):
        raise ValueError(f"unknown severity: {severity}")
    _connection.get().log(str(message), severity)


def connect(address=None):
    """Connects a script run on a PC to the SCPI port of BB3+: "host" or
    "host:port" (port 5025 if not given); None: BB3_ADDRESS, or localhost.
    Does nothing in a script BB3+ runs."""
    _connection.connect_tcp(address)
