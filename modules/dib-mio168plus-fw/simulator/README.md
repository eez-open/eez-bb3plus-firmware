# MIO168+ simulator module

Builds the MIO168+ firmware as a dynamic library (`dib-module-mio168plus.dll`,
`.so` or `.dylib`) that is loaded by the BB3+ simulator
(`eez-bb3plus-cm5-firmware`, `dib-generic/dib-bridge-local.cpp`).

The scope is to test and debug the communication protocol between BB3+ and
MIO168+, not to emulate the hardware. So the protocol part of the STM32
firmware is reused unchanged, and the hardware is not emulated:

| Reused from `Core/Src/mio168`        | Replaced in `src/dib-module.c`                       |
|--------------------------------------|------------------------------------------------------|
| `protocol.c` - frame parsing/building | `adc_set_range`, `adc_get_range`, `read_din`, `ainN_value` (made up values) |
| `assets.c` - module assets           | SPI frame exchange (`transmit` = one frame)          |
| `scpi.c`, `dib_scpi.c` - SCPI commands | `write_dout`, `get_dout` (DOUT state in memory)      |

`mio168.c`, `spi.c`, `usb.c` and the drivers depend on the STM32 HAL, so they
are not compiled. `mio168.h` skips `main.h` when `MIO168_SIMULATOR` is defined.

Only one simulated MIO168+ is supported (the simulated inputs are global).
Module type is `10168` (the built-in MIO168 simulator is `168`).

## Build

Needs CMake and a C compiler (Visual Studio on Windows, gcc/clang on Linux and macOS).

Windows (64-bit, like the BB3+ simulator):

    cmake.bat
    cmake --build build\win64 --config Debug

Output: `build\win64\Debug\dib-module-mio168plus.dll`

Linux / macOS:

    ./cmake.sh
    cmake --build build/linux      # build/macos on macOS

Output: `build/linux/dib-module-mio168plus.so` or `build/macos/dib-module-mio168plus.dylib`

## Use

The simulator loads every `dib-module-*.dll|so|dylib` found next to its
executable. The build copies the library there (`build/win64/<config>`,
`build/linux` or `build/macos` of `eez-bb3plus-cm5-firmware/eez/src/simulator`).

Note: `dib-bridge-local.cpp` exchanges 256 byte frames, while the real SPI link
uses 1024 byte frames (`FRAME_SIZE` in `mio168.h`). The protocol handles any
frame size, but e.g. the number of frames needed to send the assets differs.
