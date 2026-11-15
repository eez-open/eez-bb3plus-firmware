# Demo Script

An example Python script for BB3+ with its own GUI. The script is
`demo-py-script.py`. Its GUI is `demo-py-script.res`, built by EEZ Studio from a
project of the type "BB3+ Script" (`"projectType": "bb3-script"`). The script
serves the variables of the GUI and handles its actions. The script API is
described in [docs/python-scripts.md](../../docs/python-scripts.md).

The script ramps the voltage of channel 1 of the module in slot 1, a power
supply (for example the Demo PSU of the simulator or a DCP405+):

- shows the model of the module (`SYST:SLOT:MOD? 1`);
- From, To and Step time are edited on the numeric keypad: the first touch
  selects the value, the second opens the keypad. Steps is changed with `<` and
  `>`;
- Start asks before it turns the output on, then sets the voltage step by
  step and shows "Step 3 of 9";
- Stop ends the ramp and keeps the voltage of the last step;
- the Output switch turns the output on and off;
- the measured voltage is shown every 0.1 s;
- Exit or a stop of the script turns the output off and ends the script; the
  front panel menu button only takes the GUI into the background (the ramp goes
  on, Scripts in the main menu shows the GUI again).

## Files

| File | |
|---|---|
| `demo-py-script.py` | The script. |
| `demo-py-script.eez-project` | The EEZ Studio project of the GUI. |
| `demo-py-script.res` | The built GUI. The system tests use it (`tests/system/script_example.test.mjs`). |

The project is written by `tests/scripts/make.mjs`, which also builds it and
checks the variables in the `.res`. A change made in EEZ Studio has to be made
in `make.mjs` too, or the next run of `make.mjs` overwrites it.

## The project

- **Master project**: `src/bb3-plus-shared.eez-project`. The page uses its
  styles (`ui_title`, `ui_label`, `ui_value`, `ui_readout_l`, `ui_button`, ...),
  fonts, colors and themes, so it looks like the rest of BB3+. The page is
  800 x 480, the size of the BB3+ display.
- **Script file**: `demo-py-script.py` (Settings, Script). EEZ Studio opens it in
  an editor tab.
- **Variables**: the project has no flow, so every variable is served by the
  script. A variable has a label, and a float also has a unit, a resolution and
  a range. BB3+ uses them to show the value ("1.00 V") and in the keypad
  ("From [0.00 V - 40.00 V]"):

  | Variable | Type | Unit, resolution, range | Widget |
  |---|---|---|---|
  | `module` | string | | Text |
  | `u_from`, `u_to` | float | V, 0.01, 0 to 40 | Display Data with the action `edit` of the master project (the keypad) |
  | `steps` | integer | 1 to 100 | Up Down |
  | `step_time` | float | s, 0.1, 0.2 to 10 | Display Data with the action `edit` |
  | `u_mon` | float | V, 0.001 | Display Data |
  | `output` | boolean | | Switch |
  | `state` | string | | Text |

- **Actions**: `start`, `stop` and `exit`, handled by the script
  (`@ui.on_action("start")`).

## Build

Open `demo-py-script.eez-project` in EEZ Studio and build it (Build). EEZ Studio
writes `demo-py-script.res` next to the project.

## Run

- Copy `demo-py-script.py` and `demo-py-script.res` into the folder `/Scripts` of
  BB3+ (the file manager, or `MMEMory:DOWNload`). Then touch `demo-py-script` on
  the Scripts page (Scripts in the main menu), or send
  `SCRipt:RUN "/Scripts/demo-py-script.py"`.
- Or connect EEZ Studio to BB3+ as an instrument and touch Run in the project
  (the toolbar, or "Run Script" in the command palette). EEZ Studio builds the
  project, uploads both files into `/Scripts` and starts the script.

`SCRipt:STOP` stops the script and `SCRipt:RUN?` returns the path of the
running script. On the CM5 the package `bb3-plus-python` must be installed.
