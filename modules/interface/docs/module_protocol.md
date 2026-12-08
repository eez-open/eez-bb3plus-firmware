# Module protocol

This document describes how BB3+ and a module talk to each other. To learn how to
write a module, start with [module_firmware.md](module_firmware.md).

It has two parts:

- [SCPI used by BB3+](#scpi-used-by-bb3) lists the commands a module implements.
  It applies to every module.
- [Wire format](#wire-format) describes the links, frames and records. The runtime
  `bb3-module.c` implements the frames, the records and the USB CDC wrapping. The
  hardware part of the links (the SPI transfers and the IRQ line, the USB stack)
  is in the module. This part is needed only to debug the communication, to write
  the link code of a module or to write another runtime.

The constants are in `bb3-protocol.h`.

## Contents

- [SCPI used by BB3+](#scpi-used-by-bb3)
  - [Runtime commands](#runtime-commands)
  - [Response types](#response-types)
  - [How to read the examples](#how-to-read-the-examples)
  - [Channels](#channels)
    - [Example: the MIO168+ channels](#example-the-mio168-channels)
  - [Serial number](#serial-number)
    - [Example: the serial number of a slot](#example-the-serial-number-of-a-slot)
  - [Status and events](#status-and-events)
    - [Status byte and polling](#status-byte-and-polling)
    - [Channel status](#channel-status)
    - [Events](#events)
    - [Example: a poll without changes](#example-a-poll-without-changes)
    - [Example: an OCP trip](#example-an-ocp-trip)
  - [Trigger](#trigger)
    - [Trigger states](#trigger-states)
    - [Trigger commands](#trigger-commands)
    - [Example: a ramp](#example-a-ramp)
    - [Example: the BUS trigger source](#example-the-bus-trigger-source)
    - [Example: INITiate errors](#example-initiate-errors)
  - [Reset](#reset)
  - [Power channels](#power-channels)
    - [What has to match](#what-has-to-match)
    - [Example: set and measure the output](#example-set-and-measure-the-output)
  - [Lists](#lists)
    - [Steps and points](#steps-and-points)
    - [List buffer](#list-buffer)
    - [Underrun](#underrun)
    - [Example: a list run](#example-a-list-run)
    - [Example: list lengths that don't match](#example-list-lengths-that-dont-match)
  - [Function generator](#function-generator)
    - [Resources](#resources)
    - [Function generator commands](#function-generator-commands)
    - [Waveforms](#waveforms)
    - [Example: the resources of a module](#example-the-resources-of-a-module)
    - [Example: a sine on the DCP405+](#example-a-sine-on-the-dcp405)
    - [Example: the state BB3+ reads](#example-the-state-bb3-reads)
    - [Example: a digital pin of the MIO168+](#example-a-digital-pin-of-the-mio168)
  - [Data logging](#data-logging)
  - [Calibration](#calibration)
    - [Points and storage](#points-and-storage)
    - [Example: a voltage calibration](#example-a-voltage-calibration)
    - [Example: a refused point](#example-a-refused-point)
- [Wire format](#wire-format)
  - [Links](#links)
    - [SPI](#spi)
    - [Slot detection](#slot-detection)
    - [USB CDC](#usb-cdc)
    - [Simulator](#simulator)
    - [Sync line](#sync-line)
  - [Frames](#frames)
    - [Example: a frame](#example-a-frame)
    - [Record order](#record-order)
  - [Records](#records)
    - [Records with a special meaning](#records-with-a-special-meaning)
  - [Module fields](#module-fields)
  - [SCPI transport](#scpi-transport)
    - [Chunks](#chunks)
    - [Request](#request)
    - [Response](#response)
    - [Values](#values)
    - [Addressing](#addressing)
  - [Field sample streams](#field-sample-streams)
    - [FIELD_STREAM](#field_stream)
    - [FIELD_SAMPLES](#field_samples)
    - [FIELD_SYNC](#field_sync)
  - [Traces](#traces)
    - [Example: a capture of two traces](#example-a-capture-of-two-traces)

## SCPI used by BB3+

SCPI is the only standard way to control and query a module. BB3+ itself uses the
same module SCPI commands that an external application reaches through BB3+. BB3+
calls them directly, without its SCPI parser (see `module-scpi-client.h`).

BB3+ finds these commands by name in your module metadata. A module implements
only the commands of the features it has. If a command is missing, BB3+ doesn't
use that feature.

The module handles everything time critical on its own, such as protections and
faults. BB3+ only informs the user, through the GUI, the event log and the SCPI
status, and it does so with a delay.

### Runtime commands

The commands marked *runtime* below are answered by the runtime (`bb3-module.c`).
Every module has them, and they are not in your Studio project: Studio reports an
error for a command with one of these names. BB3+ sends them with fixed command
ids (`bb3_runtime_command_t`, from `BB3_RUNTIME_COMMAND_FIRST`, see
[Request](#request)). Only BB3+ calls them. They are not in the BB3+ command tree,
so external applications can't reach them. BB3+ often has its own command with
the same name (e.g. `*RST`, `INITiate`), and it calls your module from there.

Your module gives the runtime what these commands need: the channel types in
`bb3_config_t`, the callbacks `on_reset` and `get_unique_id`, the status and the
trigger. See [Step 6](module_firmware.md#step-6-connect-the-fields-to-your-code)
in module_firmware.md.

### Response types

`nr1` is an integer, `nr3` is a floating point number and `boolean` is 0 or 1.

### How to read the examples

The examples in this part were recorded in the BB3+ simulator, with a DCP405+ in
slot 1 and a MIO168+ in slot 3. A line that starts with `>` is a command, and a line
that starts with `<` is its reply. Text to the right of a line explains it and is
not part of the command.

Most examples have two parts:

- **An application** is a program connected to BB3+ over SCPI. It uses the BB3+
  channel names, such as `CH1` or `(@307)`.
- **BB3+ to the module** shows what BB3+ itself sends to the module. These
  commands use the module channel index (`ch 0`, `ch 6`), or a channel list of
  module channel indexes, see [Addressing](#addressing). The module receives
  them as binary requests, see [SCPI transport](#scpi-transport). They are shown
  here as text. The BB3+ debug log records them at level 3 (`DEBUg:LOG:LEVel 3`).
  A module command that fails is shown as `< error 304`.

### Channels

| Command | Response |
|---|---|
| `SYSTem:CHANnel:CATalog?` (runtime) | One `nr1` per module channel: the type of the channel |

The position in the response is the module channel index. The runtime returns
`bb3_config_t.channel_types`. These are the types (`bb3_channel_type_t`):

| Value | Channel type |
|---|---|
| 0 | Power |
| 1 | Digital input |
| 2 | Digital output |
| 3 | Analog input |
| 4 | Analog output |
| 5 | PWM source |
| 6 | Relay |
| 7 | Route |
| 8 | Temperature |

BB3+ reads this when the module starts, right after the assets, with a blocking
exchange. The module starts at boot, or at a resync of a slot whose module didn't
respond before. The channels are not in the metadata. When a running module sends other
assets (after a firmware update, or at a resync of a slot in error), BB3+ reads the
channels again: it loads the new assets only if the channels are the same, otherwise
BB3+ has to be restarted.

- A module with `num_channels` 0 has no channels, e.g. a module with only GUI pages.
- An unknown type counts as a failed query. BB3+ reports an error and the module
  has no channels.
- BB3+ numbers the power channels CH1, CH2 and so on, in the order of the slots.
  It gives the other channels default labels from their types, such as AIN1 or DOUT.

#### Example: the MIO168+ channels

The MIO168+ has 12 channels. BB3+ to the MIO168+:

```
> SYST:CHAN:CAT?
< 1,2,3,3,3,3,4,4,4,4,5,5
```

Module channel 0 is the digital input, 1 the digital outputs, 2 to 5 the analog
inputs, 6 to 9 the analog outputs, and 10 and 11 the PWM sources. In slot 3, an
application addresses them as `(@301)` to `(@312)`: the slot number, followed by
the module channel index + 1 in two digits. The DCP405+ returns `0`, one power
channel, and it becomes CH1.

![The 12 channels of the MIO168+ in slot 3: the answer of SYST:CHAN:CAT?, the module channel index 0 to 11, the type and the address (@301) to (@312) of each](images/channel-numbers.svg)

### Serial number

| Command | Response |
|---|---|
| `SYSTem:SNO?` (runtime) | Quoted string: the serial number of the module |

BB3+ reads this when the module starts, right after `SYSTem:CHANnel:CATalog?`. It
shows the serial number on the slot settings page (data item `slot_serial_info`)
and returns it for `SYSTem:SLOT:SNO?`.

- The runtime returns the 96-bit unique device ID from the `get_unique_id`
  callback as 24 hexadecimal digits, e.g. `HAL_GetUIDw0` to `HAL_GetUIDw2` of an
  STM32.
- A module without the `get_unique_id` callback has no serial number. The runtime
  returns the error -241 (Hardware missing) and BB3+ shows "N/A".

#### Example: the serial number of a slot

An application asks for the serial number of the MIO168+ in slot 3. BB3+ answers
with the value it read when the module started, without a call to the module:

```
> SYST:SLOT:SNO? 3
< "831A1BB94DB47CD820FB918F"
```

### Status and events

| Command | Response |
|---|---|
| `*STB?` (runtime) | `nr1`, the status byte, see below |
| `STATus:INSTrument:ISUMmary?` (runtime) | 4 × `nr1` for every module channel: QUES condition, QUES event, OPER condition, OPER event |
| `SYSTem:EVENt[:NEXT]?` (runtime) | `nr1` type, `nr1` module channel, quoted string text |

The runtime implements all of this, see
[Status and events](module_firmware.md#status-and-events).

#### Status byte and polling

The `*STB?` bits tell BB3+ what else it has to read:

| Bit | Meaning | BB3+ then calls |
|---|---|---|
| `BB3_STB_EAV` | The event queue is not empty | `SYSTem:EVENt?` |
| `BB3_STB_QUES` | A QUEStionable status of a channel changed | `STATus:INSTrument:ISUMmary?` |
| `BB3_STB_OPER` | An OPERation status of a channel changed | `STATus:INSTrument:ISUMmary?` |

So one poll is one round trip while nothing changes. BB3+ polls every 100 ms. It
also polls at once before it answers its own status queries (`*STB?`,
`STATus:...:CONDition?` and `:EVENt?`), so these show the state after the preceding
commands.

```mermaid
sequenceDiagram
    participant B as BB3+
    participant M as Module
    loop every 100 ms
        B->>M: *STB?
        M-->>B: the status byte
        opt BB3_STB_QUES or BB3_STB_OPER
            B->>M: STATus:INSTrument:ISUMmary?
            M-->>B: 4 numbers for each channel, the events cleared
        end
        opt BB3_STB_EAV
            loop until the type is NONE
                B->>M: SYSTem:EVENt?
                M-->>B: type, channel, text
            end
        end
    end
```

#### Channel status

`STATus:INSTrument:ISUMmary?` details:

- The bits are `BB3_QUES_...` and `BB3_OPER_...`.
- The event registers latch the bits that went to 1. This query clears them.

#### Events

`SYSTem:EVENt?` details:

- The type is `BB3_EVENT_TYPE_...`, and `BB3_EVENT_TYPE_NONE` if the queue is empty.
- The channel is `BB3_SCPI_NO_CHANNEL` for an event of the whole module.
- The text doesn't contain the channel (e.g. "OCP tripped"). BB3+ adds it.

BB3+ puts the events in its event log and publishes them on MQTT. For an error
event it also beeps and shows the text on the display for a short time.

#### Example: a poll without changes

While nothing changes, each poll is one command:

```
> *STB?
< 0
```

#### Example: an OCP trip

An application turns on the over-current protection of the DCP405+ with a current
limit that the load exceeds. The load in the simulator is 10 Ω, so the current
reaches 0.2 A at 2 V:

```
> INST CH1
> VOLT 5
> CURR 0.2
> CURR:PROT:STAT ON
> OUTP ON
```

The channel goes to CC. After the protection delay (`CURR:PROT:DEL?` returns
0.02 s), the module disables the output and pushes an event. The next poll, BB3+
to the DCP405+:

```
> *STB?
< 140                    BB3_STB_EAV + BB3_STB_QUES + BB3_STB_OPER
> STAT:INST:ISUM?
< 512,513,1024,1536      QUES condition, QUES event, OPER condition, OPER event
> SYST:EVEN?
< 3,0,"OCP tripped"      BB3_EVENT_TYPE_ERROR, module channel 0
> SYST:EVEN?
< 0,255,""               BB3_EVENT_TYPE_NONE: the queue is empty
```

The values of `STAT:INST:ISUM?`:

| Value | Bits |
|---|---|
| QUES condition 512 | `BB3_QUES_OCP` |
| QUES event 513 | `BB3_QUES_OCP` + `BB3_QUES_VOLT` (1). The DCP405+ sets `BB3_QUES_VOLT` in CC. |
| OPER condition 1024 | `BB3_OPER_OE_OFF`: the output is disabled |
| OPER event 1536 | `BB3_OPER_OE_OFF` + `BB3_OPER_CC` (512) |

The event log shows "Ch1 OCP tripped". The application then reads the BB3+
status, which has the same bits, and clears the protection:

```
> STAT:QUES:INST:ISUM1:COND?
< 512
> CURR:PROT:TRIP?
< 1
> OUTP:PROT:CLE
> STAT:QUES:INST:ISUM1:COND?
< 0
```

### Trigger

BB3+ runs the trigger subsystem: `INITiate`, `TRIGger`, `ABORt`, the delay and the
trigger sources. It drives the modules with four runtime commands.

#### Trigger states

A module goes through these states (`BB3_TRIGGER_STATE_...`):

```mermaid
stateDiagram-v2
    direction LR
    IDLE --> INITIATED : INITiate
    INITIATED --> EXECUTING : *TRG + sync pulse
    EXECUTING --> FINISHED : the outputs are done
    FINISHED --> INITIATED : INITiate
```

`ABORt` goes back to IDLE from any state. `INITiate` is accepted in every state
except EXECUTING, so a module can go from FINISHED straight to INITIATED.

#### Trigger commands

| Command | What the module does |
|---|---|
| `INITiate[:IMMediate]` (runtime) | It checks its channels that are in a non-fixed trigger mode (lists, ramps, function generator). If all is well it goes to INITIATED and waits for the trigger. Otherwise it returns an error, e.g. for a tripped protection or incompatible transient modes. If all the channels are in the fixed mode, it stays IDLE. |
| `*TRG` (runtime, apply on sync) | It starts at the sync pulse that follows the next `SYNC` record. All the modules triggered together start at the same moment. |
| `ABORt` (runtime) | It stops the execution and goes back to IDLE. |
| `TRIGger:STATe?` (runtime) | It returns `nr1`, the state. BB3+ polls this every 10 ms while the execution runs. |

The state is FINISHED when all the module outputs finished. This applies to lists
and ramps. The function generator runs until `ABORt`.

The BB3+ `INITiate` (immediate trigger, no delay) and `*TRG` return after the sync
pulse, when the module outputs have started.

While the state is INITIATED, the channels that wait for the trigger have the
OPERation bit `BB3_OPER_TRIG` set.

While the state is INITIATED or EXECUTING, the trigger modes can't be changed. The
module returns the SCPI error 308. In these states a channel that takes part in the
run also refuses `OUTPut ON` with 308, and `OUTPut OFF` aborts the trigger. The
calibration can't be started or stopped (308).

The runtime implements the state, `*TRG` at the sync pulse, `BB3_OPER_TRIG` and the
four commands. The module checks its channels at `INITiate` and runs its outputs,
see [Trigger](module_firmware.md#trigger).

#### Example: a ramp

An application ramps the DCP405+ output from 0 V to 10 V in 2 s:

```
> INST CH1
> VOLT:MODE STEP
> CURR:MODE STEP
> VOLT:TRIG 10
> CURR:TRIG 2
> VOLT:RAMP:DUR 2
> OUTP ON
> INIT
> MEAS:VOLT?
< 1.76
> MEAS:VOLT?             about 1 s later
< 6.795
> MEAS:VOLT?             after the ramp
< 10
```

The trigger source is `IMMediate` (the default after `*RST`), so BB3+ triggers at
once. BB3+ to the DCP405+:

```
> INIT
> TRIG:STAT?
< 1                      INITIATED
> *TRG                   apply on sync: the ramp starts at the sync pulse
> TRIG:STAT?
< 2                      EXECUTING, polled every 10 ms
> TRIG:STAT?             2 s after *TRG
< 3                      FINISHED
```

![The ramp over time: INIT, TRIG:STAT? and *TRG, then the sync pulse starts the ramp from 0 V to 10 V in 2 s. Meanwhile BB3+ polls TRIG:STAT? every 10 ms, which returns 2 until the state is FINISHED](images/trigger-ramp.svg)

#### Example: the BUS trigger source

With the trigger source `BUS`, the channel waits for `*TRG`. Meanwhile the trigger
modes can't be changed. Continuing from the ramp, a step to 5 V:

```
> VOLT:TRIG 5
> VOLT:RAMP:DUR MIN
> TRIG:SOUR BUS
> INIT
> STAT:OPER:INST:ISUM1:COND?
< 288                    BB3_OPER_TRIG (32) + BB3_OPER_CV (256)
> MEAS:VOLT?
< 10
> VOLT:MODE FIX
> SYST:ERR?
< 308,"Cannot be changed while transient trigger is initiated"
> *TRG
> MEAS:VOLT?
< 5
> STAT:OPER:INST:ISUM1:COND?
< 256                    BB3_OPER_CV
> ABOR
```

#### Example: INITiate errors

The module refuses `INITiate` if its channels can't run. The DCP405+ needs the same
trigger mode for the voltage and the current:

```
> VOLT:MODE STEP
> CURR:MODE FIX
> INIT
> SYST:ERR?
< 304,"Incompatible transient modes"
```

BB3+ to the DCP405+:

```
> INIT
< error 304
> ABOR                   BB3+ aborts all the modules
```

If all the channels are in the fixed mode, the modules stay IDLE and BB3+ returns
error 309 (Cannot initiate while in fixed mode).

### Reset

| Command | Details |
|---|---|
| `*RST` (runtime) | The runtime aborts the trigger, calls the `on_reset` callback (the module resets its channels to their default settings) and clears the event queue. BB3+ sends this at its own `*RST` and at boot. Its `*RST` returns after the modules have reset. BB3+ also sends it when the module flow stops after an error that the flow doesn't catch. A sync follows, so an output that changes only at a sync pulse is off too. Then BB3+ puts the slot in error and stops exchanging frames until the user resyncs the slot. |

### Power channels

BB3+ calls these commands for a power channel:

| Used for | Commands |
|---|---|
| Output on and off | `OUTPut[:STATe]` (apply on sync) |
| Set values | `VOLTage`, `CURRent`, and their queries with `MIN` and `MAX` |
| Checking the lists against the limits | `VOLTage:LIMit?`, `CURRent:LIMit?`, `POWer:LIMit?` |
| Trigger modes | `VOLTage:MODE`, `CURRent:MODE`, and their queries |
| The BB3+ trigger settings page | `VOLTage:TRIGgered`, `CURRent:TRIGgered`, `VOLTage:RAMP:DURation`, `CURRent:RAMP:DURation`, `OUTPut:DELay:DURation`, `OUTPut:TRIGgered`, and their queries |
| The end of a list | `TRIGger:EXIT:CONDition` (the BB3+ list editor) and its query |
| Lists | `LIST:BUFFer:...`, see [Lists](#lists) |
| Live values for MQTT | `MEASure:VOLTage?`, `MEASure:CURRent?` |
| Temperature | `MEASure:TEMPerature? [<channel list>]`, `nr3` in Celsius, or NaN if the module doesn't measure it |

BB3+ polls the temperature every second. If a channel stays above 75 °C for 30 s,
BB3+ powers down. The device list and MQTT read it too.

BB3+ doesn't call the protection commands (OVP, OCP, OPP). Your module defines them
for external applications.

A module can also define a command with the pattern of a BB3+ command whose
parameter names a temperature sensor, `SYSTem:MEASure:TEMPerature?` and
`SYSTem:TEMPerature:PROTection...`, with a channel list as that parameter. BB3+
sends the command to the module of the channel, e.g.
`SYSTem:TEMPerature:PROTection 70,(@101)`, and runs its own handler for its own
sensor `AUX`. The DCP405+ has its over-temperature protection (OTP) behind these
commands; a tripped OTP sets the QUEStionable bit `BB3_QUES_TEMP` of the channel.

#### What has to match

Three things have to match, or BB3+ misreads the channel without reporting an error:

- **Output state.** BB3+ knows that an output is off only from the status bit
  `BB3_OPER_OE_OFF`. Set it while the output is disabled.
- **`MIN` and `MAX`.** The queries of the set values need these in the **Special
  values** property of their parameter.
- **Enum names.** BB3+ reads the enum queries by the short form of the member name,
  not by its value, and sends the commands with that name. In Studio the response
  type of the query and the parameter type of the command are `discrete`. The enum
  has the members the module supports, out of:

| Command and query | Short forms of the enum members | Values |
|---|---|---|
| `VOLTage:MODE`, `CURRent:MODE` | `FIX`, `LIST`, `STEP`, `FUNC` | 0 to 3, `bb3_trigger_mode_t` |
| `TRIGger:EXIT:CONDition` | `OFF`, `FIRS`, `LAST`, `STAN` | 0 to 3, `bb3_list_stop_t` |

A mode BB3+ can't read counts as `FIX`.

Studio checks the enum names: a project with another member name, or with another
value than the type in `bb3-protocol.h` has, is an error in the **Checks** panel,
and Studio doesn't build it. The enums of the
[function generator](#function-generator) are checked the same way.

#### Example: set and measure the output

An application sets the DCP405+ output. `INST CH1` selects the channel in BB3+. The
other commands are DCP405+ commands, and BB3+ sends them to the module for CH1:

```
> INST CH1
> VOLT 5
> CURR 1
> OUTP ON
> MEAS:VOLT?
< 5
> MEAS:CURR?             10 Ω load in the simulator
< 0.5
> OUTP:MODE?
< "CV"
> VOLT? MAX
< 40
> CURR? MAX
< 5
> VOLT:MODE?
< "FIX"
> OUTP OFF
```

### Lists

BB3+ keeps the lists (`LIST:VOLTage`, `:CURRent`, `:DWELl`, `:COUNt` and the list
files). It checks them against the limits before `INITiate`.

#### Steps and points

BB3+ turns the lists into a flat sequence of steps. Each step is one voltage,
one current and one dwell time.

The lists have the same length, or a length of 1. The longest list sets the
number of points, and a list with one value gives that value to every point. For
example, with 4 voltages, 1 current and 1 dwell time there are 4 points, all with
the same current and dwell time. Other lengths, such as 4 voltages and 2 currents,
are refused: `INITiate` returns error 307 (List lengths are not equivalent).

`LIST:COUNt` sets how many times the points run, 0 means without end. So the
steps go through the points, and after the last point they continue with the
first point again.

#### List buffer

The module runs the steps in real time from a small buffer, starting at the
trigger, and BB3+ keeps refilling the buffer.

| Command | Details |
|---|---|
| `[SOURce#]:LIST:BUFFer:CAPability?` | Returns `nr1` buffer size in steps, `nr3` min dwell, `nr3` max dwell. |
| `[SOURce#]:LIST:BUFFer:DEFine <steps>,<max current>,<first U>,<first I>,<last U>,<last I>[,<cyclic length>]` | Sent before the run. See below. |
| `[SOURce#]:LIST:BUFFer:DATA <first step>,<block>` | The steps from `first step` on. The block is N × (f32 U, f32 I, f32 dwell), little endian. The module takes only the steps it needs and has room for, so BB3+ can send a chunk again. |
| `[SOURce#]:LIST:BUFFer:STATe?` | Returns `nr1` step being executed, `nr1` next step needed, `nr1` free steps in the buffer, `boolean` underrun. |

The parameters of `LIST:BUFFer:DEFine`:

| Parameter | Meaning |
|---|---|
| `steps` | The total number of steps, 0 means infinite. |
| `max current` | Selects the current range. |
| `first U`, `first I`, `last U`, `last I` | The first and the last step, for `TRIGger:EXIT:CONDition`. |
| `cyclic length` | Optional. If the steps fit in the buffer, BB3+ sends them once and the module loops over them. |

#### Underrun

An underrun happens when the next step isn't in the buffer at the end of a dwell.
The module then aborts the run, applies the exit condition, sets
`BB3_QUES_LIST_UNDERRUN` and pushes an error event. The output is never left
undefined.

#### Example: a list run

An application runs 4 voltages with the same current and dwell time, twice:

```
> INST CH1
> LIST:VOLT 1,2,3,4
> LIST:CURR 1
> LIST:DWEL 0.5
> LIST:COUN 2
> VOLT:MODE LIST
> CURR:MODE LIST
> OUTP ON
> INIT
```

These are 4 points and 8 steps, 0.5 s each. BB3+ to the DCP405+, the channel
commands for ch 0:

```
> VOLT:LIM?
< 40
> CURR:LIM?
< 5
> POW:LIM?
< 155                    BB3+ checks the lists against the limits
> INIT
> LIST:BUFF:CAP?
< 16,0.0001,65535        buffer of 16 steps, dwell from 0.1 ms to 65535 s
> LIST:BUFF:DEF 8,1,1,1,4,1,4
> LIST:BUFF:DATA 0,<block of 48 bytes>
> TRIG:EXIT:COND?
< OFF
> *TRG
```

The parameters of `LIST:BUFF:DEF`: 8 steps, the max. current 1 A, the first step
1 V and 1 A, the last step 4 V and 1 A, and the cyclic length 4. All 4 points fit
in the buffer, so BB3+ sends them once, in one `LIST:BUFF:DATA`. The block has 4
steps of 3 floats each: 1, 1, 0.5, then 2, 1, 0.5, then 3, 1, 0.5, then 4, 1, 0.5.
The module loops over them.

While the list runs, the application can read the buffer state, because
`LIST:BUFF:STAT?` is a module command:

```
> MEAS:VOLT?
< 2
> LIST:BUFF:STAT?
< 5,4,0,0                step 5: the second point (2 V) of the second pass
```

The next step needed stays 4 and the free space stays 0, because the module has
all the steps. After the last step (7), the module applies the exit condition
`OFF` and disables the output:

```
> LIST:BUFF:STAT?
< 7,4,0,0
> OUTP?
< 0
```

![The 8 steps of the list run: 1, 2, 3 and 4 V twice, 0.5 s each, then the output off. Below, the buffer of the module with the 4 steps it loops over](images/list-steps.svg)

#### Example: list lengths that don't match

With lists of 4 voltages and 2 currents, BB3+ doesn't call the module:

```
> LIST:CURR 1,0.5
> INIT
> SYST:ERR?
< 307,"List lengths are not equivalent"
```

### Function generator

The module runs the waveforms from its trigger start. BB3+ runs the function
generator page and edits the waveforms with the module commands.

#### Resources

First, BB3+ asks what each channel can generate:

```
SYSTem:CHANnel:FUNCtion[:CATalog]? [<channel list>]
```

The response is pairs of quoted strings: the resource type and its default label.
A channel without resources replies with no values.

| Type | Resource |
|---|---|
| `U` | Voltage |
| `I` | Current |
| `UI` | Voltage or current, depending on `SOURce:FUNCtion` |
| `DIG` | A digital pin |

An application can send the same query for a channel, e.g.
`SYST:CHAN:FUNC? (@307)`. For a channel without resources it gets `""`: when
the module replies to a query with no values, BB3+ sends `""`.

An application gets the resources of all the channels with one BB3+ query:

```
SYSTem:CHANnel:FUNCtion:ALL?
```

The response has three quoted strings for each resource: the channel, the type
and the label. The channel is in the `(@101)` form, also for a power channel
(`CH1` is another name for it). With no resources the response is `""`.

#### Function generator commands

For the resources, BB3+ uses these commands, and their queries:

| Resource | Commands |
|---|---|
| Voltage | `VOLTage:MODE`, `VOLTage:FUNCtion:SHAPe`, `:FREQuency`, `:PHASeshift`, `:AMPLitude`, `:OFFSet`, `:DUTY` |
| Current | The same with `CURRent` |
| Digital pin | `SOURce:DIGital:MODE`, `SOURce:DIGital:FUNCtion:...`, with the pin as the first parameter |
| `UI` resource | `SOURce:FUNCtion`, which selects voltage or current |

The page sets the mode only of the resources the module lists. A power channel
that lists `U` and `I`, like the DCP405+, gets both in the function generator
together. One that lists only `U`, like the Demo PSU, gets `VOLT:MODE FUNC`
alone, so its `INITiate` has to accept the current in `FIX`.

The queries accept `MIN`, `MAX` and `DEF`. The limits depend on the current mode
and range. The enum names follow the same rule as for the
[power channels](#what-has-to-match), and Studio checks them:

| Command and query | Short forms of the enum members | Values |
|---|---|---|
| `...:MODE` | `FIX`, `LIST`, `STEP`, `FUNC` | 0 to 3, `bb3_trigger_mode_t` |
| `...:FUNCtion:SHAPe` | `NONE`, `DC`, `SIN`, `HALF`, `FULL`, `TRI`, `SQU`, `PULS`, `SAWT`, `ARB` | 0 to 9, `bb3_waveform_shape_t` |
| `SOURce:FUNCtion` | `VOLT`, `CURR` | The module chooses |

#### Waveforms

BB3+ draws the waveforms on its page with the waveform functions of
`bb3-waveform.c` (`bb3_waveform_...` in `bb3-waveform.h`). The module uses the same functions, so
the output is what the page shows:

- The value at a moment depends only on the parameters and the time since the
  trigger start. A changed parameter doesn't restart the waveform. Waveforms with
  the same frequency stay their phase shift apart on all the modules.
- A new shape keeps the range of the waveform. A DC level becomes the range from 0
  to the level, and DC gets the level in the middle of the range.
- The module refuses an amplitude or an offset that would take the waveform out of
  the limits of the output.

![The waveform shapes DC, SIN, HALF, FULL, TRI, SQU, PULS and SAWT, two periods of each, with the range of each from the offset and the amplitude](images/waveform-shapes.svg)

#### Example: the resources of a module

When a module starts, BB3+ asks each of its channels for the resources, one
channel in each query. The parameter is a channel list with one module channel
index. The reply is a list of pairs: the type and the label. A channel without
resources replies with no values.

The DCP405+ in slot 1 has one channel, CH1. It has two resources: the voltage,
labeled `U`, and the current, labeled `I`:

```
> SYST:CHAN:FUNC?        channel list (0): CH1
< "U","U","I","I"        type U, label "U"; type I, label "I"
```

The MIO168+ in slot 3 has 12 channels, `(@301)` to `(@312)`. The module channel
index is one less than the last two digits:

```
> SYST:CHAN:FUNC?        channel list (0): (@301), DIN
<                        no values
> SYST:CHAN:FUNC?        channel list (1): (@302), DOUT, one resource per pin
< "DIG","DOUT1","DIG","DOUT2","DIG","DOUT3","DIG","DOUT4","DIG","DOUT5","DIG","DOUT6","DIG","DOUT7","DIG","DOUT8"
> SYST:CHAN:FUNC?        channel list (6): (@307), AOUT1, voltage or current
< "UI","AOUT1"
> SYST:CHAN:FUNC?        channel list (7): (@308), AOUT2, voltage or current
< "UI","AOUT2"
> SYST:CHAN:FUNC?        channel list (8): (@309), AOUT3, voltage only
< "U","AOUT3"
> SYST:CHAN:FUNC?        channel list (9): (@310), AOUT4, voltage only
< "U","AOUT4"
```

Like DIN, the channels AIN1 to AIN4 (`(@303)` to `(@306)`) and PWM1 and PWM2
(`(@311)`, `(@312)`) reply with no values. The MIO168+ has 12 resources: 8 digital pins and 4 analog
outputs.

An application gets the same resources with one query. A channel is in the
`(@101)` form, so the DCP405+ resources are on `(@101)`, not on `CH1`:

```
> SYST:CHAN:FUNC:ALL?
< "(@101)","U","U","(@101)","I","I","(@302)","DIG","DOUT1","(@302)","DIG","DOUT2",...,"(@302)","DIG","DOUT8","(@307)","UI","AOUT1","(@308)","UI","AOUT2","(@309)","U","AOUT3","(@310)","U","AOUT4"
```

Or one channel at a time. A channel without resources replies with `""`:

```
> SYST:CHAN:FUNC? CH1
< "U","U","I","I"
> SYST:CHAN:FUNC? (@307)
< "UI","AOUT1"
> SYST:CHAN:FUNC? (@301)
< ""
```

#### Example: a sine on the DCP405+

An application generates a 2 Hz sine on the DCP405+ voltage, from 3 V to 7 V
(amplitude 4 V peak to peak, offset 5 V):

```
> INST CH1
> VOLT:MODE FUNC
> CURR:MODE FUNC         the DCP405+ needs FUNC for both
> VOLT:FUNC:SHAP SIN
> VOLT:FUNC:FREQ 2
> VOLT:FUNC:AMPL 4
> VOLT:FUNC:OFFS 5
> VOLT:FUNC:AMPL? MAX
< 40
> VOLT:FUNC:AMPL 100
> SYST:ERR?
< -222,"Data out of range"
> OUTP ON
> INIT
> MEAS:VOLT?
< 6.685
> MEAS:VOLT?
< 4.255
> ABOR
> VOLT:MODE FIX
> CURR:MODE FIX
```

#### Example: the state BB3+ reads

BB3+ reads the limits and the parameters of each resource, e.g. after an
application changed something in the module. BB3+ to the DCP405+, the values after
`*RST`:

```
> VOLT:FUNC:FREQ? MIN    ch 0
< 0.01
> VOLT:FUNC:FREQ? MAX
< 200
> VOLT:FUNC:AMPL? MIN
< 0
> VOLT:FUNC:AMPL? MAX
< 40
> VOLT:FUNC:SHAP?
< DC
> VOLT:FUNC:FREQ?
< 10
> VOLT:FUNC:PHAS?
< 0
> VOLT:FUNC:DUTY?
< 25
> VOLT:FUNC:AMPL?
< 20                     the DC level
> VOLT:FUNC:OFFS?
< 0
```

The same follows for `CURR`.

#### Example: a digital pin of the MIO168+

A digital pin of the MIO168+ gets the pin number as the first parameter. These
commands use the selected channel, so the application selects `(@302)` first:

```
> INST (@302)
> SOUR:DIG:MODE 1,FUNC
> SOUR:DIG:FUNC:SHAP 1,SQU
> SOUR:DIG:FUNC:FREQ 1,10
> SOUR:DIG:FUNC:DUTY 1,25
> SOUR:DIG:FUNC:FREQ? 1,MAX
< 8000
> INIT
> ABOR
> SOUR:DIG:MODE 1,FIX
```

The MIO168+ receives `SOUR:DIG:MODE` for ch 1 with the parameters 1 and `FUNC`.

### Data logging

YT graphs and data logging don't use SCPI for the live values (U, I, AIN, DIN). They
read the sampled module fields, streamed by the module. Every sampled field can be
logged. The user chooses it by the label of the field and its channel, e.g.
`SENSe:DLOG:ITEM1 "U",(@101)`, and a bit of a bit field by the label with the bit
number, e.g. `"DIN3"`. See [Sample streams](module_firmware.md#sample-streams).

The Y range of a column is the full range of its samples: the limits of the raw
sample format of the last chunk through its transform (see
[Field sample streams](#field-sample-streams)), 0 to 1 for a bit. Data logging sends
no SCPI commands to the module.

### Calibration

The BB3+ calibration pages (opened by a module page with the BB3+ action
`show_ch_settings_cal`, for the channel the module put in the BB3+ variable
`calibration_channel`) drive the calibration of a channel with these commands. The
module keeps the points, sets its output, measures and stores the calibration; BB3+
only shows the points and the chart. The commands work on the selected channel.

| Command | Meaning |
|---|---|
| `CALibration:VALue:CATalog?` | Names of the calibrated values of the channel, e.g. `"Voltage","Current [0 - 5 A]","Current [0 - 50 mA]"`. The index in this list is the value in the commands below. |
| `CALibration:VALue <n>`, `CALibration:VALue?` | The value of the `CALibration:POINt` commands, while calibrating. The module sets what the value needs (e.g. the current range) and the level to the first point. |
| `CALibration:VALue:INFO? [<n>]` | Unit (`"V"` or `"A"`), level `min` and `max`, resolution, the most points, source (0 - the measured value is entered with `CALibration:POINt:DATA <value>`, 1 - the module measures it) and the channel mode needed (0 - any, 1 - CV, 2 - CC). |
| `CALibration:POINt:LEVel <level>`, `CALibration:POINt:LEVel?` | The level of the value: the output is set to it, not calibrated, or it is the value applied to an input. |
| `CALibration:POINt:DATA [<value>]` | Adds the point at the level, or replaces the point at that level. With the measured value, or without it when the module measures it. |
| `CALibration:POINt:DELete` | Deletes the point at the level. |
| `CALibration:POINt:CATalog? [<n>]` | The points: level and measured value of each. The edited points while calibrating, the saved calibration otherwise (none if the value is not calibrated). |
| `CALibration:POINt:MEASure?` | The value measured by the module now (not calibrated while calibrating). |
| `CALibration:DATE?` | Date of the saved calibration, seconds since 1970, 0 if unknown. |
| `CALibration[:MODE]`, `CALibration:REMark`, `CALibration:SAVE`, `CALibration:STATe`, `CALibration:CLEar` | As in BB3: start and stop, the remark, save, enable, clear. The page sends `CALibration OFF` when it is closed. |

#### Points and storage

While calibrating, the points start from the saved calibration of the value (or
the default points of the module), and `CALibration:SAVE` saves only the values
whose points were changed. `CALibration:POINt:DATA` returns `-221` when the channel
is not in the mode the value needs (e.g. CV for the voltage). DCP405+ and MIO168+
implement these commands with the same `cal_` functions (`cal.c`, called from
`scpi.c`). They store the calibrations differently: DCP405+ writes one record
with all the values of its channel, MIO168+ one record of 64 bytes for each
calibration.

#### Example: a voltage calibration

An application calibrates the DCP405+ voltage at two points. The DCP405+ starts
calibrating only with the output enabled. The measured values come from an external
meter:

```
> INST CH1
> OUTP ON
> CAL ON,"eezbb3"           the default calibration password
> CAL:VAL:CAT?
< "Voltage","Current [0 - 5 A]","Current [0 - 50 mA]"
> CAL:VAL 0
> CAL:VAL:INFO?
< "V",0,40,0.0001,2,0,1
> CAL:POIN:CAT?
< 0.3,0.3,38,38             the default points: level and measured value
> CAL:POIN:LEV?
< 0.3
> CAL:POIN:DATA 0.302
> CAL:POIN:LEV 38
> CAL:POIN:MEAS?
< 37.9997                   measured by the module, not calibrated
> CAL:POIN:DATA 38.05
> CAL:POIN:CAT?
< 0.3,0.302,38,38.05
> CAL:REM "Example"
> CAL:SAVE
> CAL OFF,"eezbb3"
> CAL:STAT?
< 1                         the saved calibration is enabled
> CAL:POIN:CAT? 0
< 0.3,0.302,38,38.05
> CAL:DATE?
< 1794956886                the time of CAL:SAVE
```

`CAL:VAL:INFO?` says: the unit is V, the level goes from 0 V to 40 V with the
resolution 0.0001, there are at most 2 points, the measured value is entered
(source 0), and the channel has to be in CV (mode 1).

#### Example: a refused point

The calibration example used a 1 kΩ load (`SIMU:LOAD 1000`, a command of the
DCP405+ simulator). With the default 10 Ω load, the channel goes to CC at 38 V,
and the point is refused:

```
> CAL:POIN:LEV 38
> OUTP:MODE?
< "CC"
> CAL:POIN:DATA 38.05
> SYST:ERR?
< -221,"Settings conflict"
```

## Wire format

The rest of this document describes the data on the wire. The runtime implements
it, except the hardware part of the links. All the values are little endian.

The fixed parts of the record values are structs in `bb3-protocol.h`, named below.
Each member is at an offset that is a multiple of its size, so a struct has no padding
and is the layout on the wire. A value can start at any byte of a frame: copy it into
the struct with `memcpy`.

### Links

A link is a connection between BB3+ and a module. All the links carry the same
frames.

| Link | Used for | Frame size |
|---|---|---|
| SPI | Modules in BB3+, the default link | Fixed, 1024 bytes |
| USB CDC | Modules in BB3+, an alternative to SPI | Variable, at most 4096 bytes |
| Function call | The simulator | Fixed, 4096 bytes |

On every link, BB3+ also marks the slot as failed when the module stops answering.
That happens after 3 requests in a row (SCPI requests, `SYNC`) get no answer in time,
if the first of them was at least 2 s ago. Any `SCPI_RESPONSE` or `SYNC_ACK`, even a
late one, starts the count again. On USB, writes succeed even while the module sends
nothing, so this check is what finds a module that stopped sending.

#### SPI

BB3+ is the SPI master. It uses SPI mode 0, 8 bits per word and a 16 MHz clock.

Every transfer is 1025 bytes in both directions: one 1024 byte frame, followed by
a CRC-8 of the frame. The CRC has the polynomial 0x07, the initial value 0 and no
reflection. The reference modules use the SPI hardware CRC unit, so their DMA
transfer length is the frame size.

The module drives an **IRQ line**, which tells BB3+ when it is ready:

1. The module prepares a frame, starts the SPI DMA and pulls IRQ low.
2. BB3+ sees IRQ low and starts the transfer.
3. When the transfer ends, the module sets IRQ high. It processes the received
   frame and goes back to step 1.

BB3+ waits at most 100 ms for IRQ to go low. After a CRC error, it waits 10 ms
before the next transfer. After 5 failed exchanges in a row, it marks the slot as
failed.

The module sends a frame it built before it saw the frame it is receiving. So a
reply to a record always comes in a later exchange.

![Three SPI exchanges over time: the module prepares a frame and pulls IRQ low, BB3+ transfers the frames in both directions, the module sets IRQ high and processes. A SCPI request of exchange 1 gets its response in exchange 2](images/spi-exchange.svg)

A board without firmware keeps IRQ low and reads as all zeros. BB3+ uses this to
detect a module without firmware.

#### Slot detection

Each slot has a BOOT0 line. At boot, BB3+ turns on a pull-up on this line and reads
it. A module has a 10 kΩ pull-down on BOOT0, so the line reads low. If the line
reads high, the slot counts as empty, and BB3+ doesn't try to talk to it.

BB3+ then removes the pull-up from the occupied slots, before it resets the modules.
With the pull-up on, BOOT0 would sit at about 0.7 V, which is too high to be a safe
low level for an STM32F4.

![The BOOT0 line at boot: the pull-up of BB3+ against the 10 kΩ pull-down of a module reads low, a slot without a module reads high](images/slot-detection.svg)

#### USB CDC

USB CDC is a byte stream, so each frame is wrapped:

```
SOF       2 bytes    0xEE 0xB3
LENGTH    u32        payload length, at most 4096
PAYLOAD   LENGTH     the frame
CRC       u16        CRC-16/CCITT-FALSE of LENGTH and PAYLOAD
```

Both sides send a frame only when they have something to send. After an invalid
frame, the receiver searches for the next SOF.

The CRC has the polynomial 0x1021, the initial value 0xFFFF, no reflection and no
final XOR. The constants are `BB3_USB_...`. The runtime wraps a frame with
`bb3_usb_wrap` and unwraps the received bytes with `bb3_usb_receive`, the CRC is
`bb3_crc16`. The module moves the bytes over USB and chooses when to send a frame.

#### Simulator

The module is a shared library. The simulator calls `bb3_get_module_library()` and
then the `transmit()` function of the returned `bb3_module_library_t` for each exchange.
See [Running in the simulator](module_firmware.md#running-in-the-simulator).

#### Sync line

The sync line is one signal from BB3+ to all the modules. A sync pulse is a rising
edge, and the line stays high for at least 1 ms. There is no sync line in the
simulator, so `bb3_module_library_t.sync_pulse` replaces it.

### Frames

A frame is a sequence of records. Each record has a header and a value:

```
u16 tag      what this record is, see the table below
u32 length   the length of the value
    value
```

The frame ends at the tag `BB3_RECORD_TAG_NONE` (0) or at the frame size. So the
unused end of a fixed size frame is filled with zeros. A record never goes past
the end of its frame: what is larger than a frame, like the assets or a long SCPI
message, goes in chunks, a record in each frame.

#### Example: a frame

This frame has `SYNC_ACK` with the sequence number 7, followed by the record of the
module field with the index 1 and the float value 2.5:

```
03 00             tag 3, SYNC_ACK
04 00 00 00       length 4
07 00 00 00       sequence number 7
51 C3             tag 50001, the module field 1
04 00 00 00       length 4
00 00 20 40       2.5
00 00 ...         tag 0, the end of the frame
```

#### Record order

The runtime puts the records in a frame in this order:

1. `SYNC_ACK`
2. `FIRMWARE_INFO` and the assets. A frame that carries assets contains nothing else.
3. The SCPI response
4. `SYNC_REQUEST`, after `bb3_sync_request`
5. `COUPLING_ACK`, after a `COUPLING`
6. `DIAG_READING_RATE`, in a module with streams
7. The module fields
8. `TRACE_DATA`, in a module with traces
9. `FIELD_SYNC`, and then `FIELD_SAMPLES`, which fill the rest of the frame

![A record is a tag, a length and the value. The example frame byte by byte: SYNC_ACK with the sequence number 7, the module field 1 with 2.5, then tag 0. Below, a frame from a module with its records in their order](images/frame-layout.svg)

### Records

Tags are `BB3_RECORD_TAG_...`.

| Tag | Name | Sent by | Value |
|---|---|---|---|
| 1 | `ASSETS` | BB3+: the request, module: a chunk of the assets | BB3+: none. Module: `bb3_assets_chunk_header_t` and the chunk, see [Assets](#assets) |
| 2 | `SYNC` | BB3+ | u32 sequence number |
| 3 | `SYNC_ACK` | Module | u32 sequence number from `SYNC` |
| 4 | `SCPI_REQUEST` | BB3+ | See [SCPI transport](#scpi-transport) |
| 5 | `SCPI_RESPONSE` | Module | See [SCPI transport](#scpi-transport) |
| 13 | `SYNC_REQUEST` | Module | None |
| 14 | `INHIBIT` | BB3+ | u8, 1 means inhibited |
| 15 | `ALL_OUTPUTS_OFF` | BB3+ | None |
| 16 | `FIELD_STREAM` | BB3+ | See [Field sample streams](#field-sample-streams) |
| 17 | `FIELD_SAMPLES` | Module | See [Field sample streams](#field-sample-streams) |
| 18 | `FIELD_SYNC` | Module | See [Field sample streams](#field-sample-streams) |
| 19 | `DATETIME` | BB3+ | u32, BB3+ local time in seconds since 1970-01-01 |
| 20 | `COUPLING` | BB3+ | u8 the coupling role of the module (`bb3_coupling_role_t`), u8 the coupling type (`bb3_coupling_type_t`) |
| 21 | `COUPLING_ACK` | Module | u8, the role the module took |
| 22 | `FIRMWARE_INFO` | Module | `bb3_firmware_info_t`, before the assets |
| 23 | `ACTION` | BB3+ | u16 the module action id, i32 the list index (-1 for none), see [Action](#action) |
| 24 | `TRACE_DATA` | Module | See [Traces](#traces) |
| 10000 | `DIAG_READING_RATE` | Module | u32, the readings per second the runtime measured, in a module with streams, shown on the BB3+ debug page |
| 50000 + index | Module field | Both | See [Module fields](#module-fields) |

#### Records with a special meaning

##### Assets

BB3+ requests the assets with an `ASSETS` record with no value. It does this at boot,
and when a slot that has never answered is tried again. A running module that
recovers from a link error is not asked again. The module answers from the next
frame on, and starts from the beginning if it was already sending them. The assets
go in chunks, one `ASSETS` record in each frame, in order. The value of the record
is `bb3_assets_chunk_header_t` and then the chunk:

```
u32 total_length   the length of the assets
u32 offset         where the chunk is in the assets
    data           as much of the assets as fits in the frame
```

The first frame has `FIRMWARE_INFO` and the chunk with the offset 0. The frames with
the assets have nothing else, and after the last one the runtime sends all the
module fields again. The request also stops the sample streams: BB3+ asks again for
the ones it needs, with the generations from 1 (see [FIELD_STREAM](#field_stream)). BB3+ waits 1 second for the first chunk and skips everything
before it: the frames the module built before it got the request can have other
records, or chunks of assets it sent before. A chunk with the offset 0 starts the
assets again.

![BB3+ requests the assets in frame 1. The module answers from frame 2 on: FIRMWARE_INFO and the chunk at the offset 0, then a chunk in each frame and nothing else, then all the module fields](images/assets-chunks.svg)

If the assets don't arrive (no response, a lost frame, or assets BB3+ can't load),
BB3+ doesn't start the module: the slot shows "Start failed", and Resync asks again.
A chunk that doesn't continue the assets means a lost frame. The module goes on
sending the rest of the assets, and BB3+ skips these `ASSETS` records when the link
runs again.

##### Firmware info

The module sends `FIRMWARE_INFO` in the same frame, before the first `ASSETS` record:
the [firmware description](module_firmware.md#firmware-description) that is also in
its image. Its layout never changes, so every BB3+ can read it. Its `metadata_version`
is the version of the module interface: the layout of the assets and the records of
the frames. BB3+ starts the module only if it is the number BB3+ knows. Otherwise the
slot shows "Update needed", also if BB3+ can't read the assets, and BB3+ uses nothing
of the module until its firmware is updated. The same happens if the module doesn't
send the record.

##### Sync

BB3+ uses sync to make the modules do something at the same moment:

```mermaid
sequenceDiagram
    participant B as BB3+
    participant M1 as Module 1
    participant M2 as Module 2
    B->>M1: ... records ...
    B->>M1: SYNC (seq)
    B->>M2: SYNC (seq)
    Note over M1,M2: apply all the earlier records
    M1-->>B: SYNC_ACK (seq)
    M2-->>B: SYNC_ACK (seq)
    Note over B: waits for all the modules,<br/>at most 100 ms
    B-)M1: sync pulse, rising edge
    B-)M2: sync pulse, rising edge
    Note over M1,M2: all the modules act now
```

The module sends `SYNC_ACK` after it has processed all the records received before
`SYNC`.

##### Sync request

A module whose outputs change only at a sync pulse sends `SYNC_REQUEST` when it
changed them on its own, e.g. after a protection trip, at the end of a list, or for
the trigger output state. BB3+ then sends a sync to it, so the change is applied. On
the DCP405+ the output enable is latched this way. The MIO168+ doesn't need this
record.

##### Apply on sync

A command marked "apply on sync" (e.g. `OUTPut`) is followed by one sync to all the
target modules. The sync requests received while such a command is running join that
sync. The module acts at the first pulse after the next `SYNC` record, see [Apply on
sync](module_firmware.md#apply-on-sync).

##### Action

BB3+ sends `ACTION` when a GUI page of the module runs a
[module action](module_firmware.md#module-actions). The value is 6 bytes:
the id of the action (`MODULE_ACTION_...`, the position of the action
among the native actions of the project) and the index of the list element
of the widget that ran it, -1 if none. The runtime calls `on_action` with
both.

In a frame from BB3+, the `ACTION` records come after the module fields
that were set before the action, and before the SCPI request. The runtime
handles the records in the order of the frame, so the module applies those
fields before it runs the action. The module doesn't answer an `ACTION`
record.

##### Inhibit

BB3+ sends `INHIBIT` when the inhibit input changes and after a reconnect. While
inhibited, the module outputs are disabled. When the inhibit is released, they are
enabled again if they were enabled before.

##### All outputs off

BB3+ sends `ALL_OUTPUTS_OFF` e.g. at a system over-temperature and at power down.
The module disables all its outputs.

##### Date and time

BB3+ sends `DATETIME` after a connect or a resync, when its clock changes, and every
hour. The runtime counts on from the value with `tick_ms`, and the module reads the
time with `bb3_datetime_now()`, e.g. for the date of a calibration. It is the local
time, the same as BB3+ shows.

##### Coupling

BB3+ sends `COUPLING` when it couples the module (`INSTrument:COUPle:TRACking`),
uncouples it, and after a connect or a resync. When the role changes, the module
switches the outputs of its power channels off and shows the role on its coupled LED
(the `on_coupling` callback), then the runtime answers with `COUPLING_ACK` and the
role. BB3+ switches the mainboard relays only after all the modules of the coupling
confirmed their role, and when it uncouples, it releases the relays first and then
sets the role `NONE`. So the relays never switch while an output of a coupled module
is on.

```mermaid
sequenceDiagram
    participant B as BB3+
    participant L as Module in slot 1
    participant F as Module in slot 2
    B->>L: COUPLING LEADER, PARALLEL
    B->>F: COUPLING FOLLOWER, PARALLEL
    Note over L,F: on_coupling: the power outputs off,<br/>the role on the coupled LED
    L-->>B: COUPLING_ACK LEADER
    F-->>B: COUPLING_ACK FOLLOWER
    Note over B: all confirmed:<br/>switches the relays
    Note over B,F: to uncouple, BB3+ releases the relays first,<br/>then sends COUPLING NONE
```

In series and parallel the two modules are the `LEADER` and the `FOLLOWER`. While
they have these roles:

- **Coupling fields:** a module field with the flag `COUPLING_FROM_LEADER` that the
  leader sends is copied to the field with the same name in the follower, and one
  with `COUPLING_FROM_FOLLOWER` the other way. The copy is put in the frames to the
  other module like a field set by BB3+. The value the reading module sends back is
  ignored, so a value that module had before the copy arrived doesn't overwrite the
  new one. A value BB3+ sets in the writing module is copied in the same way.
- **Sync:** a sync requested by one of the two (`SYNC_REQUEST`, or a command with
  "apply on sync") goes to both. The copied coupling fields are in the frames before
  the `SYNC` record, so both modules have them before the pulse, and they apply the
  change at the same pulse.
- **Trigger and lists:** both modules get `INITiate` and `*TRG`. BB3+ feeds the
  follower the leader's list, the voltage halved in series and the current in
  parallel, and checks only the leader's list.

### Module fields

The module fields of a module are the global variables of its EEZ Studio project
with **Module field** turned on, in their order. The module metadata describes them:
type, flags, size, name, unit and max sample rate, for a sampled field
its label, color, channel and number of bits, and for a trace field its number of
points.

The tag of the record with the value of a field is `BB3_RECORD_TAG_MODULE_FIELD_START`
+ its index. The value has the type of the field (bool, int8 to uint64, float or
double), and the length is the size of that type.

BB3+ keeps a copy of all the fields. It sends the fields it changes, and the
module sends the fields it changes. Every field goes both ways.

The value of a trace field (`BB3_FIELD_FLAG_TRACE`) is never sent. The module sends
its traces instead, see [Traces](#traces).

### SCPI transport

BB3+ forwards a SCPI command to the module in `SCPI_REQUEST`, and the module answers
in `SCPI_RESPONSE`. The definitions of the commands (patterns, parameters, response)
are in the module metadata.

BB3+ sends one request per module at a time and waits for the response. So the module
needs only one request buffer and one response buffer, of `scpiMaxMessageSize` bytes
from the metadata.

#### Chunks

A message can be larger than a frame, so it is sent in one or more chunks. Each chunk
is one record. Its value is the header `bb3_scpi_chunk_header_t`, then the data:

```
u16 request_id
u8  flags          BB3_SCPI_CHUNK_FIRST | BB3_SCPI_CHUNK_LAST
u8  reserved
u32 total_length   length of the whole message
u32 offset         offset of this chunk in the message
u8  data[]         part of the message
```

#### Request

```
u16 command_id     index in scpiCommands of the module metadata, or a
                   runtime command (bb3_runtime_command_t)
u8  local_channel  module channel index, BB3_SCPI_NO_CHANNEL if none
                   (bb3_scpi_command_t.channel)
u8  num_suffixes   header suffixes that are not used for addressing
i32 suffixes[num_suffixes]
u8  num_params
    params[num_params]
```

The runtime commands have the ids from `BB3_RUNTIME_COMMAND_FIRST` (0xFF00) up,
see [Runtime commands](#runtime-commands). Their requests have
`BB3_SCPI_NO_CHANNEL`, no suffixes and no parameters. The runtime answers them
and doesn't pass them to `module_scpi_dispatch`.

#### Response

```
u8  num_errors
i16 errors[num_errors]   SCPI error codes, pushed in this order
u16 num_items
    items[num_items]
```

#### Values

Each parameter and response item is a u8 wire type (`BB3_SCPI_WIRE_TYPE_...`)
followed by the value:

| Wire type | Value |
|---|---|
| `NONE` | No value. An optional parameter that wasn't given. |
| `INT32` | i32 |
| `NUMBER` | u8 special (`BB3_SCPI_NUMBER_...`), f64 value in the base unit |
| `BOOL` | u8 |
| `CHOICE` | i32 enum member value |
| `STRING`, `RAW` | u16 length, then the bytes, not NUL terminated |
| `BLOCK` | u32 length, then the bytes |
| `CHANNEL_LIST` | u8 count, then count × u8 module channel index |
| `LIST` | u16 count, then count × (u8 wire type + value). Parameters only. |

##### Example: a request

This is the message of a request with the command id 12 for the module channel 0,
with one number parameter of 5.0:

```
0C 00                     command_id 12
00                        local_channel 0
00                        num_suffixes 0
01                        num_params 1
02                        wire type NUMBER
00                        special BB3_SCPI_NUMBER_VALUE
00 00 00 00 00 00 14 40   5.0
```

The response with no errors and no items is `00 00 00`.

#### Addressing

BB3+ translates the addressing of a command into module channel indexes. The addressing
is `BB3_SCPI_ADDRESSING_...` in the metadata.

| Addressing | `local_channel` | Parameters and suffixes |
|---|---|---|
| `CHANNEL_LIST_PARAM` | `BB3_SCPI_NO_CHANNEL` | The `CHANNEL_LIST` parameter has module channel indexes. If the user didn't give it, it has the selected channel. |
| `POWER_CHANNEL_PARAM` | The channel | That parameter is sent as `NONE`. |
| `POWER_CHANNEL_SUFFIX` | The channel | That suffix is not sent. |
| `SLOT_SUFFIX` | `BB3_SCPI_NO_CHANNEL` | That suffix is not sent. |
| `SELECTED` | The selected channel | All are sent. |
| `MODULE` | `BB3_SCPI_NO_CHANNEL` | All are sent. |
| `BB3` | | Never sent to the module. |

A calibration password parameter is checked by BB3+ and sent as `NONE`.

##### Example: addressing

What the modules receive for some commands of an application. CH1 is the DCP405+ in
slot 1, `(@301)` to `(@312)` are the MIO168+ channels in slot 3.

| Application | Module | `local_channel` | Parameters |
|---|---|---|---|
| `INST CH1`, then `VOLT 5` | DCP405+ | 0 | 5 |
| `SOUR1:VOLT 4` | DCP405+ | 0 | 4 (the suffix 1 is not sent) |
| `MEAS:VOLT? CH1` | DCP405+ | `BB3_SCPI_NO_CHANNEL` | channel list (0) |
| `OUTP ON,CH1` | DCP405+ | `BB3_SCPI_NO_CHANNEL` | 1, channel list (0) |
| `INST (@307)`, then `VOLT 2.5` | MIO168+ | 6 | 2.5 |
| `OUTP ON,(@307)` | MIO168+ | `BB3_SCPI_NO_CHANNEL` | 1, channel list (6) |
| `MEAS:DIG? (@301)` | MIO168+ | `BB3_SCPI_NO_CHANNEL` | channel list (0) |
| `INST (@302)`, then `SOUR:DIG:MODE 1,FUNC` | MIO168+ | 1 | 1, `FUNC` |

A command without a channel list parameter takes the channel only from the
suffix or the selected channel. `VOLT 3.3,CH1` returns -108 (Parameter not
allowed).

### Field sample streams

A sampled module field has a flag, a max sample rate, a label, a color, a channel and,
for a bit field, the number of bits in the module metadata. The
module streams it at the period BB3+ asks for. The YT graphs and data logging read
the same stream. BB3+ requests every sampled field after it connects, so the streams
run continuously.

```mermaid
sequenceDiagram
    participant B as BB3+
    participant M as Module
    B->>M: FIELD_STREAM (period)
    Note right of M: starts the stream
    M-->>B: FIELD_SAMPLES
    M-->>B: FIELD_SAMPLES
    Note right of M: as much as fits in each frame
    B->>M: SYNC
    B-)M: sync pulse
    M-->>B: FIELD_SYNC
    Note right of M: where the streams were at the pulse
    M-->>B: FIELD_SAMPLES
```

#### FIELD_STREAM

BB3+ sends this after it connects, after a reconnect, and when the period it needs
changes. The value is `bb3_field_stream_record_t`:

```
u16 field_index    module field index (tag - BB3_RECORD_TAG_MODULE_FIELD_START)
u8  generation     incremented by BB3+ for every FIELD_STREAM of the field
u8  flags          BB3_FIELD_STREAM_FLAG_...
f32 period         seconds between the samples
```

BB3+ doesn't ask for a period shorter than 1 / max sample rate. A period of 0 stops
the stream in the runtime, but BB3+ doesn't use this at present.

The module then restarts the stream:

- It sends every reading of the field as a sample, whatever the period. The period
  in `FIELD_SAMPLES` is the time of one reading. The module only chooses its
  reading rate by the period, and BB3+ averages the samples over the periods it
  needs.
- It numbers the samples from 0 again.
- It drops the samples not sent yet.

With `BB3_FIELD_STREAM_FLAG_START_ON_SYNC`, the first sample starts at the sync pulse
that follows the next `SYNC` record. So the streams of all the modules that got it start
at the same moment. Data logging uses this.

#### FIELD_SAMPLES

The module sends consecutive samples of one field, as many as fit in the frame. The
value is the header `bb3_field_samples_header_t`, the transform
`bb3_field_samples_transform_t` for a raw format, then the samples:

```
u16 field_index
u8  generation     of the FIELD_STREAM these samples belong to
u8  format         BB3_SAMPLE_FORMAT_...
u8  flags          reserved, 0
u8  reserved
u16 count          number of samples
u32 first_sample   number of the first sample
f32 period         seconds between the samples, as produced
[f32 offset, f32 scale]   raw formats only
count x sample
```

BB3+ ignores the samples of other generations.

| Format | Sample | Value |
|---|---|---|
| `BB3_SAMPLE_FORMAT_INT16` | i16, raw | offset + scale × sample |
| `BB3_SAMPLE_FORMAT_INT24` | i24, raw | offset + scale × sample |
| `BB3_SAMPLE_FORMAT_UINT8` | u8 | The bit pattern of a bit field |

What a sample means:

- A sample is one reading: the raw value of the field, or for a bit field the
  state of the pins.
- A jump in the sample number means the samples in between were lost: the module
  buffer overflowed, or the readings were not valid (e.g. while a range settles).
  BB3+ treats them as NaN.
- The sample numbers wrap around after 2^32, e.g. after 9.3 hours at 128 kSPS. A
  stream runs for any time.
- A chunk never spans a change of the raw transform, e.g. of the current range. The
  module starts a new chunk.

An `integer` sampled field is a bit field, e.g. the digital input pins, where bit 0 is
the first pin. Its samples are `BB3_SAMPLE_FORMAT_UINT8`.

#### FIELD_SYNC

Each module has its own clock, so streams of different modules slowly drift apart. BB3+
uses this record to keep them aligned. The module sends it once, after the sync pulse
that followed a `SYNC` record. It says where the streams were at that pulse. The
value is the header `bb3_field_sync_header_t`, then one `bb3_field_sync_entry_t` for
each stream:

```
u32 sync_seq       sequence number from the SYNC record
u8  count          number of streams
u8  reserved[3]
count x {
    u16 field_index
    u8  generation
    u8  flags      BB3_FIELD_SYNC_FLAG_...
    u32 sample     number of the sample in progress at the pulse
    f32 fraction   part of that sample's period before the pulse, 0 to 1
}
```

A stream that started at this pulse (`BB3_FIELD_STREAM_FLAG_START_ON_SYNC`) has `sample`
0 and the flag `BB3_FIELD_SYNC_FLAG_STARTED`. Its `fraction` is close to 0: it is the
part of the first reading before the pulse, as a part of the sample period.

![The readings of two modules with different clocks at a sync pulse: for each, the sample in progress at the pulse and the part of it before the pulse](images/field-sync.svg)

### Traces

A trace field (the flag `BB3_FIELD_FLAG_TRACE`, a `uint32` field) carries a
waveform the module captured, reduced to the points of a chart, see
[Traces](module_firmware.md#traces) in the module guide. The module metadata gives
its number of points (`tracePoints`, at most `BB3_TRACE_MAX_POINTS`, 2048).

The module sends a **capture**: the traces of all its trace fields, in
`TRACE_DATA` records. A trace takes as many records as it needs, in the order of its
points, and a capture can take several frames. The value of a record is the header
`bb3_trace_data_header_t`, then `count` points:

```
u16 field_index    the trace field
u8  format         bb3_trace_format_t
u8  flags          BB3_TRACE_FLAG_...
u32 capture        the number of the capture, chosen by the module
u16 num_points     of the whole trace, 0: no trace
u16 first_point    the first point of this record
u16 count          the points in this record
u16 reserved
count x point
```

| Format | Point |
|---|---|
| `BB3_TRACE_FORMAT_MIN_MAX_I16` | i16 min, i16 max, in 1/1000 of a division (`BB3_TRACE_UNITS_PER_DIVISION`), 0 in the middle of the chart, positive up |

A point with min > max has no data (`BB3_TRACE_EMPTY_MIN`, `BB3_TRACE_EMPTY_MAX`).
A trace with `num_points` 0 has one record without points, and clears the trace.

The last record of a capture has the flag `BB3_TRACE_FLAG_LAST`. Then BB3+ shows the
traces of the capture all at once, those whose points all arrived. A trace with a
missing record keeps the trace BB3+ showed before. BB3+ sets its copy of the value of
each shown trace field to the capture number.

A new capture can start before the last one is complete. Then the link starts the
new capture from its first record, and BB3+ drops the records of the old one. After
BB3+ asks for the assets, the module sends its last capture again.

#### Example: a capture of two traces

A scope with two trace fields, 50 and 51, of 601 points each. A point takes 4 bytes,
so a trace is 2404 bytes, and over SPI a frame is 1024 bytes. Each record takes the
points that fit in the room the frame has left after the records before it. The
capture 17 can then be these records, the counts depending on that room:

```
TRACE_DATA  field 50, capture 17, num_points 601, first_point 0,   count 180
--- next frame ---
TRACE_DATA  field 50, capture 17, num_points 601, first_point 180, count 245
--- next frame ---
TRACE_DATA  field 50, capture 17, num_points 601, first_point 425, count 176
TRACE_DATA  field 51, capture 17, num_points 601, first_point 0,   count 63
--- next frame ---
TRACE_DATA  field 51, capture 17, num_points 601, first_point 63,  count 245
--- next frame ---
TRACE_DATA  field 51, capture 17, num_points 601, first_point 308, count 245
--- next frame ---
TRACE_DATA  field 51, capture 17, num_points 601, first_point 553, count 48, flags LAST
```

![The six frames of the capture: the TRACE_DATA records of the fields 50 and 51 after the other records of each frame. Below, the points of each trace and the frame that carried them](images/trace-records.svg)

With channel 2 turned off, the second trace is one record without points:

```
TRACE_DATA  field 51, capture 18, num_points 0, first_point 0, count 0, flags LAST
```
