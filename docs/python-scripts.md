# Python scripts

BB3+ runs Python 3 scripts (`.py` files). A script controls the instrument with
SCPI commands. It can have its own GUI, made in EEZ Studio, and it can use the
dialogs of BB3+.

```python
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
```

The example [scripts/demo-py-script](../scripts/demo-py-script) is a script with a
GUI.

## Running a script

- **Where**: the folder `/Scripts` of BB3+. Copy the script there with the file
  manager or `MMEMory:DOWNload`. EEZ Studio uploads it when it runs a "BB3+
  Script" project.
- **Start**: touch the script on the Scripts page (Scripts in the main menu),
  or send `SCRipt:RUN "/Scripts/name.py"`. A script can also start at power-on, as an
  EEZ Flow script (`.app`) can (`SCRipt:RECall`).
- **One at a time**: one Python script or EEZ Flow script runs at a time.
  `SCRipt:RUN` while one
  runs fails with error 770. `SCRipt:RUN?` returns the path of the running
  script.
- **Stop**: `SCRipt:STOP`, or Stop on the Scripts page. The stop raises
  `KeyboardInterrupt` in the script, also in `bb3.sleep()` and `time.sleep()`.
  The cleanup code (`finally`, `except KeyboardInterrupt`) can still call
  `bb3.scpi()`. A script that hasn't ended 2 s after the stop is ended by BB3+,
  together with the processes it started.
- **The folder of the script** is the current folder, and the first entry of
  `sys.path`: the script can import its own modules from that folder and open
  its files by name.
- **Output**: `print()` and `sys.stdout` go to the debug log of BB3+ (category
  `script`) as information, `sys.stderr` as warnings. EEZ Studio's Debug Log
  view shows them. The debug log is off by default; `DEBUg:LOG:LEVel 1` turns
  it on, and it is written into the folder `Debug`.
- **Errors**: an exception that the script doesn't catch ends it. BB3+ shows
  it in a toast (`ValueError: bad value (line 12)`), and writes the traceback
  into the debug log. `sys.exit()` with a number other than 0, or with a text,
  is an error too.

### Which Python

| Where | Python |
|---|---|
| BB3+ (CM5) | `python3` of Raspberry Pi OS. The package `bb3-plus-python` has the plugin and needs `python3`. More Python packages come from Raspberry Pi OS, e.g. `sudo apt install python3-numpy`. |
| Windows simulator | The embeddable Python next to the simulator (the build downloads it): only the standard library. |
| Linux simulator | `python3` on the PATH. |

The environment variable `EEZ_BB3_PYTHON` of BB3+ selects another Python, for
example a virtual environment: `EEZ_BB3_PYTHON=/home/bb3/venv/bin/python`. On
the CM5 it is set for the user service, with `systemctl --user edit bb3-plus`:

```ini
[Service]
Environment=EEZ_BB3_PYTHON=/home/bb3/venv/bin/python
```

## The module `bb3`

### `bb3.scpi(message, raw=False)`

Executes a SCPI program message: one command or query, or several separated
by `;`. The script has its own SCPI context: the channel it selects with
`INST` and its error queue are its own, so other clients aren't affected.

Returns:

- `None` if the message has no response;
- an `int` or a `float` for a number (`"5"` → `5`, `"4.998"` → `4.998`);
- a `str` for a quoted string, without the quotes (`"DCP405+"`);
- otherwise the response text, e.g. a list `"1.0,2.0"`.

`raw=True` always returns the response text (`""` if there is none).

A SCPI error raises `bb3.ScpiError`, with the first error of the message.
Those errors are then no longer in the error queue (`SYSTem:ERRor?`).

```python
try:
    bb3.scpi("VOLT 100")
except bb3.ScpiError as error:
    print(error.code, error.text)    # -222 Data out of range
```

### `bb3.ScpiError`

The exception of a failed SCPI command. Attributes:

| Attribute | |
|---|---|
| `code` | The SCPI error number, e.g. `-222`. |
| `text` | The error text, e.g. `"Data out of range"`. |
| `command` | The message the script sent. |

### `bb3.sleep(seconds)`

