# The firmware of the DCP405+, the build for tests and releases. The boards before r4B5
# have an STM32H503, r4B5 has an STM32H523: each has its own image, made of the same
# sources. STM32CubeIDE has its own projects in cube-ide/ and cube-ide-h523/, for
# debugging. The module library of the simulator is in simulator/. The firmware is src/
# without src/simulator/ and without the folder of the other MCU in src/hw/, and the
# folder of its STM32CubeIDE project (both use cube-ide/USB/).
#
#   cmake --preset firmware
#   cmake --build --preset firmware
#
# and for r4B5 the preset firmware-h523.

cmake_minimum_required(VERSION 3.22)

project(module-dcp405plus C ASM)

set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../interface" CACHE PATH
    "The folder of the module interface")

set(DCP405PLUS_MCU "H503" CACHE STRING "The MCU of the board, H503 or H523")

include("${BB3_INTERFACE_DIR}/cmake/stm32-firmware.cmake")

if(DCP405PLUS_MCU STREQUAL "H503")
    set(FIRMWARE module-dcp405plus)
    set(CUBE_IDE cube-ide)
    set(HW_MCU src/hw/h503)
    set(LINKER_SCRIPT cube-ide/STM32H503CBTX_FLASH.ld)
    set(DEFINES STM32H503xx)
elseif(DCP405PLUS_MCU STREQUAL "H523")
    set(FIRMWARE module-dcp405plus-h523)
    set(CUBE_IDE cube-ide-h523)
    set(HW_MCU src/hw/h523)
    set(LINKER_SCRIPT cube-ide-h523/STM32H523CCTX_FLASH.ld)
    # r4B5 in the firmware description: BB3+ tells the two images apart by it
    set(DEFINES STM32H523xx BB3_MODULE_REVISION=0x0405)
else()
    message(FATAL_ERROR "DCP405PLUS_MCU is ${DCP405PLUS_MCU}, not H503 or H523")
endif()

stm32_add_firmware(${FIRMWARE}
    CPU cortex-m33
    FPU fpv5-sp-d16
    OPTIMIZATION -Os
    DEFINES ${DEFINES}
    LINKER_SCRIPT ${LINKER_SCRIPT}
    SOURCE_FOLDERS
        src
        src/hw
        src/hw/ADS131A04
        ${HW_MCU}
        ${CUBE_IDE}/Core/Src
        ${CUBE_IDE}/Core/Startup
        ${CUBE_IDE}/Drivers/STM32H5xx_HAL_Driver/Src
        cube-ide/USB/Class/CDC/Src
        cube-ide/USB/Core/Src
    SOURCES
        "${BB3_INTERFACE_DIR}/bb3-module.c"
        "${BB3_INTERFACE_DIR}/bb3-waveform.c"
    INCLUDES
        src
        ${HW_MCU}
        ${CUBE_IDE}/Core/Inc
        ${CUBE_IDE}/Drivers/STM32H5xx_HAL_Driver/Inc
        ${CUBE_IDE}/Drivers/STM32H5xx_HAL_Driver/Inc/Legacy
        ${CUBE_IDE}/Drivers/CMSIS/Device/ST/STM32H5xx/Include
        ${CUBE_IDE}/Drivers/CMSIS/Include
        cube-ide/USB/Core/Inc
        cube-ide/USB/Class/CDC/Inc
        "${BB3_INTERFACE_DIR}"
    INFO_SOURCE src/module_fields.c
)

# -Os to fit the 128 KB flash of the STM32H503, -O2 for the code that runs at the ADC rate (up to
# 128 kSPS) and at the DAC tick, and for the link with BB3+. The same files have
# -O2 in the .cproject of both STM32CubeIDE projects.
set_source_files_properties(
    src/hw/ADS131A04/ADS131A04.c
    src/hw/adc.c
    src/hw/dac.c
    src/dac_output.c
    src/hw/spi.c
    PROPERTIES COMPILE_OPTIONS -O2)
