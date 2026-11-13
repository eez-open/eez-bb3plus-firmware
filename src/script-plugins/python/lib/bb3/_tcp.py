#
# EEZ BB3+ Python package (bb3)
#
# MIT License
# Copyright 2026 Envox d.o.o.
# Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
# The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
# THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#

# The connection of a script run on a PC (for development): the SCPI port of
# BB3+ or the simulator. Each message is followed by *OPC?, so the end of its
# output is known. BB3+ writes the errors of the connection's context as
# lines "**ERROR [<date time>]: <code>,"<text>"".
#
# Not the same as in BB3+: no GUI (later), print() and bb3.log() go to the
# console, a stop is Ctrl+C.

import os
import re
import socket
import sys
import time

from . import _common

DEFAULT_PORT = 5025

# for the connection and for each response
TIMEOUT = 30.0

ERROR_LINE = re.compile(r'^\*\*ERROR(?: \[[^\]]*\])?: (-?\d+),"(.*)"$')


class TcpConnection:
    def __init__(self, address):
        address = address or os.environ.get("BB3_ADDRESS") or "localhost"
        host, port = address, DEFAULT_PORT
        if address.count(":") == 1:
            host, port = address.split(":")
            port = int(port)
        self._address = (host, port)
        self._socket = None
        self._buffer = b""
        self._connect()

    def close(self):
        if self._socket is not None:
            self._socket.close()
            self._socket = None
        self._buffer = b""

    def scpi(self, message):
        if self._socket is None:
            self._connect()
        try:
            errors, response = self._execute(message, _common.is_query(message))
            if not errors:
                return 0, None, response
            # Empty the error queue, as in BB3+. The text of the queue has
            # more than the error line (the header: "Undefined
            # header;FOO:BAR").
            text = errors[0][1]
            for index in range(_common.MAX_ERRORS):
                _, answer = self._execute("SYST:ERR?", True)
                code, queue_text = _common.parse_error(answer)
                if not code:
                    break
                if index == 0 and code == errors[0][0]:
                    text = queue_text
            return errors[0][0], text, response
        except BaseException:
            # an exchange cut in the middle (Ctrl+C, timeout): the next call
            # connects again
            self.close()
            raise

    def sleep(self, seconds):
        time.sleep(max(0.0, seconds))

    def run(self):
        while True:
            time.sleep(3600)

    def log(self, message, severity):
        print(f"{severity}: {message}", file=sys.stderr)

    def gui_open(self, path):
        raise NotImplementedError("the GUI needs a script that BB3+ runs")

    def wait_event(self, timeout):
        raise NotImplementedError("the GUI needs a script that BB3+ runs")

    def gui_message(self, severity, text):
        raise NotImplementedError("the dialogs need a script that BB3+ runs")

    def gui_dialog(self, message):
        raise NotImplementedError("the dialogs need a script that BB3+ runs")

    def _connect(self):
        self._socket = socket.create_connection(self._address, timeout=TIMEOUT)
        self._socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._buffer = b""

    def _readline(self):
        while b"\n" not in self._buffer:
            data = self._socket.recv(65536)
            if not data:
                raise ConnectionError(f"{self._address[0]}:{self._address[1]} closed the connection")
            self._buffer += data
        line, self._buffer = self._buffer.split(b"\n", 1)
        return line.decode("utf-8", "replace").rstrip("\r")

    # -> ([(code, text), ...], response)
    def _execute(self, message, query):
        self._socket.sendall((message + "\n*OPC?\n").encode("utf-8"))
        errors = []
        data = []
        error_seen_at = None
        while True:
            line = self._readline()
            match = ERROR_LINE.match(line)
            if match:
                errors.append((int(match.group(1)), match.group(2)))
                error_seen_at = len(data)
                continue
            if line.startswith("**"):
                # other notices
                continue
            data.append(line)
            # *OPC? answers last: after an error, the next line is its answer
            if error_seen_at is not None and len(data) > error_seen_at:
                break
            if len(data) == (2 if query else 1):
                break
        return errors, data[0] if query and len(data) == 2 else ""