Waits. The handlers of the GUI run meanwhile (see [GUI](#gui)). A stop raises
`KeyboardInterrupt`.

### `bb3.run()`

Runs the handlers of the GUI until the GUI is closed. Without a GUI it waits
until the script is stopped.

### `bb3.log(message, severity="info")`

A message in the debug log of BB3+. `severity` is `"info"`, `"warning"` or
`"error"`.

### `bb3.connect(address=None)`

For a script run on a PC, see [Developing on a PC](#developing-on-a-pc). Does
nothing in a script that BB3+ runs.

## GUI

The GUI of a script is a `.res` file that EEZ Studio builds from a project of
the type "BB3+ Script":

1. **New project**: a new project in EEZ Studio, with the template "BB3+
   Script" (with the BB3 templates). EEZ Studio asks for
   `bb3-plus-shared.eez-project`, the master project of BB3+, and makes a
   project with one page and the script `<name>.py` next to it. The pages use
   the styles, fonts and colors of the master project, so they look like the
   rest of BB3+. A page is 800 x 480, the size of the display.
2. **Variables**: each global variable of the project is a value that the
   script sets and the widgets show. The user can change it (input fields,
   switches, up/down, dropdowns, the encoder), and the script gets the change.
   A project with a flow has variables of its own too; only the variables
   marked Native belong to the script.

   | Type | In Python |
   |---|---|
   | boolean | `bool` |
   | integer | `int` |
   | float, double | `float` |
   | string | `str` |
   | enum | `int`: the value of the member |

   The group "BB3+ Script Variable" of a variable has its label, and for a
   number its range. A float or double also has a unit (V, A, W, s, °C, Ω, %,
   Hz, °) and a resolution. BB3+ shows the value with them ("1.00 V"), and the
   keypad shows the label and the range ("Voltage [0.00 V - 40.00 V]"). The
   user's edits are kept in the range and rounded to the resolution.

   A value that the user edits on the keypad is a Display Data widget whose
   click runs the action `edit` of the master project. The first touch selects
   the value, the second opens the keypad.

   The rows of the settings pages of BB3+ (a label left of the value, a
   chevron) need a project with flow (Settings > General > Flow support): the
   label and the chevron of a Display Data are expressions. The variables of
   the script are then marked Native. The scripts in the folder
   [scripts](../scripts) are made this way.
3. **Actions**: an action of the project (without a flow, every action) is run
   by the script when the user runs it, e.g. with a button.
4. **The script file**: Settings > Script. EEZ Studio opens it in an editor
   tab.
5. **Run**: with EEZ Studio connected to BB3+ as an instrument, Run (the
   toolbar, or "Run Script" in the command palette) builds the project, uploads
   `<name>.res` and the script into `/Scripts`, and starts the script.

In the script:

```python
import bb3

ui = bb3.gui.open("ramp.res")    # shows the first page
ui.voltage = 12.5                # the widgets show it

@ui.on_change("target")          # the user changed a variable
def target_changed(value):
    bb3.scpi(f"VOLT {value}")

@ui.on_action("start")           # the user ran an action
def start():
    ui.status = "Running"

bb3.run()                        # until the GUI is closed
```

### `bb3.gui.open(path)`

Opens the GUI, the `.res` file (relative to the folder of the script), and
shows its first page over the page of BB3+. Returns a `Gui`. A GUI that the
script opened before is closed.

### `Gui`

| | |
|---|---|
| `ui.name = value` | Sets the variable `name`. The value must have its type: `bool`, `int`, `float` or `str`. |
| `ui.name` | The value of the variable `name`. |
| `ui.show_page(name)` | Shows another page of the GUI. |
| `ui.close()` | Closes the GUI. |
| `ui.is_open` | `False` after `ui.close()`, or after BB3+ has closed the GUI. Still `True` while the GUI is in the background. |
| `@ui.on_change(name)` | The decorated function, `handler(value)`, runs when the user changes the variable. |
| `@ui.on_action(name)` | The decorated function, `handler()`, runs when the user runs the action. |
| `@ui.on_closed` | The decorated function, `handler()`, runs when BB3+ has closed the GUI. |
| `ui.wait_event(timeout=None)` | The next event that has no handler, as a `bb3.gui.Event`; `None` after the timeout (seconds). |

`bb3.gui.Event` has `type` (`"change"`, `"action"` or `"closed"`), `name` and
`value`.

The end of the script closes the GUI, and BB3+ closes it when it shows one of
its pages in place of the GUI (e.g. `DISPlay:HOMe`).

### In the background

A front panel button (the main menu button) takes the GUI off the screen and
shows the main page; the script runs on in the background and the GUI stays
open (no `closed` event). The notifications bar of the main page shows the
script icon meanwhile. Scripts in the main menu shows the GUI again, with the
page it showed last (`ui.show_page()` in the background changes that page).

A script that must stay on the screen sends `SCRipt:BACKground OFF`: the button
then only shows a message. `ON` again allows it; every script starts with
`ON`.

```python
ui = bb3.gui.open("ramp.res")
bb3.scpi("SCR:BACK OFF")         # the GUI can't go into the background
```

### Recordings

A script records its own values with `SENSe:DLOG:TRACe` (`INITiate:DLOG:TRACe`
starts the recording, `SENSe:DLOG:TRACe <value>,...` adds a row). While its GUI
is open, the start of a recording doesn't take the display: `DISPlay:DLOG`
shows the recording over the GUI, and BB3+ takes the view away when the
recording ends. [Curve Tracer](../scripts/Curve%20Tracer) is an example.

### When the handlers run

The handlers run in the script's main thread, while it waits in `bb3.sleep()`,
`bb3.run()`, `ui.wait_event()` or a dialog. A script that does a long job checks
the time and sleeps in short steps, so the handlers can run:

```python
while ui.is_open:
    ui.u_mon = float(bb3.scpi("MEAS:VOLT?"))
    bb3.sleep(0.1)               # the handlers run here
```

A handler can call everything, also `bb3.sleep()` and the dialogs. Then other
handlers can run inside it. A stop also interrupts a handler.

## Dialogs

The dialogs of BB3+. They also work without a GUI of the script. A dialog waits
for the answer (the handlers of the GUI run meanwhile) and returns `None` if the
user canceled it, e.g. with a front panel button. One dialog of the script is
open at a time.

| Function | Returns |
|---|---|
| `bb3.gui.message(text)` | Shows the text in an info toast, doesn't wait. |
| `bb3.gui.error(text)` | Shows the text in an error toast, doesn't wait. |
| `bb3.gui.confirm(text)` | Asks yes or no: `True`, `False`. |
| `bb3.gui.select(options, default=0)` | One of the options (a list of strings): its index. |
| `bb3.gui.input_number(label, min, max, value=None, unit=None)` | A number on the numeric keypad, from `min` to `max`, as a `float`. `unit` is a unit of BB3+, e.g. `"V"`, `"mA"`, `"Hz"`. |
| `bb3.gui.input_integer(label, min, max, value=None)` | An integer on the numeric keypad, as an `int`. |
| `bb3.gui.input_text(label, value="", min_chars=0, max_chars=64)` | A text on the keyboard, as a `str`. |

```python
if bb3.gui.confirm("Discharge the capacitor now?"):
    voltage = bb3.gui.input_number("Voltage", 0, 40, value=12, unit="V")
    if voltage is not None:
        bb3.scpi(f"VOLT {voltage}")
```

## Errors of the GUI functions

| Exception | When |
|---|---|
| `FileNotFoundError` | `bb3.gui.open()`: the file isn't there. |
| `ValueError` | `bb3.gui.open()`: not a `.res` of a "BB3+ Script" project. A value that isn't a member of the enum, an option index that doesn't exist, a min greater than the max. |
| `AttributeError` | A variable or a page that the GUI doesn't have. |
| `TypeError` | A value of the wrong type. |
| `RuntimeError` | The GUI isn't open; a dialog of the script is already open. |
| `NotImplementedError` | The GUI and the dialogs in a script that runs on a PC. |

## Developing on a PC

The same script runs on a PC, connected to the SCPI port (5025) of BB3+ or of
the simulator. The PC's editor and debugger work as with any Python script.

- The package `bb3` is the folder `src/script-plugins/python/lib/bb3` of the
  BB3+ firmware repository: put that folder next to the script, or its parent
  folder into `PYTHONPATH`.
- The address is `bb3.connect("host")` or `bb3.connect("host:port")`, or the
  environment variable `BB3_ADDRESS`. Without either it is `localhost`.
- `print()` and `bb3.log()` go to the console, Ctrl+C stops the script.
- There is no GUI and there are no dialogs: they raise `NotImplementedError`.

```sh
BB3_ADDRESS=192.168.1.20 PYTHONPATH=eez-bb3plus-cm5-firmware/src/script-plugins/python/lib python3 ramp.py
```

## Not in this version

- One script at a time, with its GUI full screen.
- Variables that are arrays or structs, actions with arguments, the index of a
  list item.
- Only Python.
