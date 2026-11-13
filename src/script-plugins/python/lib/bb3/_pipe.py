#
# EEZ BB3+ Python package (bb3)
#
# MIT License
# Copyright 2026 Envox d.o.o.
# Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
# The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
# THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#

# The connection to the Python plugin of BB3+ (script-python.cpp) when BB3+
# runs the script: the messages of the plugin on stdin and stdout, each a
# JSON object after its length (4 bytes, little endian).
#
# The stop. The plugin sends "stop"; the reader thread interrupts the main
# thread with SIGINT, and the script gets KeyboardInterrupt once. Never in
# the middle of a call of the bb3 package (a half sent message): a stop that
# comes during a call is raised when the call returns, or at once by a
# waiting bb3.sleep(). After the KeyboardInterrupt the script can still
# clean up with bb3.scpi() and bb3.sleep(); the plugin kills the process 2 s
# after the stop.
#
# The events of the GUI (change, action, closed) wait in a queue; the main
# thread runs their handlers while it waits in bb3.sleep(), bb3.run() or
# ui.wait_event(), with no call of the package in progress, so a stop
# interrupts a handler too.

import collections
import json
import os
import runpy
import signal
import struct
import sys
import threading
import time
import traceback

from . import _common, _connection, gui

# a line of print() without its end goes to the debug log at this length
MAX_LINE = 4096

# after BB3+ has closed the pipe (it has ended), the process ends at the
# latest after this time
CLOSED_EXIT_DELAY = 2.0


