# DCP405+ simulator module

Builds the DCP405+ firmware as a dynamic library (`module-dcp405plus.dll`,
`.so` or `.dylib`) that is loaded by the BB3+ simulator
(`eez-bb3plus-cm5-firmware`, `module/module-bridge-local.cpp`).

The STM32 firmware part that doesn't depend on the STM32 HAL is reused
unchanged, the hardware is replaced by a simple model:

| Reused from `src`                                               | Replaced in `src/simulator/module.c`           |
|-----------------------------------------------------------------|----------------------------------------------------|
| `module.c` - `module_init`, `module_tick` | `board_init`, `board_tick` of `src/hw/board.c` (`init` and `transmit` of the library call `module_init` and `module_tick`) |
| `protocol.c` - frame parsing/building, power state and settings fields | the functions of `src/hw.h` (DAC, IOEXP outputs and inputs, ADC, EEPROM) |
| `channel.c` - power channel core (set values, limits, protections, current ranges, measurement) | DAC tick timer (done in `transmit`) |
| `cal.c` - calibration (EEPROM storage and procedure)            | power stage model                                  |
| `transient.c` - transient modes (STEP, LIST, function generator) | `hw_tick_us`                                       |
| `scpi.c`, `module_scpi.c` - SCPI commands                          | SPI frame exchange (`transmit` = one frame)        |
| `dac_output.c` - FIXED / RAMP / WAVEFORM execution, `module_assets.c` - module assets | |
| `streams.c` - field sample streams (YT graphs, data logging) | sync pulse (`sync_pulse` of the library) |

The files in `src/hw` (`board.c`, `hw.c`, `dac.c`, `adc.c`, `ioexp.c`, `spi.c`,
`spi3.c`, `usb.c`, the ADC driver) and in `cube-ide` depend on the STM32 HAL,
so they are not compiled. `src/simulator/module.c` implements `src/hw.h`, the boundary to the
hardware. `dcp405.h` has no HAL, the declarations of the board are in `src/hw/board.h`.

Power stage model (see `update_model` in `src/simulator/module.c`): 40 V / 5 A,
resistive load, so CV/CC is decided by the load and the current limit,
I_MON is on the scale of the current range in use. The load is 10 ohm at
the start, `SIMUlator:LOAD <ohm>` changes it (0 to 10 Mohm, `INF` for an open
circuit, also `MIN`, `MAX` and `DEF`) and `SIMUlator:LOAD?` returns it. Both
are for the selected channel (`INST:SEL`). Two more commands simulate the
errors of the power stage: `SIMUlator:PWRGood OFF` drops the PWRGOOD signal
of the pre-regulator (a power fault, -260 "Fault detected", the output can't
be turned on) and `SIMUlator:EXTernal:VOLTage <V>` puts an external source
on the terminals (0 to 60 V, `DEF` 0 = none), which the module measures
while the output is off, with the down programmer sinking 1 A from it; above
40 V it refuses to turn the output on (510).
While the output is on the source is not simulated; the measurement is
limited to the ADC full scale (41.333 V). The module firmware returns
"Undefined header" for all of them. In the BB3+ simulator the mainboard computes the
output (`bb3_sim_board`, "Running in the simulator" in
`docs/module_firmware.md` of the module interface): the power stage is a
CV/CC source with a 1 mOhm output resistance and a down programmer that sinks
up to 1 A, also with the output off, and the coupling relays (`SIMUlator:RELay` of BB3+) connect it with
the power stages of the other slots; the load is the one on the terminals of
the slot. The ADC is simulated at
128 kSPS, as on the module: the readings are taken with the output of each
DAC tick (200 us) and the last second of them is kept for the field sample
streams. The EEPROM (calibration) of the module in slot n is kept in
`dcp405plus-slot<n>-eeprom.bin` in the BB3+ simulator directory.

The simulated state is global, one library is one DCP405+: for the same
module in another slot the BB3+ simulator loads a copy of the library.
Environment variables set, for the tests, `DCP405PLUS_...` for the module in
any slot, `DCP405PLUS_SLOT<n>_...` for the module in slot n only (e.g.
`DCP405PLUS_SLOT2_ADC_PPM`):

| Variable                  | Default | |
|---------------------------|---------|-|
| `DCP405PLUS_ADC_PPM`      | 0       | ADC clock error in ppm, so the clocks of two modules drift apart |
| `DCP405PLUS_TEST_SINE_HZ` | 0 (off) | U_mon measures 10 V + 5 V sine of this frequency, the same signal (phase from the PC clock) in all the modules |

Its module type is the one of the metadata (`MODULE_INFO_TYPE`). It replaces the
former `module-dcp405-sim` example.

## Build

Needs CMake and a C compiler (Visual Studio on Windows, gcc/clang on Linux and macOS).

Windows (64-bit, like the BB3+ simulator):

    cmake.bat
    cmake --build build\win64 --config Debug

Linux / macOS:

    ./cmake.sh
    cmake --build build/linux      # build/macos on macOS

The build copies the library next to the BB3+ simulator executable
(`src/simulator/build/win64/<config>` at the top of the repository,
`build/linux` or `build/macos`), where the simulator loads
`module-*.dll|so|dylib` from.

Note: `module-bridge-local.cpp` exchanges 4 KB frames, as the USB link, while the
real SPI link uses 1024 byte frames (`FRAME_SIZE` in `src/hw/board.h`). The protocol
handles any frame size, but e.g. the number of samples that fit in a frame
differs.
