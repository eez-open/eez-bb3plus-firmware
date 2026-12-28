# BB3+ tests

Tests of BB3+ together with the module simulators. The tests of eez-framework
are in `src/eez-framework/tests`.

| Folder | What |
|---|---|
| `unit` | Unit tests of code that runs without the simulator, in C and C++ (e.g. the coupling relay rules shared with SYSMCU), built with CMake. |
| `system` | System tests: the BB3+ simulator with module simulators in chosen slots, driven over SCPI. The same tests run on a real BB3+ with `--target hw`. |
| `packaging` | Tests of the Debian packages (`packaging`): `bb3-plus-setup` in a temporary folder. They need bash (Git Bash on Windows), no simulator and no CM5. |
| `lib` | The test library: SCPI client, simulator, the `test` function, touches for the tests of the GUI (`gui.mjs`). |
| `apps` | Small Apps (EEZ Studio applet projects and the built `.app` files) for the tests of Apps, written by `apps/make.mjs`. The tests also use `scripts/demo-eezflow-script`. |
| `scripts` | BB3+ Script projects (EEZ Studio project type "BB3+ Script": the GUI, the built `.res` and the Python script), written by `scripts/make.mjs`; `--build` also builds them with EEZ Studio and checks the names and the script metadata in the `.res`. `make.mjs` also writes the project of `scripts/demo-py-script`, which the tests use too. |

The system tests are written in JavaScript (Node.js 22 or newer) with the test
runner of Node.js (`node:test`), there is nothing to install. The unit tests
need CMake and a C/C++ compiler (Visual Studio on Windows).

## Running

Build the BB3+ simulator and the module simulators first, with `node tests/build.mjs` or
with the tasks in `.vscode/tasks.json`. The build of a module simulator copies its library next
to the BB3+ simulator executable, where the tests take it from.

```sh
node tests/run.mjs                          # all tests: unit and system
node tests/run.mjs unit                     # the unit tests
node tests/run.mjs system                   # the system tests
node tests/run.mjs packaging                # the tests of the packages
node tests/run.mjs -k load                  # tests whose name matches "load"
node tests/run.mjs tests/system/basics.test.mjs
node tests/run.mjs --target hw              # on the real BB3+
```

Options:

| Option | |
|---|---|
| `-k`, `--grep PATTERN` | Only the tests whose name matches PATTERN (a regular expression, can be repeated; for the unit tests a part of the name). |
| `--sim-dir PATH` | Simulator build folder with the executable and the module libraries. Default `src/simulator/build/win64/Debug` on Windows, `build/linux` on Linux, `build/macos` on macOS. |
| `--show` | Shows the simulator windows. |
| `--target hw` | Runs the system tests on a real BB3+ instead of the simulator. |
| `--hw-host`, `--hw-port` | Address of the real BB3+, default `bb3plus` and 5025. |
| `-j`, `--jobs N` | Test files run at the same time (default: the number of CPUs; always 1 with `--target hw`). |

The test files run at the same time, each in its own process; the tests of a
file run one after the other. `node --test "tests/system/*.test.mjs"` runs
them without `run.mjs`, with the default options.

Some tests need Linux and are skipped elsewhere. The tests in
`tcp_keepalive.test.mjs` that take a client address away also need a network
namespace of their own (no root needed):

```sh
unshare -rn node tests/run.mjs tests/system/tcp_keepalive.test.mjs
```

Each run gets a folder in `<temp>/bb3-tests` (printed at the start); the last
three are kept. A failed test prints the path of its simulator folder and the
end of the simulator output.

## How a test runs on the simulator

Each test gets a new simulator:
- `run.mjs` copies the executable and the module libraries into the run
  folder, so the build folder isn't locked and can be rebuilt while the tests
  run. The folders of the Python script plugin go with them: `script-python`
  and, on Windows, `python` (the embeddable Python the build downloads). On
  Linux the Python tests use `python3` from the PATH.
- The simulator runs in the test's own folder, with its own data folder
  (`--state`), its own free TCP ports and no window (SDL video driver `dummy`,
  the display is still drawn, `DISPlay:DATA?` works). It doesn't touch
  `~/.bb3_plus_sim_64bit` or the ports of a simulator started by hand, so both
  can run at the same time.
