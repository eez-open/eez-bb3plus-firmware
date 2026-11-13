#
# EEZ BB3+ Python package (bb3)
#
# MIT License
# Copyright 2026 Envox d.o.o.
# Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
# The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
# THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#

"""The GUI of a script: the .res file that EEZ Studio builds from a "BB3+
Script" project. The script serves the native variables of the project and
handles its native actions.

    import bb3

    ui = bb3.gui.open("CapReform.res")
    ui.voltage = 12.5                  # the widgets show it

    @ui.on_change("target")            # the user changed a variable
    def target_changed(value):
        bb3.scpi(f"VOLT {value},(@101)")

    @ui.on_action("start")             # the user ran an action
    def start():
        ui.status = "Running"

    bb3.run()                          # until the GUI is closed

The handlers run in the script while it waits in bb3.sleep(), bb3.run() or
ui.wait_event(). The events without a handler wait for ui.wait_event().

The dialogs of BB3+, also without a GUI of the script; they wait for the
answer (the handlers run meanwhile), None if the user canceled:

    bb3.gui.message("Done")
    if bb3.gui.confirm("Discharge the capacitor now?"):
        ...
    voltage = bb3.gui.input_number("Voltage", 0, 40, value=12, unit="V")
"""

import collections

from . import _connection

Event = collections.namedtuple("Event", "type name value")
Event.__doc__ = """An event of the GUI: type "change" (name, value), "action" (name) or
"closed"."""

# the errors of the GUI functions of BB3+ (script-plugin.h)
_ERRORS = {
    774: (ValueError, "not the GUI of a BB3+ Script project"),
    775: (RuntimeError, "the GUI is not open"),
    776: (AttributeError, "unknown variable or page"),
    777: (RuntimeError, "a dialog of the script is open"),
    -104: (TypeError, "a value of the wrong type"),
    -161: (ValueError, "not a valid .res file"),
    -224: (ValueError, "an illegal value (not a member of the enum, not one of the options, a wrong range)"),
    -250: (OSError, "the file can't be read"),
    -256: (FileNotFoundError, "file not found"),
}


def raise_error(code, what):
    exception, text = _ERRORS.get(code, (RuntimeError, f"error {code}"))
    raise exception(f"{what}: {text}")


class Gui:
    """The open GUI, from bb3.gui.open(). Its variables are attributes:
    ui.voltage = 3.3 sets one, ui.voltage reads it."""

    def __init__(self, connection, path):
        object.__setattr__(self, "_connection", connection)
        object.__setattr__(self, "_path", path)
        object.__setattr__(self, "_open", True)
        object.__setattr__(self, "_change_handlers", {})
        object.__setattr__(self, "_action_handlers", {})
        object.__setattr__(self, "_closed_handlers", [])

    @property
    def is_open(self):
        """False after the GUI was closed (ui.close(), or by the user)."""
        return self._open

    def __getattr__(self, name):
        if name.startswith("_"):
            raise AttributeError(name)
        return self._connection.gui_get(name)

    def __setattr__(self, name, value):
        if name.startswith("_"):
            object.__setattr__(self, name, value)
            return
        if isinstance(value, bool) or isinstance(value, (int, float, str)):
            self._connection.gui_set(name, value)
        else:
            raise TypeError(f"{name}: a bool, int, float or str value, not {type(value).__name__}")

    def show_page(self, name):
        """Shows another page of the GUI."""
        self._connection.gui_show_page(name)

    def close(self):
        """Closes the GUI (no "closed" event)."""
        if self._open:
            object.__setattr__(self, "_open", False)
            self._connection.gui_close()

    def on_change(self, name):
        """Decorator: handler(value) runs when the user changes the
        variable."""

        def decorator(handler):
            self._change_handlers[name] = handler
            return handler

        return decorator

    def on_action(self, name):
        """Decorator: handler() runs when the user runs the action."""

        def decorator(handler):
            self._action_handlers[name] = handler
            return handler

        return decorator

    def on_closed(self, handler):
        """Decorator: handler() runs when the user has closed the GUI."""
        self._closed_handlers.append(handler)
        return handler

    def wait_event(self, timeout=None):
        """The next event that has no handler, an Event; None after the
        timeout (seconds, None: no timeout)."""
        return self._connection.wait_event(timeout)

    # the connection gives it an event; True if a handler took it
    def _handle(self, event):
        if event.type == "closed":
            object.__setattr__(self, "_open", False)
            for handler in self._closed_handlers:
                handler()
            return bool(self._closed_handlers)
        if event.type == "change":
            handler = self._change_handlers.get(event.name)
            if handler:
                handler(event.value)
                return True
        elif event.type == "action":
            handler = self._action_handlers.get(event.name)
            if handler:
                handler()
                return True
        return False


def open(path):
    """Opens the GUI: the .res file (relative to the folder of the script)
    and shows its first page. A GUI open before is closed."""
    return _connection.get().gui_open(path)


# The dialogs


def message(text):
    """Shows the text in an info toast."""
    _connection.get().gui_message("info", str(text))


def error(text):
    """Shows the text in an error toast."""
    _connection.get().gui_message("error", str(text))


def confirm(text):
    """Asks yes or no: True, False, None if canceled."""
    return _connection.get().gui_dialog({"type": "gui_confirm", "text": str(text)})


def select(options, default=0):
    """One of the options (strings): its index, None if canceled."""
    options = [str(option) for option in options]
    return _connection.get().gui_dialog({"type": "gui_select", "options": options, "default": int(default)})


def input_number(label, min, max, value=None, unit=None):
    """A number on the numeric keypad, min to max, in the unit (a BB3+ unit:
    "V", "mA", "Hz", ...): a float, None if canceled."""
    return _connection.get().gui_dialog(
        {
            "type": "gui_input",
            "kind": "number",
            "label": str(label),
            "unit": unit or "",
            "min": float(min),
            "max": float(max),
            "value": float(min if value is None else value),
        }
    )


def input_integer(label, min, max, value=None):
    """An integer on the numeric keypad, min to max: an int, None if
    canceled."""
    return _connection.get().gui_dialog(
        {
            "type": "gui_input",
            "kind": "integer",
            "label": str(label),
            "min": int(min),
            "max": int(max),
            "value": int(min if value is None else value),
        }
    )


def input_text(label, value="", min_chars=0, max_chars=64):
    """A text on the keypad: a str, None if canceled."""
    return _connection.get().gui_dialog(
        {
            "type": "gui_input",
            "kind": "text",
            "label": str(label),
            "value": str(value),
            "min_chars": int(min_chars),
            "max_chars": int(max_chars),
        }
    )
