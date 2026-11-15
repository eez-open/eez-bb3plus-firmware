# Scripts

Scripts for BB3+: Python scripts (`.py`, with their GUI `.res`) and EEZ Flow
scripts (`.app`). Most of them came with the BB3 (`modular-psu-firmware/scripts`)
and have new GUIs made for the BB3+ display.

| Script | What it does | Needs |
|---|---|---|
| [CapReform](CapReform) | Reforms an electrolytic capacitor: the voltage rises to 25 %, 60 % and 100 % in three parts of the reform time, with the charge current limited. Records the voltage and the current. | A power channel on CH1. With a DCP405+ on CH1 and CH2 they are coupled in series (up to 80 V). |
| [Curve Tracer](Curve%20Tracer) | Records the output characteristics of a BJT (Ic over Uce for 8 base currents) or a MOSFET (Id over Uds for 6 gate voltages). | A DCP405+ on CH1 and on CH2. |
| [DC Power App](DC%20Power%20App) | An EEZ Flow app: the voltage, the current limit and the output of each power channel, with the measured values. | A power channel. |
| [Diode Tester](Diode%20Tester) | Finds the reverse breakdown voltage of a diode: the voltage rises in steps until the current is 10 mA. Records the current. | A power channel on CH1. With a DCP405+ on CH1 and CH2 they are coupled in series (up to 80 V). |
| [Hello World](Hello%20World) | The smallest script with a GUI: sets the voltage of CH1. | A power channel on CH1. |
| [Op-Amp Calculator](Op-Amp%20Calculator) | Calculates the values of an inverting, a non-inverting or a differential amplifier. | |
| [Output Stepper](Output%20Stepper) | Changes the voltage and the current limit of CH1 in steps of 1, 0.1 and 0.01. | A power channel on CH1. |
| [Parallel and Series Calculator](Parallel%20and%20Series%20Calculator) | Calculates resistors (or inductors) in parallel and capacitors in series. | |
| [Relay loop test](Relay%20loop%20test) | An EEZ Flow app: switches a relay on and off with CH1 and checks its contact on DIN1, counts the passed and the failed cycles. The page Wiring shows how to connect it. | A DCP405+ in slot 1. |
| [Voltage Divider Calculator](Voltage%20Divider%20Calculator) | Calculates one value of a voltage divider from the other three. | |
| [Voltage Stepper](Voltage%20Stepper) | Seven steps of voltage and current limit for CH1 and CH2; Previous and Next go through them. The steps are kept in `Voltage Stepper.json`. | A power channel on CH1 (CH2 optional). |
| [list-digital-input.py](list-digital-input.py) | Steps the voltage of CH1 through a list with buttons on DIN1 (next) and DIN2 (previous). No GUI; runs until it is stopped. | A power channel on CH1. |
| [transfer-curve (NPN).py](transfer-curve%20(NPN).py) | Records the current transfer characteristic of an NPN transistor (Ic over Ube). No GUI. | A DCP405+ on CH1 and on CH2. |
| [demo-py-script](demo-py-script) | The example of a Python script with a GUI. | A power channel in slot 1. |
| [demo-eezflow-script](demo-eezflow-script) | The example of an EEZ Flow script. | A power channel in slot 1. |

The recordings go into `/Recordings`. The scripts that change the coupling of
the channels or other settings (CapReform, Curve Tracer, Diode Tester,
transfer-curve) save the settings into profile 10 first and restore them at
the end, so profile 10 is overwritten.

## Running a script

Copy the files of the script into the folder `/Scripts` of BB3+: the `.py` and
the `.res` file of a Python script, the `.app` file of an EEZ Flow script. Then
touch the script on the Scripts page (Scripts in the main menu), or send
`SCRipt:RUN "/Scripts/<file>"`. A Python script needs the package
`bb3-plus-python` on BB3+. [docs/python-scripts.md](../docs/python-scripts.md)
describes the Python scripts.

## The projects

The GUI of each script is an EEZ Studio project next to it, with the master
project `src/bb3-plus-shared.eez-project`:

- A Python script has a project of the type "BB3+ Script" with flow. The
  variables of the GUI are marked Native: the script serves them (its rows
  have labels and chevrons, which need a project with flow). The project
  builds the `.res` file.
- An EEZ Flow script has a project of the type "BB3 Applet". It builds the
  `.app` file.

The built `.res` and `.app` files are in the repository; the system tests
`tests/system/bb3_scripts.test.mjs` run them in the simulator. After a change
of a project, build it in EEZ Studio and commit the new `.res` or `.app` too.

## Not here

These BB3 scripts have no BB3+ version:

- Module Initialization wrote the model and the version into the EEPROM of a
  BB3 module (`INSTrument:MEMory`). A BB3+ module tells BB3+ what it is.
- `test.py` and `hello.py` were tests of the MicroPython of the BB3.
