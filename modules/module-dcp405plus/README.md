### About

Firmware for EEZ DIB DCP405+ programmable 1-ch DC power module.

### Folders

| Folder | |
|---|---|
| `src` | The code of the firmware and of the simulator, the EEZ Studio project `module-dcp405plus.eez-project` and the files Studio generates from it (`module_*`) |
| `src/hw` | The code that only runs on the module: the STM32 HAL, the DAC, ADC, IO expander and USB drivers, the links with BB3+ |
| `src/simulator` | The code that only runs in the simulator: `module.c` replaces `src/hw` |
| `cube-ide` | The STM32CubeIDE project (for debugging) and what STM32CubeMX generates from the `.ioc` |
| `simulator` | The build of the module library for the BB3+ simulator, see its [README](simulator/README.md) |

`CMakeLists.txt` builds the firmware without CubeIDE, for tests and releases:

    cmake --preset firmware
    cmake --build --preset firmware

### Ownership and License

This folder is part of eez-bb3plus-cm5-firmware. The contributors are listed in
[CONTRIB.TXT](../../CONTRIB.TXT). This project uses the GPL v3 license, see
[LICENSE](../../LICENSE). To report an issue, use the
[EEZ BB3+ CM5 firmware issue](https://github.com/eez-open/eez-bb3plus-cm5-firmware/issues) tracker.

---

This work is financed by [NLnet](https://nlnet.nl/project/BB3-CM5/) foundation

![nlnet](../../images/nlnet-logo.png)