class PipeConnection:
    def __init__(self, fd_in, fd_out):
        self._in = fd_in
        self._out = fd_out
        self._send_lock = threading.Lock()
        self._condition = threading.Condition()
        self._results = {}
        self._next_id = 1
        # BB3+ has closed the pipe
        self._closed = False
        self._stop_requested = False
        self._stop_delivered = False
        # the calls of the bb3 package in progress in the main thread
        self._main_ident = threading.main_thread().ident
        self._depth = 0
        # the GUI: the open one, the events from the reader, the events
        # without a handler (for wait_event)
        self._gui = None
        self._events = collections.deque()
        self._unhandled = collections.deque()
        # the answers of the dialogs, by request
        self._dialog_results = {}

    def start(self):
        signal.signal(signal.SIGINT, self._on_sigint)
        threading.Thread(target=self._reader, name="bb3-pipe", daemon=True).start()

    @property
    def stop_requested(self):
        return self._stop_requested

    def script_ended(self):
        """No KeyboardInterrupt after the script has ended."""
        self._stop_delivered = True

    # ------------------------------------------------------------------------
    # the API

    def scpi(self, message):
        main = self._enter()
        try:
            error, response = self._scpi(message)
            text = None
            if error != 0:
                # the texts from the error queue, which is empty afterwards;
                # it was empty before the message, so the first is its first
                for _ in range(_common.MAX_ERRORS):
                    query_error, answer = self._scpi("SYST:ERR?")
                    code, error_text = _common.parse_error(answer)
                    if query_error != 0 or not code:
                        break
                    if text is None:
                        text = error_text
            return error, text, response
        finally:
            self._exit(main)

    def sleep(self, seconds):
        main = self._enter()
        try:
            self._wait(main, time.monotonic() + max(0.0, seconds))
        finally:
            self._exit(main)

    def run(self):
        main = self._enter()
        try:
            # until the open GUI is closed; without a GUI until the stop
            ui = self._gui
            self._wait(main, None, lambda: ui is not None and not ui.is_open)
            if self._closed:
                raise ConnectionError("BB3+ has closed the connection")
        finally:
            self._exit(main)

    def wait_event(self, timeout):
        main = self._enter()
        try:
            deadline = None if timeout is None else time.monotonic() + max(0.0, timeout)
            return self._wait(main, deadline, unhandled=True)
        finally:
            self._exit(main)

    # Waits until the deadline (None: no deadline), until() is true, a stop
    # (the main thread) or the end of the connection, and runs the handlers
    # of the events meanwhile (the main thread). unhandled: returns the first
    # event without a handler.
    def _wait(self, main, deadline, until=None, unhandled=False):
        while True:
            event = None
            with self._condition:
                while True:
                    if (main and self._stop_pending()) or self._closed or (until and until()):
                        return None
                    if unhandled and self._unhandled:
                        return self._unhandled.popleft()
                    if main and self._events:
                        event = self._events.popleft()
                        break
                    remaining = None if deadline is None else deadline - time.monotonic()
                    if remaining is not None and remaining <= 0:
                        return None
                    self._condition.wait(remaining)
            if not self._handle_event(event):
                if unhandled:
                    return event
                with self._condition:
                    self._unhandled.append(event)

    # runs the handler of the event (the main thread, as no call of the
    # package were in progress); True if there was one
    def _handle_event(self, event):
        ui = self._gui
        if ui is None:
            return False
        depth = self._depth
        self._depth = 0
        try:
            return ui._handle(event)
        finally:
            self._depth = depth

    def log(self, message, severity):
        main = self._enter()
        try:
            self._send({"type": "log", "severity": severity, "message": message})
        finally:
            self._exit(main)

    # the GUI

    def gui_open(self, path):
        path = os.path.abspath(path)
        main = self._enter()
        try:
            result = self._request({"type": "gui_open", "path": path})
            if result["error"] != 0:
                gui.raise_error(result["error"], path)
            with self._condition:
                self._events.clear()
                self._unhandled.clear()
            self._gui = gui.Gui(self, path)
            return self._gui
        finally:
            self._exit(main)

    def gui_set(self, name, value):
        main = self._enter()
        try:
            result = self._request({"type": "gui_set", "name": name, "value": value})
            if result["error"] != 0:
                gui.raise_error(result["error"], name)
        finally:
            self._exit(main)

    def gui_get(self, name):
        main = self._enter()
        try:
            result = self._request({"type": "gui_get", "name": name})
            if result["error"] != 0:
                gui.raise_error(result["error"], name)
            return result.get("value")
        finally:
            self._exit(main)

    def gui_show_page(self, name):
        main = self._enter()
        try:
            result = self._request({"type": "gui_show_page", "name": name})
            if result["error"] != 0:
                gui.raise_error(result["error"], name)
        finally:
            self._exit(main)

    def gui_close(self):
        main = self._enter()
        try:
            self._request({"type": "gui_close"})
        finally:
            self._exit(main)

    def gui_message(self, severity, text):
        main = self._enter()
        try:
            self._request({"type": "gui_message", "severity": severity, "text": text})
        finally:
            self._exit(main)

    # shows the dialog and waits for its answer (the handlers of the GUI run
    # meanwhile); None: canceled
    def gui_dialog(self, message):
        main = self._enter()
        try:
            result = self._request(message)
            if result["error"] != 0:
                gui.raise_error(result["error"], message["type"][4:])
            request = result["id"]
            self._wait(main, None, lambda: request in self._dialog_results)
            if self._closed:
                raise ConnectionError("BB3+ has closed the connection")
            with self._condition:
                return self._dialog_results.pop(request, None)
        finally:
            self._exit(main)

    def send_error(self, message, traceback_text):
        self._send({"type": "error", "message": message, "traceback": traceback_text})

    # ------------------------------------------------------------------------
    # the stop

    def _stop_pending(self):
        return self._stop_requested and not self._stop_delivered

    def _enter(self):
        if threading.get_ident() != self._main_ident:
            return False
        if self._depth == 0:
            self._deliver_stop()
        self._depth += 1
        return True

    def _exit(self, main):
        if main:
            self._depth -= 1
            if self._depth == 0:
                self._deliver_stop()

    def _deliver_stop(self):
        if self._stop_pending():
            self._stop_delivered = True
            raise KeyboardInterrupt

    # in the main thread, between two bytecodes
    def _on_sigint(self, signum, frame):
        self._stop_requested = True
        if self._depth == 0:
            self._deliver_stop()

    def _interrupt_main(self):
        try:
            if hasattr(signal, "pthread_kill"):
                # a signal for the main thread ends its blocking system call
                # (time.sleep)
                signal.pthread_kill(self._main_ident, signal.SIGINT)
            else:
                # Windows: Python's handler wakes time.sleep() of the main
                # thread
                signal.raise_signal(signal.SIGINT)
        except OSError:
            # the main thread has ended
            pass

    # ------------------------------------------------------------------------
    # the messages

    def _scpi(self, message):
        result = self._request({"type": "scpi", "message": message})
        return result["error"], str(result.get("response", ""))

    # sends the message with a new request id, returns the result (its
    # "error" an int)
    def _request(self, message):
        with self._condition:
            if self._closed:
                raise ConnectionError("BB3+ has closed the connection")
            request_id = self._next_id
            self._next_id += 1
        self._send({**message, "id": request_id})
        with self._condition:
            while request_id not in self._results and not self._closed:
                self._condition.wait()
            if request_id not in self._results:
                raise ConnectionError("BB3+ has closed the connection")
            result = self._results.pop(request_id)
        result["error"] = int(result.get("error", 0))
        return result

    def _send(self, message):
        data = json.dumps(message).encode("ascii")
        frame = memoryview(struct.pack("<I", len(data)) + data)
        with self._send_lock:
            while frame:
                frame = frame[os.write(self._out, frame) :]

    def _read_exact(self, length):
        data = b""
        while len(data) < length:
            chunk = os.read(self._in, length - len(data))
            if not chunk:
                return None
            data += chunk
        return data

    def _reader(self):
        try:
            while True:
                header = self._read_exact(4)
                if header is None:
                    break
                data = self._read_exact(struct.unpack("<I", header)[0])
                if data is None:
                    break
                self._dispatch(json.loads(data.decode("utf-8")))
        except Exception:
            # the pipe broke, or a message that isn't one
            pass

        # BB3+ has ended: stop the script, and end the process if the
        # script doesn't stop
        with self._condition:
            self._closed = True
            self._stop_requested = True
            self._condition.notify_all()
        self._interrupt_main()
        time.sleep(CLOSED_EXIT_DELAY)
        os._exit(1)

    def _dispatch(self, message):
        message_type = message.get("type")
        if message_type in ("scpi_result", "gui_result"):
            with self._condition:
                self._results[message.get("id")] = message
                self._condition.notify_all()
        elif message_type in ("change", "action", "closed"):
            with self._condition:
                self._events.append(gui.Event(message_type, message.get("name"), message.get("value")))
                self._condition.notify_all()
        elif message_type == "dialog_result":
            with self._condition:
                self._dialog_results[message.get("request")] = message.get("value")
                self._condition.notify_all()
        elif message_type == "stop":
            with self._condition:
                self._stop_requested = True
                self._condition.notify_all()
            self._interrupt_main()


