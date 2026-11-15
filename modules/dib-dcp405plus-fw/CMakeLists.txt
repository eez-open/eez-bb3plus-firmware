# The firmware of the DCP405+, the build for tests and releases. STM32CubeIDE has its own
# project (.cproject), for debugging. The module library of the simulator is in
# simulator/.
#
#   cmake --preset firmware
#   cmake --build --preset firmware

cmake_minimum_required(VERSION 3.22)

project(dib-dcp405plus-fw C ASM)

set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../eez-bb3plus-cm5-firmware/eez-bb3plus-module-interface" CACHE PATH
    "The folder of eez-bb3plus-module-interface")

include("${BB3_INTERFACE_DIR}/cmake/stm32-firmware.cmake")

stm32_add_firmware(dib-dcp405plus-fw
    CPU cortex-m33
    FPU fpv5-sp-d16
    OPTIMIZATION -Os
    DEFINES STM32H503xx
    LINKER_SCRIPT STM32H503CBTX_FLASH.ld
    SOURCE_FOLDERS
        Core/Src/ADS131A04
        Core/Src/dcp405
        Core/Src
        Core/Startup
        Drivers/STM32H5xx_HAL_Driver/Src
        USB/Class/CDC/Src
        USB/Core/Src
    SOURCES
        "${BB3_INTERFACE_DIR}/bb3-module.c"
    INCLUDES
        Core/Inc
        Drivers/STM32H5xx_HAL_Driver/Inc
        Drivers/STM32H5xx_HAL_Driver/Inc/Legacy
        Drivers/CMSIS/Device/ST/STM32H5xx/Include
        Drivers/CMSIS/Include
        USB/Core/Inc
        USB/Class/CDC/Inc
        "${BB3_INTERFACE_DIR}"
    INFO_SOURCE Core/Src/dcp405/protocol.c
)

# -Os to fit the 128 KB flash, -O2 for the code that runs at the ADC rate (up to
# 128 kSPS) and at the DAC tick, and for the link with BB3+. The same files have
# -O2 in the .cproject.
set_source_files_properties(
    Core/Src/ADS131A04/ADS131A04.c
    Core/Src/dcp405/adc.c
    Core/Src/dcp405/dac.c
    Core/Src/dcp405/dac_output.c
    Core/Src/dcp405/spi.c
    PROPERTIES COMPILE_OPTIONS -O2)
