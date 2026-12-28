[![GitHub release](https://img.shields.io/github/release/eez-open/eez-bb3plus-firmware.svg)](https://github.com/eez-open/eez-bb3plus-firmware/releases)  [![license](https://img.shields.io/github/license/eez-open/eez-bb3plus-firmware.svg)](https://github.com/eez-open/eez-bb3plus-firmware/blob/main/LICENSE) [![liberapay](https://img.shields.io/liberapay/receives/eez-open.svg?logo=liberapay)](https://liberapay.com/eez-open/donate) [![Downloads](https://img.shields.io/github/downloads/eez-open/eez-bb3plus-firmware/total)](https://github.com/eez-open/eez-bb3plus-firmware/releases)

### Ownership and License

The contributors are listed in CONTRIB.TXT. This project uses the GPL v3 license, see LICENSE.
The module interface and the example modules (`modules/interface`, `modules/module-demo-psu`, `modules/module-demo-scope` and `modules/module-basic`) use the MIT license, see the LICENSE file in each of these folders, so the firmware of a module can have any license.
EEZ BB3+ firmware uses the [C4.1 (Collective Code Construction Contract)](http://rfc.zeromq.org/spec:22) process for contributions.
To report an issue, use the [EEZ BB3+ firmware issue](https://github.com/eez-open/eez-bb3plus-firmware/issues) tracker.

## Introduction

Firmware for the EEZ BB3+ Test & Measurement station: the BB3+ application on its Raspberry Pi Compute Module 5 (CM5),
the system MCU of the mainboard (SYSMCU, STM32G071) and the modules.

Currently supported modules:

* DCP405+ 0 - 40 V / 5 A programmable power supply, 155 W (`modules/module-dcp405plus`, STM32H523 on the board r4B5, STM32H503 on the boards before it)
* MIO168+ mixed I/O module: 8 digital inputs, 8 digital outputs, 4 analog inputs, 4 analog outputs and 2 PWM outputs (`modules/module-mio168plus`, STM32F446)
* BIO2210 non-isolated basic I/O module: 8 digital inputs, 7 digital outputs (also 4 PWM outputs, UART and SPI), 8 analog inputs, 2 analog outputs, 7 low-side switches and I2C (`modules/module-bio2210`, STM32H523)

Modules for the simulator only:

* Demo PSU, a simulated one-channel power supply that uses almost every feature of the module interface (`modules/module-demo-psu`)
* Demo Scope, a simulated two-channel digital oscilloscope (`modules/module-demo-scope`)
* Basic, the smallest module: two fields (`modules/module-basic`)

The pages, fields and SCPI commands of BB3+ and of the modules are made with [EEZ Studio](https://github.com/eez-open/studio).

<table>
  <tr>
    <td><img src="images/screenshots/welcome.png" alt="Welcome page"></td>
    <td><img src="images/screenshots/main_menu.png" alt="Main menu"></td>
  </tr>
  <tr>
    <td><img src="images/screenshots/main_3cols.png" alt="Main page, three slots"></td>
    <td><img src="images/screenshots/main_max.png" alt="Main page, maximized slot"></td>
  </tr>
</table>

---

_For EEZ BB3 firmware visit [modular-psu-firmware](https://github.com/eez-open/modular-psu-firmware) repository._

## Build

Clone the repository with its submodule (`src/eez-framework`):

```
git clone --recursive https://github.com/eez-open/eez-bb3plus-firmware
```

The same commands are also in `.vscode/tasks.json`.

### Firmware Simulator

#### Linux

```
sudo apt-get update
sudo apt-get install -y git build-essential cmake libsdl2-dev
cd eez-bb3plus-firmware/src/simulator
cmake --preset linux
cmake --build --preset linux -j$(nproc)
```

Start simulator with:

```
./build/linux/bb3-plus
```

#### macOS

Install CMake and SDL2, then:

```
cd eez-bb3plus-firmware/src/simulator
cmake --preset macos
cmake --build --preset macos -j$(sysctl -n hw.ncpu)
```

Start simulator with `./build/macos/bb3-plus`.

#### Windows

Install [Visual Studio Community 2026](https://visualstudio.microsoft.com/downloads/) and [CMake](https://cmake.org/install/). SDL2 and the embeddable Python are downloaded by the build.

```
cd eez-bb3plus-firmware\src\simulator
cmake --preset win64
cmake --build --preset win64-debug
```

Start simulator with `build\win64\Debug\bb3-plus.exe`.

#### Modules

Each module has its own simulator build in its `simulator` folder. The build copies the module library next to the simulator executable, e.g. on Linux:

```
cd eez-bb3plus-firmware/modules/module-demo-psu/simulator
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux -j$(nproc)
```

On Windows use `cmake -S . -B build/win64 -A x64` and `cmake --build build/win64 --config Debug`.

Then click one of the buttons **#1** to **#5** below the modules on the front panel, and choose the module. The modules can be changed while the simulator runs. A DCP405+ is two slots wide: it fits in the slots 1, 2 and 4, and covers the slot 3 or 5 next to it.

The knob of the front panel is the encoder: drag it around or use the mouse wheel over it to turn it, click it to press it.

A chart is zoomed with two fingers. With the mouse, hold Shift and drag on the chart: to the right it zooms in, to the left out, around the place where the drag started. It is the same in the web simulator.

The pictures and the 3D models of the front panels are made from the 3D view of the enclosure by `src/emscripten/tools/make-front-panel.py`. Run it again when the enclosure or the mask of a module changes.

#### Emscripten

[Download and install Emscripten](https://emscripten.org/docs/getting_started/downloads.html). On Windows the build runs in WSL.

```
cd eez-bb3plus-firmware/src/emscripten
./build.sh
python3 serve.py
```

`build.sh` takes the SDK from `$EMSDK` or from `~/emsdk`. Open http://localhost:8080/.

The web simulator shows the front of BB3+ in 3D. Turn on **Rotate** to turn the enclosure by dragging it (with Shift or the right button to move it) and to zoom with the mouse wheel. Choose the modules below it. **Copy screenshot** copies the picture of the display, or of BB3+ with its enclosure, to the clipboard. The files of the simulator are kept in the browser, at most 100 MB of them is the field history: the oldest samples are deleted first.

### CM5 firmware

On Raspberry Pi OS (64-bit) on the CM5:

```
sudo apt-get install -y git build-essential cmake device-tree-compiler libsdl2-dev
cd eez-bb3plus-firmware/src/cm5
cmake --preset linux
cmake --build --preset linux -j$(nproc)
```

The result is `build/bb3-plus`.

### Debian packages

The packages of BB3+ for Raspberry Pi OS (arm64, Debian trixie) are built in a Docker container:

```
node packaging/build.mjs
```

The packages are in `packaging/out`. `node packaging/firmware.mjs` builds the firmware of SYSMCU and of the modules and the package `bb3-plus-firmware`.

### SYSMCU and module firmware

Build with CMake, Ninja and the [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) (`arm-none-eabi-gcc` 13.3.rel1) in `eez-bb3plus-sysmcu-firmware`, `modules/module-dcp405plus`, `modules/module-mio168plus` or `modules/module-bio2210`:

```
cmake --preset firmware
cmake --build --preset firmware
```

The `.elf`, `.bin` and `.hex` files are in `build/firmware`. The DCP405+ has one more preset, `firmware-h523`, for the board r4B5 with the STM32H523 (the files are in `build/firmware-h523`). The SYSMCU bootloader is built with `make` in `eez-bb3plus-sysmcu-firmware/Bootloader`.

For debugging, import the project from `eez-bb3plus-sysmcu-firmware`, `modules/module-dcp405plus/cube-ide` (`cube-ide-h523` for the board r4B5), `modules/module-mio168plus/cube-ide` or `modules/module-bio2210/cube-ide` into [STM32CubeIDE](https://www.st.com/en/development-tools/stm32cubeide.html) and build it.

---

This work is financed by [NLnet](https://nlnet.nl/project/BB3-CM5/) foundation

![nlnet](images/nlnet-logo.png)
