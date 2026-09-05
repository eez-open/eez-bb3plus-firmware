# Module protocol

How BB3+ and a module talk to each other: the frames, the predefined fields and
the SCPI commands BB3+ uses. The constants are in `bb3-module.h`. The runtime
`bb3-module.c` handles the frames and the fields, so a module firmware normally
needs only [SCPI used by BB3+](#scpi-used-by-bb3). See
[module_firmware.md](module_firmware.md) for how to write a module.

## Frames

A frame is a sequence of fields (u16 tag, u32 length, value), ended by
`BB3_FIELD_TAG_NONE` or the frame size. All values are little endian. The frames
go over the links with BB3+: SPI, USB CDC or the simulator `transmit()`.

The runtime puts the fields in a frame in this order: `SYNC_ACK`, the assets
(nothing else in the frames carrying them), the SCPI response, the module fields
(`put_fields` callback), `DIAG_SPI_TRANSFER_RATE` (`bb3_link_t.transfer_rate`,
measured by the module), the custom fields and the field samples, which fill the
rest.

## Fields

| Tag | Name | Sent by | Value |
|---|---|---|---|
| 1 | `ASSETS` | BB3+: request; module: the assets | blob, can span more frames |
| 2 | `SYNC` | BB3+ | u32 sequence number |
| 3 | `SYNC_ACK` | module | u32 sequence number from `SYNC` |
| 4 | `SCPI_REQUEST` | BB3+ | [SCPI transport](#scpi-transport) |
| 5 | `SCPI_RESPONSE` | module | [SCPI transport](#scpi-transport) |
| 13 | `SYNC_REQUEST` | module | none |
| 14 | `INHIBIT` | BB3+ | u8, 1 - inhibited |
| 15 | `ALL_OUTPUTS_OFF` | BB3+ | none |
| 16 | `FIELD_STREAM` | BB3+ | [Field sample streams](#field-sample-streams) |
| 17 | `FIELD_SAMPLES` | module | [Field sample streams](#field-sample-streams) |
| 18 | `FIELD_SYNC` | module | [Field sample streams](#field-sample-streams) |
| 10000 | `DIAG_ADC_SPS_RATE` | module | u32, measured ADC samples per second |
| 10001 | `DIAG_SPI_TRANSFER_RATE` | module | u32, measured SPI transfers per second |
| 50000 + index | custom field | both | see [Custom fields](#custom-fields) |

**Sync.** Before a sync pulse BB3+ sends `SYNC` and waits for `SYNC_ACK` with the
same sequence number. The module sends `SYNC_ACK` after it has processed all the
fields received before `SYNC`.

**Sync request.** The module sends `SYNC_REQUEST` when it changed its outputs on
its own (e.g. protection trip, end of the list, trigger output state). BB3+ sends
a sync to it, so the change is applied (e.g. the output enable is latched by the
sync pulse). The commands marked "apply on sync" (e.g. `OUTPut`) are followed by
one sync to all the target modules, the requests received while such a command
is executed are joined to it.

**Inhibit.** BB3+ sends `INHIBIT` when the inhibit input changes and after
(re)connect. While inhibited, the module outputs are disabled, and they are
enabled again (if they were enabled) when the inhibit is released.

**All outputs off.** BB3+ sends `ALL_OUTPUTS_OFF` e.g. on the system OTP and
power down, the module disables all its outputs.

## Custom fields

The custom fields of a module are the global variables of its EEZ Studio project
with "BB3 module field" set, in their order, described in the module metadata
(type, direction, flags, size, name, unit, max sample rate). The tag is
`BB3_CUSTOM_FIELD_TAG_START` + index. The value is the type of the field (bool,
int8 .. uint64, float, double), its size is the field length.

BB3+ keeps a copy of all the fields and sends the input fields it changes, the
module sends the fields it changes.

## SCPI transport

BB3+ forwards a SCPI command to the module in `SCPI_REQUEST`, the module answers
in `SCPI_RESPONSE`. The command definitions (patterns, parameters, response) are
in the module metadata (assets).

A message (request or response body) can be larger than the frame, so it is sent
in one or more chunks, each chunk is one field:

```
u16 request_id
u8  chunk_flags   BB3_SCPI_CHUNK_FIRST | BB3_SCPI_CHUNK_LAST
u8  reserved
u32 total_length  length of the whole message body
u32 offset        offset of this chunk in the message body
u8  data[]        chunk of the message body
```

Request body:

```
u16 command_id    index in the module metadata scpiCommands
u8  local_channel module channel index, BB3_SCPI_NO_CHANNEL if none
u8  num_suffixes  header suffixes not used for addressing
i32 suffixes[num_suffixes]
u8  num_params
params[num_params]
```

Response body:

```
u8  num_errors
i16 errors[num_errors]   SCPI error codes, pushed in this order
u16 num_items
items[num_items]
```

Each param and item is u8 wire type (`BB3_SCPI_WIRE_TYPE_...`) + value:

```
NONE          no value, optional parameter not given
INT32         i32
NUMBER        u8 special (BB3_SCPI_NUMBER_...), f64 value in base unit
BOOL          u8
CHOICE        i32 enum member value
STRING, RAW   u16 length + bytes (not NUL terminated)
BLOCK         u32 length + bytes
CHANNEL_LIST  u8 count + count x u8 module channel index
LIST          u16 count + count x (u8 wire type + value), params only
```

BB3+ translates the addressing of the command into module channel indexes: with
`POWER_CHANNEL_PARAM` addressing that parameter is sent as `NONE` and the channel
is in `local_channel`, with `POWER_CHANNEL_SUFFIX` and `SLOT_SUFFIX` addressing
that suffix is not sent, with `SELECTED` addressing the selected channel is in
`local_channel`, and a `CHANNEL_LIST` parameter contains module channel indexes.
With `INTERNAL` addressing the module implements the command and BB3+ calls it
itself (e.g. `*RST`, `INITiate`, `*STB?`) with the module channel in
`local_channel` (`BB3_SCPI_NO_CHANNEL` for the module), the command is not in the
BB3+ command tree.

BB3+ sends one request per module at a time and waits for the response, so the
module needs only one request and one response buffer (`scpiMaxMessageSize` from
the metadata).

## Field sample streams

A sampled custom field (flag `MODULE_FIELD_FLAG_SAMPLED` in the module metadata,
with its max sample rate) is streamed by the module at the period BB3+ asks for.
The YT graphs and the data logging read the same stream.

`FIELD_STREAM` (BB3+) is sent when the period BB3+ needs changes and after
(re)connect:

```
u16 field index   custom field index (tag - BB3_CUSTOM_FIELD_TAG_START)
u8  generation    incremented by BB3+ for every FIELD_STREAM of the field
u8  flags         BB3_FIELD_STREAM_FLAG_...
f32 period        seconds between the samples, 0 stops the stream
```

The module (re)starts the stream: it rounds the period to one it can produce (not
shorter than 1 / max sample rate), starts the sequence numbers from 0 and drops
the samples not sent yet. With `BB3_FIELD_STREAM_FLAG_START_ON_SYNC` the first
sample starts at the sync pulse that follows the next `SYNC` field, so the streams
of all the modules that got it start at the same moment (data logging).

`FIELD_SAMPLES` (module) has consecutive samples of one field, as many as fit in
the frame (`BB3_FIELD_SAMPLES_HEADER_SIZE` bytes of header):

```
u16 field index
u8  generation    of the FIELD_STREAM the samples belong to, BB3+ ignores the
                  chunks of the other generations
u8  format        BB3_SAMPLE_FORMAT_...
u8  flags         reserved, 0
u8  reserved
u16 count         number of samples
u32 seq           sequence number of the first sample
f32 period        seconds between the samples, as produced
[raw formats only: f32 offset, f32 scale, value = offset + scale * raw]
count x sample, little endian
```

A sample is the average of the field value over its period (the value at the end
of the period for the fields that are not measured). A sequence number jump means
the samples in between were lost (the module buffer overflowed). A chunk never
spans a change of the raw transform (e.g. the current range), the module starts a
new chunk.

An integer sampled field is a bit field (e.g. the digital input pins, bit 0 is the
first pin): its samples are `BB3_SAMPLE_FORMAT_UINT8`, the state at the end of the
period, and BB3+ asks for it at its max sample rate.

`FIELD_SYNC` (module) tells where the streams were at the sync pulse that followed
a `SYNC` field, sent once after the pulse. BB3+ uses it to keep the streams of
different modules, each on its own clock, aligned:

```
u32 seq           sequence number from the SYNC field
u8  count         number of streams
u8  reserved[3]
count x {
    u16 field index
    u8  generation
    u8  flags     BB3_FIELD_SYNC_FLAG_...
    u32 seq       sequence number of the sample in progress at the pulse
    f32 fraction  part of that sample's period before the pulse, 0..1
}
```

A stream started at the pulse (`BB3_FIELD_STREAM_FLAG_START_ON_SYNC`) has seq 0,
fraction 0 and `BB3_FIELD_SYNC_FLAG_STARTED`.

## SCPI used by BB3+

SCPI is the only standard way to control and query a module: BB3+ itself uses the
module SCPI commands, the same ones an external application reaches through BB3+
(BB3+ calls them directly, without its SCPI parser, see `module-scpi-client.h`).
A module that has a feature implements the commands of the feature, BB3+ finds
them in the module metadata. The commands with the "internal" addressing
(`BB3_SCPI_ADDRESSING_INTERNAL`) are called only by BB3+, they are not in the BB3+
command tree (BB3+ has its own commands with these names, e.g. `*RST`,
`INITiate`).

The module handles everything time critical itself (protections, faults), BB3+
only informs the user (GUI, event log, SCPI status), with a delay.

### Channels (internal)

The module channels are not in the metadata. BB3+ reads them at boot, right after
the assets, with a blocking exchange (its threads are not running yet):

```
SYSTem:CHANnel:CATalog?      nr1 for every module channel, in the order of the
                             module channel indexes: the type of the channel
                             (ModuleChannelType)
```

A module without the command has no channels (e.g. a module with only its GUI
pages). An unknown type counts as a failed query: BB3+ reports an error and the
module has no channels. BB3+ numbers the power channels (CHn, in the order of the
slots) and gives the other channels their default labels (AIN1, DOUT, ...) from
the types.

### Status and events (internal)

BB3+ polls them every 100 ms and at once before it answers its status queries
(`*STB?`, `STATus:...:CONDition?` and `:EVENt?`), so they show the module status
after the preceding commands:

```
*STB?                        nr1, status byte BB3_STB_...: one round trip per
                             poll while nothing changed
STATus:INSTrument:ISUMmary?  4 x nr1 for every module channel: QUES condition,
                             QUES event, OPER condition, OPER event (BB3
                             INSTrument summary bits, BB3_QUES_... and
                             BB3_OPER_...); the event registers latch the bits
                             that went to 1 and are cleared by this query
SYSTem:EVENt[:NEXT]?         nr1 type (BB3_EVENT_TYPE_..., NONE if the queue is
                             empty), nr1 module channel (BB3_SCPI_NO_CHANNEL for
                             the module), quoted-string text without the channel
                             (e.g. "OCP tripped"), BB3+ adds it
```

BB3+ puts the events in its event log and publishes them on MQTT. An error is also
shown on the display, with a button that opens the slot settings page of the
module; if its channel is tripped (OVP, OCP, OPP) the message closes when the trip
is cleared.

### Trigger (internal)

BB3+ runs the trigger subsystem (`INITiate`, `TRIGger`, `ABORt`, the delay and the
sources) and drives the modules:

```
INITiate[:IMMediate]   the module checks its channels in a non-fixed trigger mode
                       (lists, ramps, function generator) and waits for the
                       trigger (state INITIATED), the error otherwise (e.g.
                       tripped protection, incompatible transient modes); with
                       all the channels in the fixed mode it stays IDLE
*TRG                   "apply on sync": the execution starts at the sync pulse
                       that follows the next SYNC field, so all the modules
                       triggered together start at the same moment
ABORt                  stops the execution, back to IDLE
TRIGger:STATe?         nr1, BB3_TRIGGER_STATE_...: BB3+ polls it every 10 ms
                       while the execution runs, FINISHED when all the module
                       outputs finished (lists, ramps; the function generator
                       runs until ABORt)
```

The BB3+ `INITiate` (immediate trigger, no delay) and `*TRG` return after the sync
pulse, when the module outputs have started.

While the state is not IDLE the trigger modes can't be changed (as in BB3, SCPI
error 308).

### Reset and time (internal)

- `*RST`: the module resets its channels to the defaults, as BB3 `*RST`. BB3+ sends
  it at its own `*RST` and boot, its `*RST` returns after the modules reset.
- `SYSTem:DATE <year>,<month>,<day>` and `SYSTem:TIME <hour>,<minute>,<second>`:
  BB3+ local time, sent after connect and then every minute, e.g. for the
  calibration date.

### Lists (power channels)

BB3+ keeps the lists (`LIST:VOLTage`, `:CURRent`, `:DWELl`, `:COUNt`, the list
files) and turns them into a flat sequence of steps (step k is the point
k % longest list length, a shorter list repeats), checked against the limits
before `INITiate`. The module executes the steps from a small buffer in real time
from the trigger start, BB3+ keeps refilling it:

```
[SOURce#]:LIST:BUFFer:CAPability?   nr1 buffer size in steps, nr3 min dwell,
                                    nr3 max dwell
[SOURce#]:LIST:BUFFer:DEFine <steps>,<max current>,<first U>,<first I>,
    <last U>,<last I>[,<cyclic length>]
                                    before the run: steps 0 is infinite, the max
                                    current selects the current range, the first
                                    and the last step are for
                                    TRIGger:EXIT:CONDition; with the cyclic length
                                    (if the steps fit in the buffer) BB3+ sends
                                    them once and the module loops over them
[SOURce#]:LIST:BUFFer:DATA <first step>,<block>
                                    steps from first step, block is N x (f32 U,
                                    f32 I, f32 dwell), little endian; the module
                                    takes only the steps it needs and has room
                                    for, so a chunk can be sent again
[SOURce#]:LIST:BUFFer:STATe?        nr1 step being executed, nr1 next step needed,
                                    nr1 free steps in the buffer, boolean underrun
```

Underrun: when the next step is not in the buffer at the end of a dwell, the
module aborts the run, applies the exit condition, sets `BB3_QUES_LIST_UNDERRUN`
and pushes an error event. The output is never left undefined.

### Function generator

The waveforms are run by the module from its trigger start, BB3+ runs the function
generator page and edits them with the module commands (`{VOLTage|CURRent}:MODE`,
`{VOLTage|CURRent}:FUNCtion:...`, `SOURce:DIGital:MODE` and
`SOURce:DIGital:FUNCtion:...` with the pin), the queries accept MIN, MAX and DEF
(they depend on the current mode and range). The resources of a channel:

```
SYSTem:CHANnel:FUNCtion[:CATalog]? [<channel list>]
            pairs of quoted-string: the type ("U", "I", "UI" - voltage or current
            by SOURce:FUNCtion, "DIG" - a digital pin) and the default label
```

### Measurements

`MEASure:TEMPerature? [<channel list>]` (nr3 Celsius) where the module measures
it, BB3+ polls it for the fan and the GUI. The live values (U, I, AIN, DIN) are the
sampled custom fields, streamed, with the measurement in their metadata
(`BB3_MEASUREMENT_...`), so BB3+ (data logging, YT) finds the stream of a channel
measurement without the field name.
