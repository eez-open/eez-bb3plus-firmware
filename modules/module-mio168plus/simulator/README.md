# MIO168+ simulator module

Builds the MIO168+ firmware as a dynamic library (`module-mio168plus.dll`,
`.so` or `.dylib`) that is loaded by the BB3+ simulator
(`eez-bb3plus-cm5-firmware`, `module/module-bridge-local.cpp`).

The scope is to test and debug the communication protocol and the SCPI
commands between BB3+ and MIO168+, not to emulate the hardware. So the protocol
and the logic part of the STM32 firmware are reused unchanged, and only the
hardware drivers are replaced:

| Reused from `src`                    | Replaced in `src/simulator/module.c`             |
|--------------------------------------|------------------------------------------------------|
| `module.c` - `module_init`, `module_tick` | `board_init`, `board_tick` of `src/hw/board.c` (`init` and `transmit` of the library call `module_init` and `module_tick`) |
| `protocol.c` - frame parsing/building | SPI frame exchange (`transmit` = one frame)          |
| `module_assets.c` - module assets    | ADC (`hw_adc_set_gain`, samples at 1 kSPS passed to `ain_on_samples`, see inputs below) |
| `scpi.c`, `module_scpi.c` - SCPI commands | IOEXP1 (`hw_din_read` = DOUT, port 1 outputs in memory, AFE3+ ID) |
| `afe3/ain.c` - ranges, gains, averaging, auto range | AFE3 IOEXP and relay driver (outputs in memory, no DIAG fault) |
| `aout.c` - analog outputs            | DOUT, DAC7760, DAC7563, TIM4 PWM (written values are ignored or kept in memory) |
| `pwm.c` - PWM outputs                | `hw_tick_ms`, `hw_delay_ms`, `hw_get_unique_id`      |
| `funcgen.c` - function generator     | TIM7 sample interrupt (`funcgen_on_sample` called for the elapsed time), IO lock |
| `acan.c` - AC analysis               | |
| `cal.c` - calibration                | EEPROM: the file `mio168plus-slot<n>-eeprom.bin` of the slot in the simulator directory (delete it to clear the calibration) |

The files in `src/hw` (`board.c`, `spi.c`, `usb.c` and the drivers) and in
`cube-ide` depend on the STM32 HAL, so they are not compiled. `src/simulator/module.c` implements
`src/hw.h`, the boundary to the hardware. `mio168.h` has no HAL, the declarations of the board are in
`src/hw/board.h`.

Simulated inputs, so the outputs (and the function generator) can be checked
with SCPI queries:

| Input | Value |
|-------|-------|
| AIN1, AIN2 | made up mains for the AC analysis: 230 V RMS and 2 A peak, 50 Hz, current lagging by 30 degrees (P = 281.5 W, Q = 162.5 var, S = 325 VA, PF = 0.866) |
| AIN3 | AOUT3 output voltage |
| AIN4 | AOUT1 output current (0 if AOUT1 is not in current mode or is off) |
| DIN  | DOUT |

Only one simulated MIO168+ is supported (the simulated inputs are global).
Its module type is the one of the metadata (`MODULE_INFO_TYPE`).

## Build

Needs CMake and a C compiler (Visual Studio on Windows, gcc/clang on Linux and macOS).

Windows (64-bit, like the BB3+ simulator):

    cmake.bat
    cmake --build build\win64 --config Debug

Output: `build\win64\Debug\module-mio168plus.dll`

Linux / macOS:

    ./cmake.sh
    cmake --build build/linux      # build/macos on macOS

Output: `build/linux/module-mio168plus.so` or `build/macos/module-mio168plus.dylib`

## Use

The simulator loads every `module-*.dll|so|dylib` found next to its
executable. The build copies the library there (`build/win64/<config>`,
`build/linux` or `build/macos` of `src/simulator` at the top of the repository).

Note: `module-bridge-local.cpp` exchanges 256 byte frames, while the real SPI link
uses 1024 byte frames (`SPI_FRAME_SIZE` in `src/hw/board.h`). The protocol handles any
frame size, but e.g. the number of frames needed to send the assets differs.
