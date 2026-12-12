# The SYSMCU firmware, the build for tests and releases. STM32CubeIDE has its own project
# (.cproject), for debugging. The bootloader is in Bootloader/ (Makefile).
#
#   cmake --preset firmware
#   cmake --build --preset firmware

cmake_minimum_required(VERSION 3.22)

project(eez-bb3plus-sysmcu-firmware C ASM)

include("${CMAKE_CURRENT_SOURCE_DIR}/../modules/interface/cmake/stm32-firmware.cmake")

stm32_add_firmware(eez-bb3plus-sysmcu-firmware
    CPU cortex-m0plus
    OPTIMIZATION -Os
    DEFINES STM32G071xx
    LINKER_SCRIPT STM32G071R8TX_FLASH.ld
    SOURCE_FOLDERS
        Core/Src
        src
        Core/Startup
        Drivers/STM32G0xx_HAL_Driver/Src
    INCLUDES
        Core/Inc
        src
        Drivers/STM32G0xx_HAL_Driver/Inc
        Drivers/STM32G0xx_HAL_Driver/Inc/Legacy
        Drivers/CMSIS/Device/ST/STM32G0xx/Include
        Drivers/CMSIS/Include
    INFO_SOURCE src/firmware_info.c
)
