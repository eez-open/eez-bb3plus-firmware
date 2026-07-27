# SCPI parser API usage in eez-bb3plus-cm5-firmware

This document describes how the firmware uses the **libscpi** parser API (the EEZ-modified copy in
`eez/src/eez-framework/src/eez/libs/libscpi`). It lists every API function the firmware code under
`eez/src/bb3` and `eez/src/micropython` calls, grouped into:

1. [Reading input parameters](#1-reading-input-parameters)
2. [Writing results](#2-writing-results)
3. [Other](#3-other)

Call counts are approximate (grep of the firmware sources, excluding libscpi itself and the command
table). Functions the library provides but the firmware never calls are listed in
[Appendix A](#appendix-a-library-functions-not-used).

---

## 0. Architecture overview

### 0.1 Command table

All commands are declared once in `eez/src/bb3/scpi/commands.h` as an X-macro:

```cpp
#define SCPI_COMMANDS \
    SCPI_COMMAND("*CLS", scpi_cmd_coreCls) \
    SCPI_COMMAND("*ESE?", scpi_cmd_coreEseQ) \
    ...
```

`eez/src/bb3/psu/scpi/psu.cpp` expands it twice: once to forward-declare every handler and once to
build the `scpi_command_t` array passed to `SCPI_Init`:

```cpp
#define SCPI_COMMAND(P, C) scpi_result_t C(scpi_t *context);
SCPI_COMMANDS
#undef SCPI_COMMAND

#define SCPI_COMMAND(P, C) { P, C },
static const scpi_command_t scpi_commands[] = { SCPI_COMMANDS SCPI_CMD_LIST_END };
```

Patterns use the SCPI short/long form notation (`SOURce#:VOLTage[:LEVel][:IMMediate][:AMPLitude]`);
a `#` marks a numeric header suffix, read with `SCPI_CommandNumbers`.

### 0.2 Command handler signature

Every handler has the same shape:

```cpp
scpi_result_t scpi_cmd_xxx(scpi_t *context);   // returns SCPI_RES_OK or SCPI_RES_ERR
```

The typical handler body is:

1. read the header suffix numbers (`SCPI_CommandNumbers`), if any,
2. read parameters in order (each `SCPI_Param*` call consumes the next parameter),
3. validate; on a problem call `SCPI_ErrorPush(context, code)` and `return SCPI_RES_ERR`,
4. act on the instrument,
5. for queries write the result with `SCPI_Result*`, then `return SCPI_RES_OK`.

Parameter reading is **sequential and stateful**: `context` remembers the position in the parameter
list, so calling `SCPI_ParamX` repeatedly walks through the comma-separated parameters.

### 0.3 The context

`scpi_t` is the parser context. The firmware keeps one per interface:

| Interface | File | Context |
|---|---|---|
| Serial / USB-CDC | `bb3/psu/serial_psu.cpp` | `psu::serial::g_scpiContext` |
| Ethernet (TCP) | `bb3/psu/ethernet_scpi.cpp` | `psu::ethernet::g_scpiContext` |
| UART (CM5 link) | `bb3/uart.cpp` | uart context |
| Scripting (MicroPython `eez` module, `SCPI` flow component) | `bb3/scripting/scpi_context.cpp`, `bb3/flow/components/scpi.cpp` | private contexts |

`context->user_context` points at a firmware-specific `scpi_psu_t` (see `bb3/psu/scpi/psu.h`), which
holds the selected channels, the current mass-memory directory and buffer-overrun state. Handlers get
it with `(scpi_psu_t *)context->user_context`.

### 0.4 Interface callbacks (implemented by the firmware, called by the library)

Each interface supplies a `scpi_interface_t g_scpiInterface = { SCPI_Error, SCPI_Write, SCPI_Control, SCPI_Flush, SCPI_Reset }`.
These are the *only* places where the library calls back into firmware code:

| Callback | Role in this firmware |
|---|---|
| `SCPI_Write(context, data, len)` | Receives all result text. Writes into an `OutputBufferWriter` that is flushed to the serial/Ethernet/UART/script buffer. The Ethernet/serial writers also set `g_messageAvailable = true` so the MAV bit can be set in the STB. |
| `SCPI_Flush(context)` | Flushes the `OutputBufferWriter` at the end of a response. |
| `SCPI_Error(context, err)` | Called whenever an error is pushed. Delegates to `scpi::printError()` (`bb3/psu/scpi/psu.cpp`) which prints `**ERROR [datetime]: <code>,"<text>"`, plays a beep, and (in the scripting context) records the error for the caller. |
| `SCPI_Control(context, ctrl, val)` | SRQ / control-register notifications. Debug print on the real interfaces, no-op for the scripting context. |
| `SCPI_Reset(context)` | `*RST` hook; calls `eez::reset()`. |

---

## 1. Reading input parameters

All of these are called **inside command handlers**, in parameter order. Each returns
`scpi_bool_t` (`TRUE` on success). On failure the library has already pushed an error
(`SCPI_ERROR_MISSING_PARAMETER`, `SCPI_ERROR_DATA_TYPE_ERROR`, ...) so the handler normally just
returns `SCPI_RES_ERR`.

The **`mandatory`** argument is the key behaviour switch:

* `TRUE`: a missing parameter pushes `SCPI_ERROR_MISSING_PARAMETER` and the call fails.
* `FALSE`: a missing parameter makes the call fail **silently** (no error). A malformed parameter
  still pushes an error. Use `SCPI_ParamErrorOccurred` to tell the two apart (see below).

### 1.1 Typed scalar parameters

| Function | Uses | Description / typical use |
|---|---|---|
| `SCPI_ParamInt` (macro for `SCPI_ParamInt32`) | ~54 | Signed integer. E.g. pin numbers, event IDs, debug commands (`debug.cpp`, `sour.cpp`, `syst.cpp`). |
| `SCPI_ParamInt32` | ~15 | Signed 32-bit integer; calibration point index (`cal.cpp`), optional debug sub-commands. |
| `SCPI_ParamUInt32` | ~9 | Unsigned 32-bit; e.g. NTP frequency (`SYSTem:COMMunicate:NTP:FREQuency`, `syst.cpp:1423`). |
| `SCPI_ParamFloat` | ~8 | `float`; plain value without unit handling. |
| `SCPI_ParamBool` | ~36 | Boolean: `ON`/`OFF`/`1`/`0`. Used by every `…:STATe` setter (e.g. `SYSTem:POWer`, `OUTPut`). |

```cpp
scpi_result_t scpi_cmd_systemPower(scpi_t *context) {
    bool up;
    if (!SCPI_ParamBool(context, &up, TRUE)) {
        return SCPI_RES_ERR;
    }
    changePowerState(up);
    return SCPI_RES_OK;
}
```

### 1.2 Numbers with units and special values: `SCPI_ParamNumber`

`SCPI_ParamNumber(context, special, &scpi_number_t, mandatory)` (declared in `scpi/units.h`) parses a
numeric parameter **with an optional unit suffix** (`V`, `A`, `W`, `OHM`, `S`, `HZ`, ...) and
optionally accepts *special number mnemonics* from a `scpi_choice_def_t` table.

* The `special` table is nearly always `scpi_special_numbers_def` (defined in `units.c`): `MINimum`,
  `MAXimum`, `DEFault`, `UP`, `DOWN`, `NAN`, `INFinity`, `NINF`, `AUTO`. Pass `0` when specials
  must not be accepted (e.g. list values, `sour.cpp:958`).
* The result is `scpi_number_t`:
  * `special` — `TRUE` if a mnemonic was given; then `content.tag` is `SCPI_NUM_MIN`, `SCPI_NUM_DEF`, ...
  * `unit` — `SCPI_UNIT_NONE` or the unit that was supplied (`SCPI_UNIT_VOLT`, `SCPI_UNIT_AMPER`, ...)
  * `content.value` — the numeric value (`double`) when `special` is `FALSE`.

This is the workhorse for every setter that takes a physical quantity (~36 uses). Standard
validation pattern, from `set_step()` in `bb3/psu/scpi/sour.cpp`:

```cpp
scpi_number_t param;
if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
    return SCPI_RES_ERR;
}

float value;
if (param.special) {
    if (param.content.tag == SCPI_NUM_DEF) {
        value = def;
    } else {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }
} else {
    if (param.unit != SCPI_UNIT_NONE && param.unit != expectedUnit) {
        SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
        return SCPI_RES_ERR;
    }
    value = (float)param.content.value;
    if (value < min || value > max) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }
}
```

List-style commands (`SOURce:LIST:VOLTage`, `…:CURRent`, `…:DWELl`) call it in a loop with
`mandatory = false` until it fails, then check that at least one value was read:

```cpp
for (int i = 0;; ++i) {
    scpi_number_t param;
    if (!SCPI_ParamNumber(context, 0, &param, false)) break;
    ...
}
if (listLength == 0) { SCPI_ErrorPush(context, SCPI_ERROR_MISSING_PARAMETER); ... }
```

### 1.3 Text parameters

| Function | Uses | Description |
|---|---|---|
| `SCPI_ParamCharacters(context, const char **value, size_t *len, mandatory)` | ~35 | Returns a pointer **into the parser's input buffer** (not NUL-terminated; use `len`) for a quoted string or unquoted mnemonic/program data. Copy it before the handler returns if you need it later. Used for file paths, IP addresses, host names, passwords, time zone, MAC address, NTP server, etc. |
| `SCPI_ParamArbitraryBlock(context, const char **value, size_t *len, mandatory)` | 1 | IEEE 488.2 definite-length block (`#<n><len><data>`). Only used by `MMEMory:DOWNload:DATA` (`mmem.cpp:311`); the pointer references the input buffer, so the data is consumed in place (see `sd_card::download`). |

File paths are always read through the project helper `getFilePath()` (`bb3/psu/scpi/params.cpp`),
which wraps `SCPI_ParamCharacters`, length-checks against `MAX_PATH_LENGTH`, and makes relative
paths absolute using `scpi_psu_t::currentDirectory`.

```cpp
const char *timeZoneStr; size_t timeZoneStrLength;
if (!SCPI_ParamCharacters(context, &timeZoneStr, &timeZoneStrLength, true)) {
    return SCPI_RES_ERR;
}
```

### 1.4 Enumerated choices

`SCPI_ParamChoice(context, const scpi_choice_def_t *options, int32_t *value, mandatory)` (~47 uses)
reads a mnemonic and maps it to an integer through a table. Tables are static arrays terminated
with `SCPI_CHOICE_LIST_END`; names use SCPI short/long notation (the uppercase letters are the
accepted short form):

```cpp
static const scpi_choice_def_t dstChoice[] = {
    { "OFF", datetime::DST_RULE_OFF },
    { "EU",  datetime::DST_RULE_EUROPE },
    { "USA", datetime::DST_RULE_USA },
    SCPI_CHOICE_LIST_END
};

int32_t dstRule;
if (!SCPI_ParamChoice(context, dstChoice, &dstRule, true)) return SCPI_RES_ERR;
```

Shared tables live in `params.cpp` (`channelChoice`, `channelChoiceWithAll`, `temp_sensor_choice`,
`internal_external_choice`, ...); others are local to the command file.

`SCPI_ParamChoice` is also used with `scpi_special_numbers_def` to read only a `MIN|MAX|DEF`
keyword for **queries** such as `SOURce:VOLTage? MAX` (`get_source_value()` in `sour.cpp:81`,
`simu.cpp`).

### 1.5 Low-level / two-step parameter reading

When the type of a parameter is not known in advance, the firmware reads the raw token first and
converts it afterwards. This is the three-function pattern:

| Function | Uses | Description |
|---|---|---|
| `SCPI_Parameter(context, scpi_parameter_t *param, mandatory)` | 4 | Fetches the next parameter **without converting it**. `param.type` is a `SCPI_TOKEN_*` value (`SCPI_TOKEN_DECIMAL_NUMERIC_PROGRAM_DATA`, `SCPI_TOKEN_PROGRAM_MNEMONIC`, `SCPI_TOKEN_PROGRAM_EXPRESSION`, …). |
| `SCPI_ParamIsNumber(&param, suffixAllowed)` | 2 | `TRUE` if the token is numeric (optionally with unit suffix). |
| `SCPI_ParamToInt32(context, &param, &v)` | 2 | Convert a raw parameter to `int32_t`. |
| `SCPI_ParamToFloat(context, &param, &v)` | 2 | Convert a raw parameter to `float`. |
| `SCPI_ParamToChoice(context, &param, options, &v)` | 4 | Convert a raw parameter to a choice value. |

Used where one argument may be *either* a number *or* a keyword, or a *channel list*:

```cpp
// sense.cpp: SENSe:CURRent:DC:RANGe <value>|LOW|HIGH|BEST
scpi_parameter_t parameter;
if (!SCPI_Parameter(context, &parameter, true)) return SCPI_RES_ERR;
...
if (SCPI_ParamIsNumber(&parameter, true)) {
    float value;
    if (!SCPI_ParamToFloat(context, &parameter, &value)) return SCPI_RES_ERR;
    ...
} else {
    int32_t modeInt;
    if (!SCPI_ParamToChoice(context, &parameter, currentRangeSelection, &modeInt)) return SCPI_RES_ERR;
}
```

Raw parameters are also passed around between helpers (`param_channels(context, &parameter, channelList)`
in `params.cpp`), and `outp.cpp:137` branches on `parameter.type` before choosing the conversion.

### 1.6 Expressions (channel lists)

`SCPI_ExprNumericListEntryInt(context, &param, index, &isRange, &from, &to)` (1 use, `params.cpp:151`)
decodes a SCPI numeric list expression `(@1,3:5)` token by token. It returns `SCPI_EXPR_OK`,
`SCPI_EXPR_NO_MORE` (end of list) or an error. Used only by `param_channels()` which turns channel
lists like `(@1,102:104)` into a `ChannelList`. Absolute channel numbers `101…` mean slot×100 +
subchannel, `1…CH_NUM` are power channels (see `absoluteChannelIndexToChannelAddress`).

### 1.7 Header suffix numbers

`SCPI_CommandNumbers(context, int32_t *numbers, size_t len, int32_t default_value)` (~19 uses)
reads the numeric suffixes of the command header — the `#` in the pattern
`SOURce#:LIST:COUNt`. `numbers[0..len-1]` are filled; missing suffixes get `default_value`.

```cpp
int32_t absoluteChannelIndex;
SCPI_CommandNumbers(context, &absoluteChannelIndex, 1, 0);   // 0 = "not specified"
if (absoluteChannelIndex != 0) { ... } else { use selected channel }
```

Wrapped by `getChannelFromCommandNumber()` / `getPowerChannelFromCommandNumber()` in `params.cpp`.
Other users: `dlog.cpp` (Y-axis index, default `0`), `inst.cpp` (trace / display value index,
default `1`), `syst.cpp` (digital I/O pin, default `1`), `stat.cpp` (power channel, default `-1`).

### 1.8 Parameter-state helper

`SCPI_ParamErrorOccurred(context)` (~18 uses) returns `TRUE` if an error was pushed during the most
recent parameter read. It disambiguates the *optional* parameter pattern:

```cpp
if (!SCPI_ParamChoice(context, scpi_special_numbers_def, &spec, false)) {
    if (SCPI_ParamErrorOccurred(context)) {
        return SCPI_RES_ERR;      // parameter present but malformed
    }
    // parameter simply absent -> use default
}
```

Also used in `param_channels()` and `param_temp_sensor()` for optional channel / sensor parameters.

---

## 2. Writing results

Used only by **query** handlers. Each call appends one comma-separated item to the output; the
library inserts the separator automatically between consecutive calls in the same response. Output
ends up in `SCPI_Write`; the library calls `SCPI_Flush` after the whole command line is processed.

All functions return the number of bytes written (`size_t`); the firmware ignores the return value.

| Function | Uses | Output format | Typical use |
|---|---|---|---|
| `SCPI_ResultText(context, const char *s)` | ~116 | `"string"` — quoted, with embedded `"` escaped as `""` | Names, versions, paths, IP addresses, serial number (`SYSTem:CPU:…`, `MMEMory:CDIRectory?`). **Most-used result function.** |
| `SCPI_ResultBool(context, bool)` | ~55 | `0` / `1` | All `…:STATe?` queries. |
| `SCPI_ResultFloat(context, float)` | ~39 | Decimal float, library format | Simple float results without the project's own formatting. |
| `SCPI_ResultInt` (macro → `SCPI_ResultInt32`) | ~25 | Signed decimal | Counts, indexes. |
| `SCPI_ResultInt32(context, int32_t)` | ~19 | Signed decimal | Same, 32-bit. |
| `SCPI_ResultUInt8(context, v)` (macro → `SCPI_ResultUInt32Base`, base 10) | ~8 | Unsigned decimal | Small unsigned values / flags. |
| `SCPI_ResultUInt32(context, v)` (macro → `SCPI_ResultUInt32Base`, base 10) | ~8 | Unsigned decimal | Counters, sizes. |
| `SCPI_ResultUInt64(context, v)` (macro → `SCPI_ResultUInt64Base`, base 10) | 2 | Unsigned decimal | Disk used/free space (`MMEMory:INFormation?`, `mmem.cpp:169`). Called twice to return two comma-separated values. |
| `SCPI_ResultCharacters(context, const char *data, size_t len)` | ~17 | **Raw**, unquoted, exactly `len` bytes | Pre-formatted values: `result_float()` in `params.cpp` formats a float with `stringAppendFloat()` and writes it with this call; also unquoted mnemonics and the scripting layer. |
| `SCPI_ResultArrayFloat(context, const float*, count, SCPI_FORMAT_ASCII)` | 3 | Comma-separated list | `SOURce:LIST:VOLTage?`, `…:CURRent?`, `…:DWELl?` (`sour.cpp`). |
| `SCPI_ResultArrayDouble(context, const double*, count, SCPI_FORMAT_ASCII)` | 1 | Comma-separated list | Debug query (`debug.cpp:275`). |
| `SCPI_ResultArbitraryBlock(context, data, len)` | 1 | IEEE 488.2 block `#<n><len><data>` | Binary/text data in one call (`debug.cpp:213`). |
| `SCPI_ResultArbitraryBlockHeader(context, len)` + `SCPI_ResultArbitraryBlockData(context, data, len)` | 2 + 2 | Header, then data in arbitrary-size pieces | **Streaming** large payloads without holding them in RAM: `DISPlay:DATA?` screenshot (`display.cpp:194`, 16 KiB chunks) and `MMEMory:UPLoad?` (`mmem.cpp:186-188`, callback invoked once with `buffer==NULL` for the header, then per chunk). |

Example of the three flavours:

```cpp
// Boolean
SCPI_ResultBool(context, persist_conf::isSoundEnabled());

// Text
SCPI_ResultText(context, MCU_FIRMWARE);

// Two values in one response
SCPI_ResultUInt64(context, usedSpace);
SCPI_ResultUInt64(context, freeSpace);
```

Streaming a block (from `mmem.cpp`'s upload callback):

```cpp
if (buffer == NULL) {
    SCPI_ResultArbitraryBlockHeader(context, size);        // announces total size
} else {
    SCPI_ResultArbitraryBlockData(context, buffer, size);  // one chunk
}
```

Notes:

* **Floats with units.** Most `SOURce`, `MEASure`, `SENSe` queries do *not* call `SCPI_ResultFloat`
  directly; they call the project's `result_float(context, value, unit)` (`params.cpp:751`), which
  formats the value with the firmware's own float formatter and emits it through
  `SCPI_ResultCharacters`.
* **Empty results.** Queries that may have nothing to return emit `SCPI_ResultText(context, "")`
  (e.g. `MMEMory:CATalog?` with no files, `SCRipt:RUN?` when idle).
* The firmware ignores the return value of every `SCPI_Result*` call.

---

## 3. Other

### 3.1 Error reporting

| Function | Uses | Description |
|---|---|---|
| `SCPI_ErrorPush(context, int16_t err)` | ~675 | **Most-used SCPI function overall.** Pushes an error code into the context's error queue and triggers the `SCPI_Error` interface callback. Codes are `SCPI_ERROR_*` constants (`error.h`, plus firmware-specific codes). Handler pattern: push, then `return SCPI_RES_ERR`. |
| `SCPI_ErrorClear(context)` | 1 | Empties the queue. Called from `scpi::resetContext()` (`bb3/scpi/scpi.cpp`). |
| `SCPI_ErrorTranslate(int16_t err)` | ~11 | Maps an error code to its standard text. Used for debug traces (`flow/components/scpi.cpp`, `scpi_context.cpp`), MicroPython exceptions (`modeez.cpp`: `mp_raise_ValueError(SCPI_ErrorTranslate(err))`) and script error messages (`scripting/mp.cpp`). |
| `SCPI_ERROR_value_type_name`, `SCPI_ERROR_value_to_text` | 1 each | Used by the GUI data layer (`psu/gui/data.cpp`) to display error-queue entries. |
| `SCPI_ParamErrorOccurred` | — | See §1.8. |

The firmware also pushes errors from **outside** command handlers, from any thread, via
`generateError(int)` (`bb3/scpi/scpi.cpp`), which calls `SCPI_ErrorPush(&serial::g_scpiContext, …)` and
`SCPI_ErrorPush(&ethernet::g_scpiContext, …)`, or defers to the low-priority thread with
`sendMessageToLowPriorityThread(THREAD_MESSAGE_GENERATE_ERROR, error)`.

Standard system-error commands delegate straight to libscpi: `SCPI_SystemErrorNextQ`,
`SCPI_SystemErrorCountQ`, `SCPI_SystemVersionQ` (`bb3/psu/scpi/syst.cpp`).

### 3.2 Status registers

| Function | Uses | Description |
|---|---|---|
| `SCPI_RegGet(context, name)` | ~8 | Read a register (`SCPI_REG_STB`, `SCPI_REG_QUES`, `SCPI_REG_OPER`, ...). |
| `SCPI_RegSet(context, name, val)` | ~13 | Overwrite a register. Used to set the MAV bit in `STB` after a response is written (`psu.cpp`), and for QUEStionable/OPERation condition registers (`bb3/scpi/regs.cpp`). |
| `SCPI_RegSetBits(context, name, bits)` | 3 | OR bits into a register (e.g. `SCPI_REG_ESR` for OPC / error flags in both serial and Ethernet contexts). |
| `SCPI_RegClearBits(context, name, bits)` | 1 | Clear bits. |

The project-specific `SCPI_PSU_REG_*` registers (beyond the IEEE 488.2 standard ones) are defined
in `scpi_psu_t` and `regs.cpp`; `regs.cpp` has helpers that update both the serial and the Ethernet
contexts so the registers stay in sync.

### 3.3 Standard IEEE 488.2 command implementations

The firmware's `*CLS`, `*ESE`, `*ESE?`, `*ESR?`, `*IDN?`, `*OPC`, `*OPC?`, `*RST`, `*SRE`,
`*SRE?`, `*STB?`, `*WAI` handlers in `bb3/psu/scpi/core.cpp` are thin wrappers that forward to the
library's implementations; some wrappers add firmware behaviour (e.g. `*STB?` clears the MAV bit and sets
`g_stbQueryExecuted`):

`SCPI_CoreCls`, `SCPI_CoreEse`, `SCPI_CoreEseQ`, `SCPI_CoreEsrQ`, `SCPI_CoreIdnQ`, `SCPI_CoreOpc`,
`SCPI_CoreOpcQ`, `SCPI_CoreRst`, `SCPI_CoreSre`, `SCPI_CoreSreQ`, `SCPI_CoreStbQ`, `SCPI_CoreWai`.

### 3.4 Parser lifecycle and input

| Function | Uses | Description |
|---|---|---|
| `SCPI_Init(context, commands, interface, units, idn1..idn4, input_buffer, input_buffer_length, error_queue, error_queue_size)` | 1 | Initialises a `scpi_t`. Wrapped by `scpi::init()` in `bb3/psu/scpi/psu.cpp`, which every interface (serial, Ethernet, UART, scripting, flow component) calls once with its own buffers. Passes `scpi_units_def` (unit table), the IDN strings (`IDN_MANUFACTURER`, `IDN_MODEL`, serial number, `MCU_FIRMWARE`), the input buffer, and the error queue storage. Afterwards the firmware sets `context.user_context = &scpi_psu_context`. |
| `SCPI_Input(context, data, len)` | 2 | Feeds received bytes to the parser; the library tokenises, matches against the command table, and invokes handlers as soon as a full command line (terminated by LF) is available. Returns `-1` on input-buffer overrun, in which case `onBufferOverrun()` empties the buffer, discards input until 500 ms of idle, and the error `SCPI_ERROR_INPUT_BUFFER_OVERRUN` is raised. `SCPI_Input(&context, 0, 0)` (`emptyBuffer()`) resets the input buffer without data. Wrapped by `scpi::input()` which also manages the MAV bit. |

### 3.5 Interface callbacks (implemented, not called by firmware)

`SCPI_Write`, `SCPI_Flush`, `SCPI_Error`, `SCPI_Control`, `SCPI_Reset` appear in the grep results
because the firmware **defines** them (five implementations — serial, Ethernet, UART, scripting,
flow component). They are never called directly from handlers; see §0.4.

### 3.6 Types and constants frequently touched by handlers

| Item | Meaning |
|---|---|
| `scpi_t` | Parser context. Pass-through to every API call. |
| `scpi_result_t`: `SCPI_RES_OK`, `SCPI_RES_ERR` | Handler return value. |
| `scpi_bool_t`, `TRUE`/`FALSE` | Boolean used in `mandatory` args. |
| `scpi_choice_def_t`, `SCPI_CHOICE_LIST_END` | Choice table entries / terminator. |
| `scpi_number_t`, `SCPI_NUM_MIN/MAX/DEF/UP/DOWN/NAN/INF/NINF/AUTO`, `SCPI_UNIT_*` | `SCPI_ParamNumber` result and its special-value / unit tags. |
| `scpi_parameter_t`, `SCPI_TOKEN_*` | Raw parameter and its lexical type. |
| `scpi_array_format_t`: `SCPI_FORMAT_ASCII` | Array output format (only ASCII is used). |
| `SCPI_ERROR_*` | Standard and firmware-specific error codes. |
| `SCPI_REG_*`, `SCPI_PSU_REG_*` | Status register names. |
| `SCPI_EXPR_OK`, `SCPI_EXPR_NO_MORE` | Results from `SCPI_ExprNumericListEntryInt`. |

---

## Appendix A: Library functions not used

Present in `scpi/parser.h` but never called from firmware code (so currently untested here):

* Parameters: `SCPI_ParamInt64`, `SCPI_ParamUInt64`, `SCPI_ParamDouble`, `SCPI_ParamCopyText`,
  `SCPI_ParamArrayInt32/UInt32/Int64/UInt64/Float/Double`, `SCPI_ParamIsValid`, `SCPI_ParamToUInt32`,
  `SCPI_ParamToInt64/UInt64/Double`, `SCPI_ParamTranslateNumberVal`, `SCPI_ChoiceToName`.
* Command info: `SCPI_IsCmd`, `SCPI_CmdTag`, `SCPI_Match`.
* Results: `SCPI_ResultInt64`, `SCPI_ResultDouble`, `SCPI_ResultMnemonic`, `SCPI_ResultError`,
  `SCPI_ResultArrayInt8/UInt8/Int16/UInt16/Int32/UInt32/Int64/UInt64`, `SCPI_NumberToStr`.
* Parser: `SCPI_Parse`, `SCPI_InitHeap`.

## Appendix B: Quick recipe — adding a new command

1. Add `SCPI_COMMAND("MYSub:COMMand#?", scpi_cmd_mySubCommandQ)` in `eez/src/bb3/scpi/commands.h`.
2. Implement the handler in the matching `bb3/psu/scpi/<subsystem>.cpp`:

```cpp
scpi_result_t scpi_cmd_mySubCommand(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {   // SCPI_CommandNumbers
        return SCPI_RES_ERR;
    }

    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return SCPI_RES_ERR;
    }
    if (param.special || (param.unit != SCPI_UNIT_NONE && param.unit != SCPI_UNIT_VOLT)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    doSomething(channelAddress, (float)param.content.value);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_mySubCommandQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    return result_float(context, getSomething(channelAddress), UNIT_VOLT);
}
```

3. Always `SCPI_ErrorPush` **before** returning `SCPI_RES_ERR` (the library does not push a generic
   error for you), and never push an error and return `SCPI_RES_OK`.
