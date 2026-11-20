# The firmware of the MIO168+, the build for tests and releases. STM32CubeIDE has its own
# project (.cproject), for debugging. The module library of the simulator is in
# simulator/.
#
#   cmake --preset firmware
#   cmake --build --preset firmware

cmake_minimum_required(VERSION 3.22)

project(dib-mio168plus-fw C ASM)

set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../eez-bb3plus-cm5-firmware/eez-bb3plus-module-interface" CACHE PATH
    "The folder of eez-bb3plus-module-interface")

include("${BB3_INTERFACE_DIR}/cmake/stm32-firmware.cmake")

stm32_add_firmware(dib-mio168plus-fw
    CPU cortex-m4
    FPU fpv4-sp-d16
    OPTIMIZATION -O2
    DEFINES STM32F446xx
    LINKER_SCRIPT STM32F446ZETX_FLASH.ld
    SOURCE_FOLDERS
        Core/Src
        Core/Src/mio168
        Core/Src/mio168/afe3
        Core/Startup
        Drivers/STM32F4xx_HAL_Driver/Src
        Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Src
        Middlewares/ST/STM32_USB_Device_Library/Core/Src
        USB_DEVICE/App
        USB_DEVICE/Target
    SOURCES
        "${BB3_INTERFACE_DIR}/bb3-module.c"
    INCLUDES
        Core/Inc
        Drivers/STM32F4xx_HAL_Driver/Inc
        Drivers/STM32F4xx_HAL_Driver/Inc/Legacy
        Drivers/CMSIS/Device/ST/STM32F4xx/Include
        Drivers/CMSIS/Include
        USB_DEVICE/App
        USB_DEVICE/Target
        Middlewares/ST/STM32_USB_Device_Library/Core/Inc
        Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc
        "${BB3_INTERFACE_DIR}"
    INFO_SOURCE Core/Src/mio168/protocol.c
)
