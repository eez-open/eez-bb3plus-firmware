# The firmware of the DCP405+, the build for tests and releases. STM32CubeIDE has its own
# project in cube-ide/, for debugging. The module library of the simulator is in
# simulator/. The firmware is src/ without src/simulator/, and cube-ide/.
#
#   cmake --preset firmware
#   cmake --build --preset firmware

cmake_minimum_required(VERSION 3.22)

project(module-dcp405plus C ASM)

set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../interface" CACHE PATH
    "The folder of the module interface")

include("${BB3_INTERFACE_DIR}/cmake/stm32-firmware.cmake")

stm32_add_firmware(module-dcp405plus
    CPU cortex-m33
    FPU fpv5-sp-d16
    OPTIMIZATION -Os
    DEFINES STM32H503xx
    LINKER_SCRIPT cube-ide/STM32H503CBTX_FLASH.ld
    SOURCE_FOLDERS
        src
        src/hw
        src/hw/ADS131A04
        cube-ide/Core/Src
        cube-ide/Core/Startup
        cube-ide/Drivers/STM32H5xx_HAL_Driver/Src
        cube-ide/USB/Class/CDC/Src
        cube-ide/USB/Core/Src
    SOURCES
        "${BB3_INTERFACE_DIR}/bb3-module.c"
        "${BB3_INTERFACE_DIR}/bb3-waveform.c"
    INCLUDES
        src
        cube-ide/Core/Inc
        cube-ide/Drivers/STM32H5xx_HAL_Driver/Inc
        cube-ide/Drivers/STM32H5xx_HAL_Driver/Inc/Legacy
        cube-ide/Drivers/CMSIS/Device/ST/STM32H5xx/Include
        cube-ide/Drivers/CMSIS/Include
        cube-ide/USB/Core/Inc
        cube-ide/USB/Class/CDC/Inc
        "${BB3_INTERFACE_DIR}"
    INFO_SOURCE src/module_fields.c
)

# -Os to fit the 128 KB flash, -O2 for the code that runs at the ADC rate (up to
# 128 kSPS) and at the DAC tick, and for the link with BB3+. The same files have
# -O2 in cube-ide/.cproject.
set_source_files_properties(
    src/hw/ADS131A04/ADS131A04.c
    src/hw/adc.c
    src/hw/dac.c
    src/dac_output.c
    src/hw/spi.c
    PROPERTIES COMPILE_OPTIONS -O2)
