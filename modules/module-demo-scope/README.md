# Demo Scope

A BB3+ module that simulates a low-end digital oscilloscope. By default it has
2 channels, a 50 MSa/s ADC with 12 bits and 16 MB of sample memory. It acts like a
real scope of that class:

- It has a trigger with Auto and Normal sweep, Run/Stop and Single.
- The sample rate drops when the memory can't hold the screen at the full rate, and
  a signal that is too fast for the sample rate aliases.
- It has four acquisition modes: Normal, Peak detect, Average and High resolution.
- The bandwidth is limited, and there is a bandwidth limit filter.
- Coupling can be AC, DC or GND, and the probe ratio is set per channel.
- It has a roll mode, 15 automatic measurements, autoscale, and waveform reads over
  SCPI.

The waveforms reach the BB3+ display as **trace fields** and the `ScopeChart`
widget draws them. See [Traces](../interface/docs/module_firmware.md#traces) in the
module guide.

It runs in the BB3+ simulator, so you don't need any hardware. The hardware is
simulated in one file, `src/simulator/hw_sim.c`.

To learn how a scope works, read [How a scope works](docs/how-a-scope-works.md). It
explains everything this module does, in plain language.

## Build and run

You need the tools from
[Try the example](../interface/docs/module_firmware.md#try-the-example). Build from the
`eez-bb3plus-cm5-firmware` folder:

```
cd src/simulator
cmake --preset win64
cmake --build --preset win64-debug

cd ../../modules/module-demo-scope/simulator
cmake -S . -B build/win64 -A x64
cmake --build build/win64 --config Debug
```

Then start `bb3-plus.exe`, click one of the buttons **#1** to **#5** below the display
and choose **Demo Scope**. Restart the simulator, as it asks you to.

The commands for Linux and macOS are in `.vscode/tasks.json`. If you change the
project, build it in EEZ Studio before you build the library.

## Other hardware

Four options of `simulator/CMakeLists.txt` choose the hardware. They become the
defines of `src/scope_config.h`:

| Option | Values | Default |
|---|---|---|
| `SCOPE_NUM_CHANNELS` | 2 or 4 | 2 |
| `SCOPE_SAMPLE_RATE_MHZ` | 20, 50, 80 or 100 (MSa/s) | 50 |
| `SCOPE_ADC_BITS` | 8, 10, 12 or 16 | 12 |
| `SCOPE_MEMORY_MB` | 8, 16, 32 or 64 | 16 |

For example, a 4-channel scope at 100 MSa/s with an 8-bit ADC and 64 MB:

```
cmake -S . -B build/win64 -A x64 -DSCOPE_NUM_CHANNELS=4 -DSCOPE_SAMPLE_RATE_MHZ=100 -DSCOPE_ADC_BITS=8 -DSCOPE_MEMORY_MB=64
cmake --build build/win64 --config Debug
```

The other values follow from these:

- **The bandwidth** is a fifth of the sample rate, for example 10 MHz at 50 MSa/s.
  The bandwidth limit filter cuts it to a fifth of that.
- **A sample** takes 1 byte with an 8-bit ADC, else 2 bytes.
- **The memory** is shared by the channels that are on. One channel gets all of it,
  two channels get half each, and three or four channels get a quarter each. With
  16 MB of 12-bit samples, that is 4 M samples for each of two channels.

One project serves all of them. A 2-channel scope hides the parts of the pages for
channels 3 and 4.

A build with other options also copies its library next to the simulator. To keep it
in its own build folder, add `-DSIMULATOR_DIR=` (empty). The tests build the
4-channel scope like that (`tests/build.mjs`).

## The simulated inputs

Each input has a signal generator. It goes through a 10x probe, as a real probe on
a real scope would. The defaults are:

| Input | Signal |
|---|---|
| IN1 | A sine of 1 kHz, 3 Vpp |
| IN2 | A square of 1 kHz, from 0 to 2 V |
| IN3 | A triangle of 500 Hz, 4 Vpp |
| IN4 | The probe compensation output of a scope: a square of 1 kHz, from 0 to 3 V |

Each signal also has a little noise, and the front end adds its own. The
`SIMUlator:INPut<n>:...` commands change the signals. Use them to try things the
default signals don't show.

## Things to try on the display

1. **The scope in a column.** At the start, the scope shows its screen with the
   Run/Stop button, the time per division and the volts per division. Below them are
   the trigger level, one measurement, the sample rate and the trigger. The Run/Stop
   button is green while the scope runs, and it shows what the acquisition does:
   `TRIG'D`, `AUTO`, `READY`, `ROLL` or `STOP`.
2. **The full screen.** Open the menu, choose **View**, then **Full Size**. The scope
   gets a screen of 10 × 8 divisions. It shows the sample rate, the record length and
   the waveforms per second at the top, and four measurements at the bottom.
3. **Time per division.** Select the time field and turn the encoder. It steps
   through 1, 2, 5, 10, and so on. The marks on the left are the 0 V levels of the
   channels. The `T` on the right is the trigger level, and the `T` at the top is the
   trigger point.
4. **Roll.** Set 100 ms per division or more. The status changes to `ROLL`, and the
   traces come in from the right, as on a chart recorder.
5. **No trigger.** Set the trigger level to 2 V. That is above the 1.5 V peak of the
   sine. In Auto sweep the scope still captures, but the traces don't stand still
   (`AUTO`). Open the settings page and set **Sweep** to **Normal**. Now the scope
   waits (`READY`) and keeps the last capture on the screen. **Level to 50 %** puts
   the level back in the middle of the signal.
6. **Single.** Press **Single** on the full screen. The scope makes one capture and
   stops.
7. **Autoscale.** Set wrong volts per division and time per division, then press
   **Auto**. After a few captures each signal fills most of the screen, with about
   three periods across it.
8. **The settings page.** Click the icon in the colored band of the slot. The tabs
   at the top are the menus of a scope: **Acquire**, **Trigger**, a tab for each
   channel (a 4-channel scope has one **Channels** tab with the channel to show),
   **Measure** and **About**. Try **Mode**, **Memory depth**, **Coupling**, **Probe**
   and **Bandwidth limit**. The **Measure** tab chooses the four measurements.

## Things to try over SCPI

The simulator listens on TCP port 5025. Send these from any terminal, or from EEZ
Studio.

This measures the sine on channel 1 and reads the 601 points of its trace in volts:

```
:MEAS:ITEM? FREQ,CH1
:MEAS:ITEM? VPP,CH1
:WAV:SOUR CH1
:WAV:MODE NORM
:WAV:FORM ASC
:WAV:DATA?
```

A measurement that can't be made returns `9.9E37`. For example, the frequency of a
signal with less than one period on the screen.

**Aliasing.** This makes the record 1000 samples long, so the scope takes
200 kSa/s for the 5 ms of the screen. It then sets a sine of 199 kHz. The scope shows
a sine of 1 kHz, because it takes one sample a little later in each period:

```
:ACQ:MDEP 1000
:SIMU:INP1:FREQ 199E3
:MEAS:ITEM? FREQ,CH1
```

Set `:ACQ:TYPE PEAK` and the trace turns into a band from the min to the max: the
scope shows that the signal is faster than its samples. Undo it with
`:ACQ:TYPE NORM`, `:ACQ:MDEP AUTO` and `:SIMU:INP1:FREQ DEF`.

**A glitch.** This makes IN2 a pulse of 10 µs each millisecond, and sets 10 ms per
division. The scope then takes a sample every 100 µs, so most samples miss the pulse.
In Normal mode the pulses come and go. In Peak detect each sample is the min and the
max of its interval, so no pulse is lost:

```
:SIMU:INP2:FUNC PULS
:SIMU:INP2:DUTY 1
:TRIG:EDG:SOUR CH2
:TRIG:EDG:LEV 1
:TIM:SCAL 0.01
:ACQ:TYPE PEAK
```

**The bandwidth.** 10 MHz is the bandwidth of the default scope. A sine of 10 MHz
shows 70.7 % of its 3 Vpp, and the bandwidth limit cuts it almost to nothing:

```
:SIMU:INP1:FREQ 10E6
:TIM:SCAL 50E-9
:MEAS:ITEM? VPP,CH1
:CHAN1:BWL ON
:MEAS:ITEM? VPP,CH1
```

**The samples of a record.** A stopped scope gives the samples of its last record.
`WAV:PRE?` tells their time and volts. You read them in pieces of at most 8000:

```
:STOP
:WAV:MODE RAW
:WAV:FORM WORD
:WAV:STAR 1
:WAV:STOP 8000
:WAV:PRE?
:WAV:DATA?
```

**The BB3+ trigger.** The trigger source `EXT` is the trigger of BB3+, so a capture
can start together with a list of a power module:

```
:TRIG:EDG:SOUR EXT
:TRIG:SWE NORM
TRIG:SOUR BUS
INIT
*TRG
```

The scope commands use the addressing **Module**. They go to the only scope in
BB3+. If there are two, they go to the scope of the channel chosen with `INST`. For
example, `INST:SEL (@201)` chooses the scope in slot 2. Its inputs are channels of
BB3+.

## Where to find each feature

| Feature | Where |
|---|---|
| The hardware the code needs: the front end, the ADC and the FPGA | `hw.h` |
| The sample rate and the record length from the memory and the timebase | `get_acquisition` in `scope.c` |
| Arming, the trigger, a capture | `arm`, `acquisition_tick` and `capture_done` in `scope.c` |
| The trace points from the record: decimation, sin(x)/x interpolation, peak envelopes | `job_process_chunk`, `interpolate` and `job_take_points` in `scope.c` |
| Average (of captures, in the MCU) and High resolution (of samples, in the FPGA) | `job_take_points` in `scope.c`, `HW_ACQUIRE_HIGH_RES` in `hw.h` |
| Sending the traces | `build_traces` in `scope.c`, `bb3_traces_send` of `bb3-module.h` |
| Roll mode | `roll_start` and `roll_tick` in `scope.c` |
| The measurements | `measure.c` |
| Autoscale | `autoscale.c` |
| The settings, fitted to what the scope can do | `settings.c` |
| The encoder in 1-2-5 steps | `step_or_round_125` in `protocol.c` |
| The BB3+ trigger as the source `EXT` | `trigger_initiate` and `trigger_start` in `scope.c` |
| The SCPI commands | `scpi.c`, and the SCPI section of the project |
| The signals, the ADC, the trigger engine | `hw_sim.c` |
| The pages | `slot_view_vert`, `slot_view_horz`, `slot_view_max` and `slot_settings` of the project |

## The files

| File | What it does |
|---|---|
| `src/scope_config.h` | The options of the hardware and the values that follow from them |
| `src/module.h` | The shared declarations |
| `src/hw.h` | What the module needs from the hardware |
| `src/scope.c` | The acquisition: arming, captures, traces, roll mode, the BB3+ trigger |
| `src/measure.c` | The automatic measurements |
| `src/autoscale.c` | Autoscale |
| `src/settings.c` | The settings and their limits |
| `src/module.c` | `module_init` and `module_tick`: what `main` does on a real board |
| `src/protocol.c` | The fields, runtime initialization, and callbacks |
| `src/scpi.c` | The SCPI handlers |
| `src/simulator/hw_sim.c` | The simulated hardware, the `SIMUlator` commands, the link with BB3+ and the module library |
| `src/module_assets.*`, `module_fields.*`, `module_scpi.*` | Generated by EEZ Studio. Don't edit them. |
| `src/module-demo-scope.eez-project` | The fields, the SCPI commands and the pages |
| `simulator/CMakeLists.txt` | The build of the module library, with the options of the hardware |
| `docs/how-a-scope-works.md` | How a digital scope works |

## What a real scope has that this one doesn't

- **Cursors, zoom and math** (A+B, FFT).
- **Other triggers** than the edge: pulse width, video, a serial pattern.
- **XY mode and persistence.**
- **Measurement statistics** (min, max and mean over many captures).
- **Saving waveforms** to a file, and reference waveforms.
- **A real board.** A board replaces `hw_sim.c` with the code that drives its ADC
  and FPGA (`src/hw`), and adds the SPI link, as the DCP405+ and the MIO168+ do.
