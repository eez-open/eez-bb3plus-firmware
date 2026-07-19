# DCP405+ simulator module

Builds the DCP405+ firmware as a dynamic library (`dib-module-dcp405plus.dll`,
`.so` or `.dylib`) that is loaded by the BB3+ simulator
(`eez-bb3plus-cm5-firmware`, `dib-generic/dib-bridge-local.cpp`).

The scope is to test and debug the communication protocol between BB3+ and
DCP405+, not to emulate the hardware. So the protocol part of the STM32
firmware is reused unchanged, and the hardware is not emulated:

| Reused from `Core/Src/dcp405`                                   | Replaced in `src/dib-module.c`                     |
|-----------------------------------------------------------------|----------------------------------------------------|
| `protocol.c` - frame parsing/building, output flags (CURR_RANGE, OVP, RSENSE, RPROG) | `oe_on`, `oe_off`, `ioexp_update`, `adc_read_samples` |
| `dac_output.c` - FIXED / RAMP / WAVEFORM execution               | DAC tick timer (done in `transmit`), IOEXP inputs  |
| `assets.c` - module assets                                      | power channel model, SPI frame exchange (`transmit` = one frame) |

`dcp405.c`, `dac.c`, `adc.c`, `ioexp.c`, `spi.c`, `usb.c` and the drivers depend
on the STM32 HAL, so they are not compiled. `dcp405.h` skips `main.h` when
`DCP405_SIMULATOR` is defined.

Power channel model (see the top of `src/dib-module.c`): 40 V / 5 A, 10 ohm
resistive load, so CV/CC is decided by the load and the current limit. ADC
samples are sent at 10 kSPS with the current U_mon and I_mon.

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