class LogWriter:
    """sys.stdout and sys.stderr: a debug log message per line."""

    def __init__(self, connection, severity):
        self._connection = connection
        self._severity = severity
        self._buffer = ""
        self._lock = threading.Lock()
        self.encoding = "utf-8"
        self.errors = "strict"

    def write(self, text):
        if not isinstance(text, str):
            raise TypeError(f"write() argument must be str, not {type(text).__name__}")
        with self._lock:
            self._buffer += text
            lines = self._buffer.split("\n")
            self._buffer = lines.pop()
            if len(self._buffer) > MAX_LINE:
                lines.append(self._buffer)
                self._buffer = ""
        for line in lines:
            self._log(line)
        return len(text)

    def writelines(self, lines):
        for line in lines:
            self.write(line)

    def flush(self):
        with self._lock:
            text, self._buffer = self._buffer, ""
        self._log(text)

    def _log(self, line):
        line = line.rstrip("\r")
        if line:
            self._connection.log(line, self._severity)

    def isatty(self):
        return False

    def writable(self):
        return True

    def readable(self):
        return False

    def seekable(self):
        return False

    @property
    def closed(self):
        return False

    def close(self):
        pass


def _is_internal(filename, lib_folder):
    """A frame of the runner, runpy or the bb3 package."""
    if filename.startswith("<frozen "):
        return True
    filename = _normalize(filename)
    return filename.startswith(lib_folder + os.sep) or filename == _normalize(runpy.__file__)


def _normalize(path):
    return os.path.normcase(os.path.abspath(path))


def _report_exception(connection, exception, script):
    lib_folder = os.path.dirname(os.path.dirname(_normalize(__file__)))
    script = _normalize(script)
    script_folder = os.path.dirname(script)

    report = traceback.TracebackException(type(exception), exception, exception.__traceback__)
    frames = [frame for frame in report.stack if not _is_internal(frame.filename, lib_folder)]
    report.stack = traceback.StackSummary.from_list(frames)
    text = "".join(report.format()).rstrip()

    message = "".join(traceback.format_exception_only(type(exception), exception)).strip().splitlines()[-1]

    # where: the last line of the script's files
    filename, line = None, None
    for frame in reversed(frames):
        if _normalize(frame.filename).startswith(script_folder + os.sep):
            filename, line = frame.filename, frame.lineno
            break
    if filename is None and isinstance(exception, SyntaxError) and exception.filename and exception.lineno:
        filename, line = exception.filename, exception.lineno
    if filename is not None:
        if _normalize(filename) == script:
            message += f" (line {line})"
        else:
            message += f" ({os.path.basename(filename)} line {line})"

    connection.send_error(message, text)


def run_script(script):
    """Runs the script (an absolute path); returns the exit code."""
    # The messages on new descriptors. Then fd 0 reads nothing, and what C
    # code writes to fd 1 goes to stderr (the plugin logs it).
    fd_in = os.dup(0)
    fd_out = os.dup(1)
    if sys.platform == "win32":
        import msvcrt

        msvcrt.setmode(fd_in, os.O_BINARY)
        msvcrt.setmode(fd_out, os.O_BINARY)
    null = os.open(os.devnull, os.O_RDONLY)
    os.dup2(null, 0)
    os.close(null)
    os.dup2(2, 1)

    connection = PipeConnection(fd_in, fd_out)
    _connection.set_pipe(connection)
    sys.stdout = LogWriter(connection, "info")
    sys.stderr = LogWriter(connection, "warning")
    connection.start()

    exit_code = 0
    try:
        try:
            runpy.run_path(script, run_name="__main__")
        finally:
            # a stop that comes before this is caught below
            connection.script_ended()
    except KeyboardInterrupt as exception:
        if not connection.stop_requested:
            _report_exception(connection, exception, script)
            exit_code = 1
    except SystemExit as exception:
        code = exception.code
        if code is not None and code != 0:
            connection.send_error(str(code) if not isinstance(code, int) else f"Exit code {code}", "")
            exit_code = 1
    except BaseException as exception:
        _report_exception(connection, exception, script)
        exit_code = 1

    sys.stdout.flush()
    sys.stderr.flush()
    return exit_code
