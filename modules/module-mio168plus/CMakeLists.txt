# The firmware of the MIO168+, the build for tests and releases. STM32CubeIDE has its own
# project in cube-ide/, for debugging. The module library of the simulator is in
# simulator/. The firmware is src/ without src/simulator/, and cube-ide/.
#
#   cmake --preset firmware
#   cmake --build --preset firmware

cmake_minimum_required(VERSION 3.22)

project(module-mio168plus C ASM)

set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../interface" CACHE PATH
    "The folder of the module interface")

include("${BB3_INTERFACE_DIR}/cmake/stm32-firmware.cmake")

stm32_add_firmware(module-mio168plus
    CPU cortex-m4
    FPU fpv4-sp-d16
    OPTIMIZATION -O2
    DEFINES STM32F446xx
    LINKER_SCRIPT cube-ide/STM32F446ZETX_FLASH.ld
    SOURCE_FOLDERS
        src
        src/afe3
        src/hw
        src/hw/afe3
        cube-ide/Core/Src
        cube-ide/Core/Startup
        cube-ide/Drivers/STM32F4xx_HAL_Driver/Src
        cube-ide/Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Src
        cube-ide/Middlewares/ST/STM32_USB_Device_Library/Core/Src
        cube-ide/USB_DEVICE/App
        cube-ide/USB_DEVICE/Target
    SOURCES
        "${BB3_INTERFACE_DIR}/bb3-module.c"
        "${BB3_INTERFACE_DIR}/bb3-waveform.c"
    INCLUDES
        src
        cube-ide/Core/Inc
        cube-ide/Drivers/STM32F4xx_HAL_Driver/Inc
        cube-ide/Drivers/STM32F4xx_HAL_Driver/Inc/Legacy
        cube-ide/Drivers/CMSIS/Device/ST/STM32F4xx/Include
        cube-ide/Drivers/CMSIS/Include
        cube-ide/USB_DEVICE/App
        cube-ide/USB_DEVICE/Target
        cube-ide/Middlewares/ST/STM32_USB_Device_Library/Core/Inc
        cube-ide/Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc
        "${BB3_INTERFACE_DIR}"
    INFO_SOURCE src/module_fields.c
)
