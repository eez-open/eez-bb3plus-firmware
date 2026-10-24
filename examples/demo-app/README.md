# Demo App

An example App for BB3+. An App is a `.app` file built by EEZ Studio from a
project of the type "BB3 Applet" (`"projectType": "applet"`). Its pages are
drawn by BB3+ and its logic is an EEZ Flow. BB3+ doesn't run MicroPython
scripts (`.py`).

The Demo App works with the module in slot 1, for example the Demo PSU of the
simulator:

- shows the model of the module (`SYST:SLOT:MOD? 1`),
- shows the set voltage and changes it by 1 V, or from the numeric keypad when
  the value is touched,
- measures the voltage every 250 ms,
- turns the output on and off,
- has a second page (About) and an Exit button that stops the App.

## Files

| File | |
|---|---|
| `demo-app.eez-project` | The EEZ Studio project. |
| `demo-app.app` | The built App. The system tests use it (`tests/system/app_script.test.mjs`), rebuild it after a change of the project. |

## Master project

The master project is `src/bb3-plus-shared.eez-project`
(`settings.general.masterProject`). The App uses its styles (`ui_title`,
`ui_label`, `ui_button`, `ui_readout_l`, ...), fonts, colors and themes, so
it looks like the rest of BB3+ and follows the selected theme. The App has one
style of its own, `demo_voltage`: `ui_readout_l` in the color `voltage`.

The pages of an App are 800 x 480, the size of the BB3+ display.

## Build

Open `demo-app.eez-project` in EEZ Studio and build it (Build). EEZ Studio
writes `demo-app.app` next to the project.

## Run

- Copy `demo-app.app` into the folder `/Scripts` of BB3+ (the file manager,
  or `MMEMory:DOWNload`), then touch it in Files > Scripts, or send
  `SCRipt:RUN "/Scripts/demo-app.app"`.
- Or connect EEZ Studio to BB3+ as an instrument and start the project with
  Run or Debug: EEZ Studio uploads the App into `/Scripts`, starts it and
  connects its flow debugger (port 3333).

`SCRipt:STOP` stops the App, `SCRipt:RUN?` returns the path of the running
App. The front panel menu button leaves the page of the App and the App keeps
running; touching its file in Files > Scripts again shows its page.

An error in the flow that isn't caught stops the App. BB3+ shows it in a
toast and writes it to the event list and the debug log.

## Flow notes

- The SCPI component runs the commands on BB3+ itself, like a command from a
  remote client. `{variable} = QUERY?` stores the answer in a variable.
- `String.format` takes a printf format, for example
  `String.format("%.2f", u_set)`.