- The data folder starts empty, with `slot_types.txt` for the slots of the
  test and a `config.txt` with the SCPI port, sound off (every SCPI error
  beeps) and profile auto-recall off.
- The test starts when every module of the test answers
  `SYSTem:SLOT:MODel?` and every power channel can be selected (a module
  answers before its power channels are ready), and ends with `SIMUlator:EXIT`.

The simulator command line options used for this:

| Option | |
|---|---|
| `--state <folder>` | Data folder instead of `~/.bb3_plus_sim_64bit`. The storage is its folder `storage`, the module library copies (for the same module type in more than one slot) go into its folder `module-copies`. |
| `--push-port <port>` | Push port instead of 5026. |
| `--debugger-port <port>` | Flow debugger port instead of 3333. |
| `--localhost` | The TCP servers listen only on 127.0.0.1. |

The SCPI port is in `config.txt` of the data folder.

The simulated mainboard (`src/bb3/platform/simulator/board.*`) connects the
power stages of the modules through the coupling relays. Its `SIMUlator`
commands, for the tests:

| Command | |
|---|---|
| `SIMUlator:RELay <relay>[,<relay>[,<relay>]]` | Energizes these coupling relays: `NONE`, `SER`, `PAR`, `PAR3`, `CGND`, `SRA`. A combination that SYSMCU refuses (`coupling_relays.c`) fails with -221. Returns when the relays are switched. `SIMUlator:RELay?` returns the energized relays. |
| `SIMUlator:DIBFault <bool>` | Pulls `~DIB_FAULT` low, as a module would. `SIMUlator:DIBFault?` is 1 while the line is low. |
| `SIMUlator:LOAD <ohm>` | A command of the DCP405+: a resistor on the terminals of its slot, in place of the load that is there. `SIMUlator:LOAD?` returns `nan` if the load is not a resistor. In series and parallel the output is on the CH1 terminals. |
| `SIMUlator:SLOT:LOAD <slot>,<type>` | The load on the terminals of the slot, from its initial state: `RESistor` (10 ohm in an empty data folder), `ELOad`, `WAVeform`, `IOT`, `CAPacitor`, `CONVerter`, `LED`, `LAMP`, `MOTor`, `BATTery`, `FAULty`, `SOLenoid`, `HEATer`. `SIMUlator:SLOT:LOAD? <slot>` returns it, `SIMUlator:SLOT:LOAD:CATalog?` all of them. |
| `SIMUlator:SLOT:LOAD:PARameter <slot>,<name>,<value>` | A parameter of the load, e.g. `SIMU:SLOT:LOAD:PAR 1,CAP,470UF`. `SIMUlator:SLOT:LOAD:PARameter? <slot>,<name>` returns it, `SIMUlator:SLOT:LOAD:PARameter:CATalog? <slot>` the names of the parameters. Each type keeps its parameters while another one is selected. The loads, their parameters and `STATe` are kept in `simulated_loads.txt` of the storage. |
| `SIMUlator:SLOT:LOAD:STATe <slot>,<bool>` | Connects or disconnects the load. `SIMUlator:SLOT:LOAD:STATe? <slot>` is 1 if it is connected. |
| `SIMUlator:SLOT:LOAD:RESet <slot>` | The load goes back to its initial state, e.g. an empty capacitor, a stopped motor. |
| `SIMUlator:SLOT:LOAD:MEASure? <slot>` | The voltage and the current of the load, then the values of its type, e.g. the speed of the motor. |
| `SIMUlator:TEMPerature <celsius>,<channel>` | A command of the DCP405+: the temperature of its power stage, for the over-temperature protection, e.g. `SIMU:TEMP 70,(@101)`. |
| `SIMUlator:PWRGood <bool>` | A command of the DCP405+: `OFF` is a power fault of the selected channel (-260 "Fault detected", the output can't be turned on). |
| `SIMUlator:EXTernal:VOLTage <volt>` | A command of the DCP405+: an external source on the terminals of the selected channel, measured while the output is off; above 40 V the output can't be turned on (510). |

The IO port of the simulator (`src/bb3/platform/simulator/platform.cpp`):

| Command | |
|---|---|
| `SIMUlator:PIN<n> <bool>` | The level of the input pin `<n>`, 1 to 3 (DIN1 to DIN3). `SIMUlator:PIN<n>?` returns it. |
| `SIMUlator:UART <text>` | The text as if the UART received it; dropped while the UART is off (pin 1 without the `UART` function). |
| `SIMUlator:UART?` | The bytes the UART transmitted since the last query, as a definite length block (`queryBlock`). |

The front panel of the simulator, for the tests of the GUI (`gui.mjs`):

| Command | |
|---|---|
| `SIMUlator:TOUCH <x>,<y>[,<x2>,<y2>[,<ms>[,<sx>,<sy>,<sx2>,<sy2>]]]` | A touch at the window coordinates (the display is at 203, 124 in the window), or a drag to x2, y2. With a second finger that goes from sx, sy to sx2, sy2 in the same time: a pinch. |
| `SIMUlator:ENCoder <detents>[,<bool>]` | Turns the encoder by the detents (negative: the other way) and with `ON` presses it, as the mouse wheel and the middle button. Turns less than 300 ms apart are fast turning (the steps grow). |
| `SIMUlator:SLOT:MODule <slot>,<type>` | Puts another module in the slot (the module type, 0: none) while BB3+ runs, returns when it is done. Error -221 if the module does not fit in the slot (a DCP405+ fits in the slots 1, 2 and 4 and covers the slot next to it, 3 or 5). `SIMUlator:SLOT:MODule? <slot>` returns the type. |
| `SIMUlator:SLOT:LEDs? <slot>` | The LEDs on the front mask of the module: 0 is off, n is on in its color n. `NONE` if it has none. |

## Unit tests

`unit/test.h` has the test runner: `TEST(name) { CHECK(...); CHECK_EQ(a, b); }`.
Add a test file and the sources it tests to `unit/CMakeLists.txt`. The build
folder is `unit/build`.

## Writing a test

A test file is `system/<name>.test.mjs`:

```js
import assert from "node:assert/strict";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };

test("voltage", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    assertNear(await bb3.queryFloat("VOLT?"), 5);
    await bb3.expectError("VOLT 100", -222);
});

test("load", { slots, simOnly: true }, async bb3 => {
    await bb3.write("SIMU:LOAD 2");
    // ...
});
```

`test(name, options, fn)` options:

| Option | |
|---|---|
| `slots` | The modules in the slots. Module names: `dcp405plus`, `mio168plus`, `bio2210`, `demo-psu`, `demo-scope`, `basic` (`MODULE_TYPES` in `lib/simulator.mjs`). |
| `simOnly` | The test needs the simulator, e.g. the `SIMUlator` commands. It is skipped with `--target hw`. |
| `args` | More command line options of the simulator, e.g. `["--safe-mode"]`. |
| `changeSimulator` | Function that changes the files of an own copy of the simulator, e.g. a module library (`lib/firmware.mjs`). |
| `timeout` | ms, default 120000. |
| `skip`, `todo`, `only` | As in `node:test`. |

With `--target hw`, a test whose `slots` don't match the modules in the real
BB3+ is skipped. The test starts after `*RST` and `*CLS`.

`fn(bb3, t)` gets the SCPI client (`lib/scpi.mjs`) and the `node:test`
context. The methods of the client return promises:

| Method | |
|---|---|
| `write(cmd)` | Executes a command. |
| `query(cmd)` | Executes a query, returns the answer as text. |
| `queryStr`, `queryFloat`, `queryInt` | The answer as a string without quotes, a number or an integer. |
| `queryBlock(cmd)` | The data of a block answer (`#<n><length><data>`) as a Buffer. |
| `screenshot()` | The display as a JPEG image. |
| `expectError(cmd, code)` | Executes the command, checks that it fails with the error code, empties the error queue. |
| `errors()` | Reads and empties the error queue, returns `[[code, message], ...]`. |

Every call waits until BB3+ has executed the command (it is followed by
`*OPC?`). An SCPI error of the command makes the call reject with `ScpiError`
(`code`, `errors`), so a test fails at the command that caused the error. On
the simulator, `bb3.sim` is the `Simulator` object (ports, folders, output);
it is `null` on a real BB3+.

`assertNear(actual, expected, { abs, rel })` compares numbers with a
tolerance, by default 1e-6 times the expected value.
