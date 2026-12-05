# Demo PSU

A complete BB3+ module. It is a simulated one-channel power supply with a digital
input, and it uses almost every feature of the module interface: fields, SCPI,
status and events, the trigger, ramps, lists, the function generator, sample
streams, YT graphs and data logging. The end of this file lists what it leaves out.

It runs in the BB3+ simulator, so you don't need any hardware. The hardware is
simulated in one file, `src/simulator/hw_sim.c`.

Read [module_firmware.md](../interface/docs/module_firmware.md) first. This example is the
working code for that guide.

## Build and run

You need the tools from
[Try the example](../interface/docs/module_firmware.md#try-the-example). Build from the
`eez-bb3plus-cm5-firmware` folder:

```
cd src/simulator
cmake --preset win64
cmake --build --preset win64-debug

cd ../../modules/module-demo-psu/simulator
cmake -S . -B build/win64 -A x64
cmake --build build/win64 --config Debug
```

Then start `bb3-plus.exe`, click one of the buttons **#1** to **#5** below the display
and choose **Demo PSU**. Restart the simulator, as it asks you to.

The commands for Linux and macOS are in `.vscode/tasks.json`. If you change the
project, build it in EEZ Studio before you build the library.

## The simulated hardware

The output drives a resistive load, which you set in the **Load** field:

- If the load draws less than **I Set**, the channel is in constant voltage (CV).
- If the load wants more, the current stays at **I Set** and the voltage falls. The
  channel is in constant current (CC).

The temperature follows the power: 25 °C plus 0.6 °C per watt, with a time constant
of 10 seconds. The four digital input pins count up by themselves, so they show
something on a graph.

## Things to try on the display

The numbers below use the default set values, 5 V, 1 A and 10 Ω.

1. **Output.** Click the button that shows `OFF`. It changes to `CV`, and the channel
   measures 5 V and 500 mA.
2. **Constant current.** Set **Load** to 2 Ω. The first click on a field selects it,
   and the second opens the keypad. The button shows `CC`, the current stays at 1 A
   and the voltage falls to 2 V.
3. **Protection.** Click the icon in the colored band of the slot to open the settings
   page. Turn **OCP** on. The module trips 100 ms later and turns the output off.
   BB3+ shows `Ch1 OCP tripped` for a short time. Click **Clear protection**.
4. **YT graph.** Open the menu and choose **Main View**, then **YT Scroll**. The module
   page shows the voltage and the current as a graph. **YT period** on the settings
   page sets the time per sample.
5. **Function generator.** Open the menu and choose **Func. Gen.**, then **Select
   channels**. Select `Ch1 U` and save. Choose a waveform and press **Start**.
6. **Ramp.** Open the menu and choose **Settings**, then **Ramp & delay**. Enable the
   channel, set the levels and save. Now the output button on the module page starts
   the ramp.

Hold 100 W (20 V, 5 A, 4 Ω) and the temperature passes 75 °C after about 20 seconds.
30 seconds later BB3+ powers down. That is how BB3+ treats an overheated channel.

The module keeps the set power at 100 W or less. If you set a value on the page that
goes over, the other value gives way. A SCPI command that goes over gets an error.

## Things to try over SCPI

The simulator listens on TCP port 5025. Send these from any terminal, or from EEZ
Studio. They assume the module is in slot 1:

```
INST CH1
SIMU:LOAD 10
SOUR1:VOLT 12
SOUR1:CURR 2
OUTP ON,(@101)
MEAS:VOLT? (@101)
SIMU:LOAD 2
MEAS:VOLT? (@101)
SIMU:LOAD 10
OUTP OFF,(@101)
```

The first measurement returns 12. The second returns 4, because 2 A into 2 Ω is 4 V.
The load is a persistent field, so `*RST` doesn't change it. That is why the first
command sets it.

This runs a list. The output follows the steps, and stays at the last one:

```
SOUR1:LIST:VOLT 1,2,3,4
SOUR1:LIST:CURR 1
SOUR1:LIST:DWEL 0.3
SOUR1:LIST:COUN 1
SOUR1:VOLT:MODE LIST
SOUR1:CURR:MODE LIST
TRIG:EXIT:COND LAST,(@101)
TRIG:SOUR IMM
INIT
```

Set both modes back with `SOUR1:VOLT:MODE FIX` and `SOUR1:CURR:MODE FIX`.

This records voltage, current and two digital pins. BB3+ opens the recording when
it is done:

```
OUTP ON,(@101)
SENS:DLOG:ITEM:CLE
SENS:DLOG:ITEM1 "U",(@101)
SENS:DLOG:ITEM2 "I",(@101)
SENS:DLOG:ITEM3 "DIN1",(@102)
SENS:DLOG:ITEM4 "DIN2",(@102)
SENS:DLOG:PER 0.001
SENS:DLOG:TIME 2
TRIG:DLOG:SOUR IMM
INIT:DLOG "/Recordings/demo.dlog"
```

The three `SIMUlator` commands show the kinds of addressing. Only the simulator has
them, so their handlers are in `src/simulator/hw_sim.c`.

| Command | Addressing | Who it reaches |
|---|---|---|
| `SIMU:LOAD 10` | Auto, which here means the selected channel | The channel chosen with `INST CH1` |
| `SIMU:TEMP:AMB 30` | Module | The only module with this command |
| `SIMU1:READ?` | Slot suffix | The module in slot 1 |

## Where to find each feature

| Feature | Where |
|---|---|
| Module channels | `channel_types` in `protocol.c` |
| Receiving a field, refusing a value, a limit that depends on the state | `on_field_set` in `protocol.c` |
| A module action (a button that makes the module do something) | The native action `clear_protection` of the project, `on_action` in `protocol.c` |
| Copying your state to the fields | `update_fields` in `protocol.c` |
| Inhibit, all outputs off | `callbacks` in `protocol.c`, `channel_set_inhibited` in `channel.c` |
| A SCPI command and its query | `scpi.c`, and the SCPI section of the project |
| `MIN`, `MAX` and `DEF` | `bb3_scpi_get_number` and `bb3_scpi_result_value` in the handlers of `scpi.c` |
| Apply on sync | `scpi_cmd_outputState` in `scpi.c`, the sync action `output_sync` in `channel.c` |
| Status bits and events | `apply_output`, `trip` and `channel_tick` in `channel.c` |
| The trigger | The callbacks `initiate`, `start` and `abort_run` in `trigger.c`, the handlers of the trigger modes and the triggered values in `scpi.c` |
| Ramps | `step_output` in `trigger.c` |
| Lists | `list_output`, `trigger_list_define` and `trigger_list_data` in `trigger.c` |
| The function generator | `trigger_set_funcgen` and `output_tick` in `trigger.c` |
| Both kinds of sample stream, the readings kept with `bb3-readings.c` | `streams.c` |
| The sync pulse | `sync_pulse` in `hw_sim.c` |
| The YT rate field | The `yt_view_rate` field and the BB3 Module Metadata of the project |
| The three slot views | The pages `slot_view_vert`, `slot_view_horz` and `slot_view_max` of the project |
| A YT graph on a page | The `YTChart` widget on the slot view pages |
| A flow that runs SCPI commands | The action `channel_toggle_output` of the project |
| The module as a shared library | `hw_sim.c`, with the helpers of `bb3-module-sim.h` and `.c` |

## The folders

| Folder | |
|---|---|
| `src` | The code of the module, the EEZ Studio project `module-demo-psu.eez-project` and the files Studio generates from it (`module_*`) |
| `src/simulator` | The simulated hardware, `hw_sim.c` |
| `simulator` | The build of the module library for the BB3+ simulator |

A module for real hardware adds `src/hw`, the code that only runs on the board, and
`cube-ide`, the STM32CubeIDE project, as the DCP405+ and the MIO168+ have.

## The files

| File | What it does |
|---|---|
| `src/module.h` | The main header: the limits of the channel and all the shared declarations |
| `src/hw.h` | What the module needs from the hardware |
| `src/channel.c` | The set values, the output and the protections |
| `src/trigger.c` | The trigger, ramps, lists and the function generator |
| `src/streams.c` | The sample streams |
| `src/module.c` | `module_init` and `module_tick`: what `main` does on a real board |
| `src/protocol.c` | The fields, runtime initialization, and callbacks |
| `src/scpi.c` | The SCPI handlers |
| `src/simulator/hw_sim.c` | The simulated hardware, the `SIMUlator` commands, the link with BB3+ and the module library |
| `src/module_assets.*`, `module_fields.*`, `module_scpi.*` | Generated by EEZ Studio. Don't edit them. |
| `src/module-demo-psu.eez-project` | The fields, the SCPI commands and the pages |
| `simulator/CMakeLists.txt` | The build of the module library |

## What this example leaves out

- **The real links.** There is no SPI or USB code, because it depends on your board.
  Start from `spi.c` of a reference module, see
  [Step 8](../interface/docs/module_firmware.md#step-8-connect-the-link).
- **`SYNC_REQUEST`.** You need it only if your hardware latches the output at the
  sync pulse. See [Callbacks](../interface/docs/module_firmware.md#callbacks).
- **Changing the reading rate at run time.** See
  [Change the ADC rate](../interface/docs/module_firmware.md#change-the-adc-rate).
- **The function generator on the current, or on digital pins.** It works the same
  way as on the voltage. Report another resource in
  `SYSTem:CHANnel:FUNCtion[:CATalog]?` and add its commands. For the current, also
  let `CURRent:MODE` take `FUNC` (`scpi.c`, `protocol.c`) and change the check in
  `are_modes_compatible` in `trigger.c`.
- **OPP and calibration.** They would make the example longer and show nothing new
  about the interface. DCP405+ has both.
- **A `slot_labels_and_colors` page.** BB3+ uses its own page.

## Moving to real hardware

1. Write your drivers for the functions of `hw.h` in `src/hw`. On the board they
   replace `src/simulator/hw_sim.c`, which the simulator build keeps.
2. Call `output_tick` from a timer interrupt, `READINGS_PER_SECOND` times per second,
   and `streams_on_reading` with each reading of the ADC.
3. Write `main`: call `module_init` once, then call `module_tick` and your link code
   in a loop. See [Step 7](../interface/docs/module_firmware.md#step-7-write-the-main-loop).
4. At the rising edge of the sync line, do what `sync_pulse` does.
5. The `SIMUlator` commands are in the command list of the project, so the board
   needs their handlers too. Write them in `src/hw/scpi_simulator.c` and answer
   with `BB3_SCPI_ERROR_UNDEFINED_HEADER`, as the DCP405+ does. Or remove the
   commands and the `load_r` field, if you don't need the simulated load.

Your board also needs the 10 kΩ pull-down on BOOT0, see
[Step 9](../interface/docs/module_firmware.md#step-9-run-it).

## License

The Demo PSU is under the MIT license, see [LICENSE](LICENSE). A module made from a
copy of it can have any license.
