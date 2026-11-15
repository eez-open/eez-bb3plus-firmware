# Demo EEZ Flow Script

An example EEZ Flow script for BB3+. An EEZ Flow script is a `.app` file built
by EEZ Studio from a project of the type "BB3 Applet"
(`"projectType": "applet"`). Its pages are drawn by BB3+ and its logic is an
EEZ Flow. EEZ Studio and some messages of BB3+ still call it an app or an
applet. Python scripts (`.py`) are the other kind of script BB3+ runs, see
[demo-py-script](../demo-py-script) and
[docs/python-scripts.md](../../docs/python-scripts.md).

The script works with the module in slot 1, for example the Demo PSU of the
simulator:

- shows the model of the module (`SYST:SLOT:MOD? 1`),
- shows the set voltage and changes it by 1 V, or from the numeric keypad when
  the value is touched,
- measures the voltage every 250 ms,
- turns the output on and off,
- has a second page (About) and an Exit button that stops the script.

## Files

| File | |
|---|---|
| `demo-eezflow-script.eez-project` | The EEZ Studio project. |
| `demo-eezflow-script.app` | The built script. The system tests use it (`tests/system/app_script.test.mjs`), rebuild it after a change of the project. |

## Master project

The master project is `src/bb3-plus-shared.eez-project`
(`settings.general.masterProject`). The script uses its styles (`ui_title`,
`ui_label`, `ui_button`, `ui_readout_l`, ...), fonts, colors and themes, so
it looks like the rest of BB3+ and follows the selected theme. The project has
one style of its own, `demo_voltage`: the font of `ui_readout_l`, aligned
left, in the color `voltage`.

`voltage` is a color of the project itself: the master project has no colors
for the quantities (voltage, current, ...), each module project defines its
own. A color of the project has a value for each theme of the master project
(Dark, Light, Legacy); these are the values of the Demo PSU module.

The pages of an EEZ Flow script are 800 x 480, the size of the BB3+ display.

## Build

Open `demo-eezflow-script.eez-project` in EEZ Studio and build it (Build). EEZ
Studio writes `demo-eezflow-script.app` next to the project.

## Run

- Copy `demo-eezflow-script.app` into the folder `/Scripts` of BB3+ (the file
  manager, or `MMEMory:DOWNload`), then touch it on the Scripts page (Scripts in
  the main menu), or send `SCRipt:RUN "/Scripts/demo-eezflow-script.app"`.
- Or connect EEZ Studio to BB3+ as an instrument and start the project with
  Run or Debug: EEZ Studio uploads the `.app` into `/Scripts`, starts it and
  connects its flow debugger (port 3333).

`SCRipt:STOP` stops the script, `SCRipt:RUN?` returns the path of the running
script. The front panel menu button takes the script into the background: the
main page is shown and the script keeps running (the notifications bar shows
the script icon). Scripts in the main menu shows its page again. A script that
must stay on the screen sends `SCRipt:BACKground OFF` (a SCPI component).

An error in the flow that isn't caught stops the script. BB3+ shows it in a
toast and writes it to the event list and the debug log.

## Flow notes

- The SCPI component runs the commands on BB3+ itself, like a command from a
  remote client. `{variable} = QUERY?` stores the answer in a variable.
- `String.format` takes a printf format, for example
  `String.format("%.2f", u_set)`.
