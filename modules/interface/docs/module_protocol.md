# Module protocol

This document describes how BB3+ and a module talk to each other. To learn how to
write a module, start with [module_firmware.md](module_firmware.md).

It has two parts:

- [SCPI used by BB3+](#scpi-used-by-bb3) lists the commands a module implements.
  It applies to every module.
- [Wire format](#wire-format) describes the links, frames and fields. The runtime
  `bb3-module.c` implements the frames, the fields and the USB CDC wrapping. The
  hardware part of the links (the SPI transfers and the IRQ line, the USB stack)
  is in the module. This part is needed only to debug the communication, to write
  the link code of a module or to write another runtime.

The constants are in `bb3-module.h`.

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

**Internal commands.** Commands marked *internal* below need the addressing
**Internal** in Studio. Only BB3+ calls them. They are not in the BB3+ command
tree, so external applications can't reach them. BB3+ often has its own command
with the same name (e.g. `*RST`, `INITiate`), and it calls your module from there.

**Response types.** `nr1` is an integer, `nr3` is a floating point number and
`boolean` is 0 or 1.

### Channels

| Command | Response |
|---|---|
| `SYSTem:CHANnel:CATalog?` (internal) | One `nr1` per module channel: the type of the channel |

The position in the response is the module channel index. These are the types
(`bb3_channel_type_t`):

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
respond before. The channels are not in the metadata.

- A module without this command has no channels, e.g. a module with only GUI pages.
- An unknown type counts as a failed query. BB3+ reports an error and the module
  has no channels.
- BB3+ numbers the power channels CH1, CH2 and so on, in the order of the slots.
  It gives the other channels default labels from their types, such as AIN1 or DOUT.

### Serial number

| Command | Response |
|---|---|
| `SYSTem:SNO?` (internal) | Quoted string: the serial number of the module |

BB3+ reads this when the module starts, right after `SYSTem:CHANnel:CATalog?`. It
shows the serial number on the slot settings page (data item `slot_serial_info`)
and returns it for `SYSTem:SLOT:SNO?`.

- A module without this command has no serial number. BB3+ shows "N/A".
- The serial number has at most `BB3_SERIAL_NUMBER_MAX_LENGTH` (32) characters.
  BB3+ cuts a longer one.
- `bb3_scpi_serial_number` returns the unique device ID of the MCU as hexadecimal
  digits, e.g. 24 digits for the 96-bit ID of an STM32 (`HAL_GetUIDw0` to
  `HAL_GetUIDw2`).

### Status and events

| Command | Response |
|---|---|
| `*STB?` (internal) | `nr1`, the status byte, see below |
| `STATus:INSTrument:ISUMmary?` (internal) | 4 × `nr1` for every module channel: QUES condition, QUES event, OPER condition, OPER event |
| `SYSTem:EVENt[:NEXT]?` (internal) | `nr1` type, `nr1` module channel, quoted string text |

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

`STATus:INSTrument:ISUMmary?` details:

- The bits are `BB3_QUES_...` and `BB3_OPER_...`.
- The event registers latch the bits that went to 1. This query clears them.

`SYSTem:EVENt?` details:

- The type is `BB3_EVENT_TYPE_...`, and `BB3_EVENT_TYPE_NONE` if the queue is empty.
- The channel is `BB3_SCPI_NO_CHANNEL` for an event of the whole module.
- The text doesn't contain the channel (e.g. "OCP tripped"). BB3+ adds it.

BB3+ puts the events in its event log and publishes them on MQTT. It also shows an
error on the display, with a button that opens the slot settings page of the
module. If the channel is tripped (OVP, OCP, OPP), the message closes when the trip
is cleared.

The runtime implements all of this, see
[Status and events](module_firmware.md#status-and-events).

### Trigger

BB3+ runs the trigger subsystem: `INITiate`, `TRIGger`, `ABORt`, the delay and the
trigger sources. It drives the modules with four internal commands. A module goes
through these states (`BB3_TRIGGER_STATE_...`):

```
       INITiate                *TRG + sync pulse             outputs done
IDLE -------------> INITIATED -------------------> EXECUTING -------------> FINISHED
```

`ABORt` goes back to IDLE from any state. `INITiate` is accepted in every state
except EXECUTING, so a module can go from FINISHED straight to INITIATED.

| Command | What the module does |
|---|---|
| `INITiate[:IMMediate]` (internal) | It checks its channels that are in a non-fixed trigger mode (lists, ramps, function generator). If all is well it goes to INITIATED and waits for the trigger. Otherwise it returns an error, e.g. for a tripped protection or incompatible transient modes. If all the channels are in the fixed mode, it stays IDLE. |
| `*TRG` (internal, apply on sync) | It starts at the sync pulse that follows the next `SYNC` field. All the modules triggered together start at the same moment. |
| `ABORt` (internal) | It stops the execution and goes back to IDLE. |
| `TRIGger:STATe?` (internal) | It returns `nr1`, the state. BB3+ polls this every 10 ms while the execution runs. |

The state is FINISHED when all the module outputs finished. This applies to lists
and ramps. The function generator runs until `ABORt`.

The BB3+ `INITiate` (immediate trigger, no delay) and `*TRG` return after the sync
pulse, when the module outputs have started.

While the state is INITIATED, the channels that wait for the trigger have the
OPERation bit `BB3_OPER_TRIG` set.

While the state is INITIATED or EXECUTING, the trigger modes can't be changed. The
module returns the SCPI error 308.

The runtime implements the state, `*TRG` at the sync pulse, `BB3_OPER_TRIG` and the
four commands. The module checks its channels at `INITiate` and runs its outputs,
see [Trigger](module_firmware.md#trigger).

### Reset

| Command | Details |
|---|---|
| `*RST` (internal) | The module resets its channels to their default settings. BB3+ sends this at its own `*RST` and at boot. Its `*RST` returns after the modules have reset. BB3+ also sends it when the module flow stops after an error that the flow doesn't catch. A sync follows, so an output that changes only at a sync pulse is off too. Then BB3+ puts the slot in error and stops exchanging frames until the user resyncs the slot. |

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

Three things have to match, or BB3+ misreads the channel without reporting an error:

- **Output state.** BB3+ knows that an output is off only from the status bit
  `BB3_OPER_OE_OFF`. Set it while the output is disabled.
- **`MIN` and `MAX`.** The queries of the set values need these in the **Special
  values** property of their parameter.
- **Enum names.** BB3+ reads the enum queries by the short form of the member name,
  not by its value. In Studio the response type is `discrete`. The members have to
  be:

| Query | Short forms of the enum members |
|---|---|
| `VOLTage:MODE?`, `CURRent:MODE?` | `FIX`, `LIST`, `STEP`, `FUNC` |
| `TRIGger:EXIT:CONDition?` | `OFF`, `FIRS`, `LAST`, `STAN` |

A mode BB3+ can't read counts as `FIX`.

### Lists

BB3+ keeps the lists (`LIST:VOLTage`, `:CURRent`, `:DWELl`, `:COUNt` and the list
files). It checks them against the limits before `INITiate`.

BB3+ turns the lists into a flat sequence of steps. Step k is the point k modulo
the length of the longest list, and a shorter list repeats. The module runs the
steps in real time from a small buffer, starting at the trigger, and BB3+ keeps
refilling the buffer.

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

**Underrun.** This happens when the next step isn't in the buffer at the end of a
dwell. The module then aborts the run, applies the exit condition, sets
`BB3_QUES_LIST_UNDERRUN` and pushes an error event. The output is never left
undefined.

### Function generator

The module runs the waveforms from its trigger start. BB3+ runs the function
generator page and edits the waveforms with the module commands.

First, BB3+ asks what each channel can generate:

```
SYSTem:CHANnel:FUNCtion[:CATalog]? [<channel list>]
```

The response is pairs of quoted strings: the resource type and its default label.

| Type | Resource |
|---|---|
| `U` | Voltage |
| `I` | Current |
| `UI` | Voltage or current, depending on `SOURce:FUNCtion` |
| `DIG` | A digital pin |

Then it uses these commands, and their queries:

| Resource | Commands |
|---|---|
| Voltage | `VOLTage:MODE`, `VOLTage:FUNCtion:SHAPe`, `:FREQuency`, `:PHASeshift`, `:AMPLitude`, `:OFFSet`, `:DUTY` |
| Current | The same with `CURRent` |
| Digital pin | `SOURce:DIGital:MODE`, `SOURce:DIGital:FUNCtion:...`, with the pin as the first parameter |
| `UI` resource | `SOURce:FUNCtion`, which selects voltage or current |

The queries accept `MIN`, `MAX` and `DEF`. The limits depend on the current mode
and range. The enum names follow the same rule as for the
[power channels](#power-channels):

| Query | Short forms of the enum members |
|---|---|
| `...:FUNCtion:SHAPe?` | `NONE`, `DC`, `SIN`, `HALF`, `FULL`, `TRI`, `SQU`, `PULS`, `SAWT`, `ARB` |
| `SOURce:FUNCtion?` | `VOLT`, `CURR` |

BB3+ draws the waveforms on its page with the waveform functions of the runtime
(`bb3_waveform_...` in `bb3-module.h`). The module uses the same functions, so
the output is what the page shows:

- The value at a moment depends only on the parameters and the time since the
  trigger start. A changed parameter doesn't restart the waveform. Waveforms with
  the same frequency stay their phase shift apart on all the modules.
- A new shape keeps the range of the waveform. A DC level becomes the range from 0
  to the level, and DC gets the level in the middle of the range.
- The module refuses an amplitude or an offset that would take the waveform out of
  the limits of the output.

### Measurements

YT graphs and data logging don't use SCPI for the live values (U, I, AIN, DIN). They
read sampled module fields, streamed by the module. The metadata of these fields
holds the measurement (`BB3_MEASUREMENT_...`), so BB3+ finds the stream of a channel
measurement without knowing the field name. See
[Sample streams](module_firmware.md#sample-streams).

Data logging asks for the Y range of a value with these commands:

| Value | Command |
|---|---|
| Voltage or current of a power channel | `VOLTage?`, `CURRent?` with `MIN` and `MAX` |
| Power of a power channel | `POWer:LIMit?` with `MAX` |
| Analog input | `SENSe:VOLTage:RANGe:UPPer?`, `SENSe:CURRent:RANGe:UPPer?` |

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

While calibrating, the points start from the saved calibration of the value (or
the default points of the module), and `CALibration:SAVE` saves only the values
whose points were changed. `CALibration:POINt:DATA` returns `-221` when the channel
is not in the mode the value needs (e.g. CV for the voltage). DCP405+ and MIO168+
implement these commands with the same `cal_` functions (`cal.c`, called from
`scpi.c`). They store the calibrations differently: DCP405+ writes one record
with all the values of its channel, MIO168+ one record of 64 bytes for each
calibration.

# Wire format

The rest of this document describes the data on the wire. The runtime implements
it, except the hardware part of the links. All the values are little endian.

## Links

A link is a connection between BB3+ and a module. All the links carry the same
frames.

| Link | Used for | Frame size |
|---|---|---|
| SPI | Modules in BB3+, the default link | Fixed, 1024 bytes |
| USB CDC | Modules in BB3+, an alternative to SPI | Variable, at most 4096 bytes |
| Function call | The simulator | Fixed, 4096 bytes |

### SPI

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
reply to a field always comes in a later exchange.

A board without firmware keeps IRQ low and reads as all zeros. BB3+ uses this to
detect a module without firmware.

### Slot detection

Each slot has a BOOT0 line. At boot, BB3+ turns on a pull-up on this line and reads
it. A module has a 10 kΩ pull-down on BOOT0, so the line reads low. If the line
reads high, the slot counts as empty, and BB3+ doesn't try to talk to it.

BB3+ then removes the pull-up from the occupied slots, before it resets the modules.
With the pull-up on, BOOT0 would sit at about 0.7 V, which is too high to be a safe
low level for an STM32F4.

### USB CDC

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

### Simulator

The module is a shared library. The simulator calls `bb3_get_module_library()` and
then the `transmit()` function of the returned `bb3_module_library_t` for each exchange.
See [Running in the simulator](module_firmware.md#running-in-the-simulator).

### Sync line

The sync line is one signal from BB3+ to all the modules. A sync pulse is a rising
edge, and the line stays high for at least 1 ms. There is no sync line in the
simulator, so `bb3_module_library_t.sync_pulse` replaces it.

## Frames

A frame is a sequence of protocol fields. Each field has a header and a value:

```
u16 tag      what this field is, see the table below
u32 length   the length of the value
    value
```

The frame ends at the tag `BB3_FIELD_TAG_NONE` (0) or at the frame size. So the
unused end of a fixed size frame is filled with zeros.

As an example, this frame has `SYNC_ACK` with the sequence number 7, followed by
the module field with the index 1 and the float value 2.5:

```
03 00             tag 3, SYNC_ACK
04 00 00 00       length 4
07 00 00 00       sequence number 7
51 C3             tag 50001, the module field 1
04 00 00 00       length 4
00 00 20 40       2.5
00 00 ...         tag 0, the end of the frame
```

The runtime puts the fields in a frame in this order:

1. `SYNC_ACK`
2. The assets. A frame that carries assets contains nothing else.
3. The SCPI response
4. `SYNC_REQUEST`, after `bb3_request_sync`
5. `DIAG_READING_RATE`, in a module with streams
6. The module fields
7. `FIELD_SYNC`, and then `FIELD_SAMPLES`, which fill the rest of the frame

## Fields

Tags are `BB3_FIELD_TAG_...`.

| Tag | Name | Sent by | Value |
|---|---|---|---|
| 1 | `ASSETS` | BB3+: the request, module: the assets | Blob, can span frames |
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
| 10000 | `DIAG_READING_RATE` | Module | u32, the readings per second the runtime measured, in a module with streams, shown on the BB3+ debug page |
| 50000 + index | Module field | Both | See [Module fields](#module-fields) |

### Fields with a special meaning

**Assets.** BB3+ requests the assets with an `ASSETS` field with no value. It does
this at boot, and when a slot that has never answered is tried again. A running
module that recovers from a link error is not asked again. The module answers from
the next frame on. The `ASSETS` field header has the total length, and the data
continues over as many frames as needed. BB3+ waits 1 second for the start of the
response. After a request, the runtime sends all the module fields again.

**Sync.** BB3+ uses sync to make the modules do something at the same moment:

```
BB3+                                    module
 |  ... fields ...                        |
 |------------- SYNC (seq) -------------->|  applies all the earlier fields
 |<------------ SYNC_ACK (seq) -----------|
 |  waits for all the modules,            |
 |  at most 100 ms                        |
 |======= sync pulse, rising edge =======>|  all the modules act now
```

The module sends `SYNC_ACK` after it has processed all the fields received before
`SYNC`.

**Sync request.** A module whose outputs change only at a sync pulse sends
`SYNC_REQUEST` when it changed them on its own, e.g. after a protection trip, at the
end of a list, or for the trigger output state. BB3+ then sends a sync to it, so the
change is applied. On the DCP405+ the output enable is latched this way. The MIO168+
doesn't need this field.

**Apply on sync.** A command marked "apply on sync" (e.g. `OUTPut`) is followed by
one sync to all the target modules. The sync requests received while such a command
is running join that sync. The module acts at the first pulse after the next
`SYNC` field, see [Apply on sync](module_firmware.md#apply-on-sync).

**Inhibit.** BB3+ sends `INHIBIT` when the inhibit input changes and after a
reconnect. While inhibited, the module outputs are disabled. When the inhibit is
released, they are enabled again if they were enabled before.

**All outputs off.** BB3+ sends `ALL_OUTPUTS_OFF` e.g. at a system over-temperature
and at power down. The module disables all its outputs.

**Date and time.** BB3+ sends `DATETIME` after a connect or a resync, when its clock
changes, and every hour. The runtime counts on from the value with `tick_ms`, and
the module reads the time with `bb3_datetime_now()`, e.g. for the date of a
calibration. It is the local time, the same as BB3+ shows.

## Module fields

The module fields of a module are the global variables of its EEZ Studio project
with **BB3 module field** set, in their order. The module metadata describes them:
type, direction, flags, size, name, unit and max sample rate.

The tag is `BB3_MODULE_FIELD_TAG_START` + index. The value has the type of the field
(bool, int8 to uint64, float or double), and the length is the size of that type.

BB3+ keeps a copy of all the fields. It sends the input fields it changes, and the
module sends the fields it changes.

## SCPI transport

BB3+ forwards a SCPI command to the module in `SCPI_REQUEST`, and the module answers
in `SCPI_RESPONSE`. The definitions of the commands (patterns, parameters, response)
are in the module metadata.

BB3+ sends one request per module at a time and waits for the response. So the module
needs only one request buffer and one response buffer, of `scpiMaxMessageSize` bytes
from the metadata.

### Chunks

A message can be larger than a frame, so it is sent in one or more chunks. Each chunk
is one field, with this value:

```
u16 request_id
u8  chunk_flags    BB3_SCPI_CHUNK_FIRST | BB3_SCPI_CHUNK_LAST
u8  reserved
u32 total_length   length of the whole message
u32 offset         offset of this chunk in the message
u8  data[]         part of the message
```

### Request

```
u16 command_id     index in scpiCommands of the module metadata
u8  local_channel  module channel index, BB3_SCPI_NO_CHANNEL if none
                   (bb3_scpi_command_t.channel)
u8  num_suffixes   header suffixes that are not used for addressing
i32 suffixes[num_suffixes]
u8  num_params
    params[num_params]
```

### Response

```
u8  num_errors
i16 errors[num_errors]   SCPI error codes, pushed in this order
u16 num_items
    items[num_items]
```

### Values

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

As an example, this is the message of a request with the command id 12 for the module
channel 0, with one number parameter of 5.0:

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

### Addressing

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
| `INTERNAL` | The module channel, or `BB3_SCPI_NO_CHANNEL` for the module | All are sent. BB3+ calls the command itself, e.g. `*RST`, `INITiate`, `*STB?`. |
| `BB3` | | Never sent to the module. |

A calibration password parameter is checked by BB3+ and sent as `NONE`.

## Field sample streams

A sampled module field has a flag and a max sample rate in the module metadata. The
module streams it at the period BB3+ asks for. The YT graphs and data logging read
the same stream. BB3+ requests every sampled field after it connects, so the streams
run continuously.

```
BB3+                                    module
 |------- FIELD_STREAM (period) --------->|  starts the stream
 |<-------- FIELD_SAMPLES ----------------|
 |<-------- FIELD_SAMPLES ----------------|  as much as fits in each frame
 |------------- SYNC -------------------->|
 |======= sync pulse =====================|
 |<--------- FIELD_SYNC ------------------|  where the streams were at the pulse
 |<-------- FIELD_SAMPLES ----------------|
```

### FIELD_STREAM

BB3+ sends this after it connects, after a reconnect, and when the period it needs
changes.

```
u16 field index    module field index (tag - BB3_MODULE_FIELD_TAG_START)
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
that follows the next `SYNC` field. So the streams of all the modules that got it start
at the same moment. Data logging uses this.

### FIELD_SAMPLES

The module sends consecutive samples of one field, as many as fit in the frame. The
header is `BB3_FIELD_SAMPLES_HEADER_SIZE` bytes.

```
u16 field index
u8  generation     of the FIELD_STREAM these samples belong to
u8  format         BB3_SAMPLE_FORMAT_...
u8  flags          reserved, 0
u8  reserved
u16 count          number of samples
u32 sample         number of the first sample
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
- A chunk never spans a change of the raw transform, e.g. of the current range. The
  module starts a new chunk.

An `integer` sampled field is a bit field, e.g. the digital input pins, where bit 0 is
the first pin. Its samples are `BB3_SAMPLE_FORMAT_UINT8`.

### FIELD_SYNC

Each module has its own clock, so streams of different modules slowly drift apart. BB3+
uses this field to keep them aligned. The module sends it once, after the sync pulse
that followed a `SYNC` field. It says where the streams were at that pulse.

```
u32 sync_seq       sequence number from the SYNC field
u8  count          number of streams
u8  reserved[3]
count x {
    u16 field index
    u8  generation
    u8  flags      BB3_FIELD_SYNC_FLAG_...
    u32 sample     number of the sample in progress at the pulse
    f32 fraction   part of that sample's period before the pulse, 0 to 1
}
```

A stream that started at this pulse (`BB3_FIELD_STREAM_FLAG_START_ON_SYNC`) has `sample`
0 and the flag `BB3_FIELD_SYNC_FLAG_STARTED`. Its `fraction` is close to 0: it is the
part of the first reading before the pulse, as a part of the sample period.
