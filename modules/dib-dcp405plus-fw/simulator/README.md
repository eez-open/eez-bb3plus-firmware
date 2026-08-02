# DCP405+ simulator module

Builds the DCP405+ firmware as a dynamic library (`dib-module-dcp405plus.dll`,
`.so` or `.dylib`) that is loaded by the BB3+ simulator
(`eez-bb3plus-cm5-firmware`, `dib-generic/dib-bridge-local.cpp`).

The STM32 firmware part that doesn't depend on the STM32 HAL is reused
unchanged, the hardware is replaced by a simple model:

| Reused from `Core/Src/dcp405`                                   | Replaced in `src/dib-module.c`                     |
|-----------------------------------------------------------------|----------------------------------------------------|
| `protocol.c` - frame parsing/building, power state and settings fields | `hw_...` functions of `channel.h` (DAC, IOEXP outputs and inputs, ADC, EEPROM) |
| `channel.c` - power channel core (set values, limits, protections, current ranges, measurement) | DAC tick timer (done in `transmit`) |
| `cal.c` - calibration (EEPROM storage and procedure)            | power stage model                                  |
| `transient.c` - transient modes (STEP, LIST, function generator) | `hw_tick_us`                                       |
| `scpi.c`, `dib_scpi.c` - SCPI commands                          | SPI frame exchange (`transmit` = one frame)        |
| `dac_output.c` - FIXED / RAMP / WAVEFORM execution, `assets.c` - module assets | |
| `field_stream.c` - field sample streams (YT graphs) | |

`dcp405.c`, `hw.c`, `dac.c`, `adc.c`, `ioexp.c`, `spi.c`, `usb.c` and the
drivers depend on the STM32 HAL, so they are not compiled. `dcp405.h` skips
`main.h` when `DCP405_SIMULATOR` is defined.

Power stage model (see `update_model` in `src/dib-module.c`): 40 V / 5 A,
10 ohm resistive load, so CV/CC is decided by the load and the current limit,
I_MON is on the scale of the current range in use. The ADC is simulated at
10 kSPS, all the readings have the current U_mon and I_mon. The EEPROM
(calibration) is kept in `dcp405plus-eeprom.bin` in the BB3+ simulator
directory.

Only one simulated DCP405+ is supported (the simulated state is global).
Module type is `10405` (the built-in DCP405 is `405`). It replaces the former
`dib-module-dcp405-sim` example.

## Build

Needs CMake and a C compiler (Visual Studio on Windows, gcc/clang on Linux and macOS).

Windows (64-bit, like the BB3+ simulator):

    cmake.bat
    cmake --build build\win64 --config Debug

Linux / macOS:

    ./cmake.sh
    cmake --build build/linux      # build/macos on macOS

The build copies the library next to the BB3+ simulator executable
(`eez-bb3plus-cm5-firmware/eez/src/simulator/build/win64/<config>`,
`build/linux` or `build/macos`), where the simulator loads
`dib-module-*.dll|so|dylib` from.

Note: `dib-bridge-local.cpp` exchanges 256 byte frames, while the real SPI link
uses 1024 byte frames (`FRAME_SIZE` in `dcp405.h`). The protocol handles any
frame size, but e.g. the number of ADC samples that fit in a frame differs.
