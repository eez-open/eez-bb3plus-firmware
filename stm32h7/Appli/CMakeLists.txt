cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Compiler options
set(STM32_MCU_FLAGS  "-mcpu=cortex-m7 -mfpu=fpv5-d16 -mfloat-abi=hard" )

#Linker options
set(STM32_LINKER_SCRIPT stm32h7rsxx_RAMxspi1_ROMxspi2.ld)
set(STM32_LINKER_OPTION "-u _printf_float")

# Set the project name
set(CMAKE_PROJECT_NAME eez-bb3plus-cm5-firmware_Appli)
project(${CMAKE_PROJECT_NAME})

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Include mx-generated
include("mx-generated.cmake")


# In order to use CMake for cross-compiling
set(CMAKE_CXX_COMPILER_FORCED "true")

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    EEZ_PLATFORM_STM32

    FIRMWARE_VERSION_MAJOR=0
    FIRMWARE_VERSION_MINOR=1

    SCPI_USER_CONFIG=1
)

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/NemaGFX/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/bb3/conf
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/bb3/scpi
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/eez-framework/src
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/eez-framework/src/eez/libs/agg
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/eez-framework/src/eez/libs/libscpi/inc
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/ports/bb3

    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/bb3/scpi

    ${CMAKE_CURRENT_SOURCE_DIR}/../Middlewares/ST/STM32_USB_Host_Library/Class/HUB/Inc
)

# Add sources to executable

set(other_SRCS)

file(GLOB_RECURSE other_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/bb3/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/bb3/*.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/eez-framework/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/eez-framework/*.c
    # MicroPython files
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/extmod/virtpin.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/extmod/utime_mphal.c

    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/ports/bb3/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/ports/bb3/gccollect.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/ports/bb3/mphalport.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/ports/bb3/mod/eez/modeez_table.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/ports/bb3/mod/eez/modeez.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/ports/bb3/mod/utime/modutime.c

    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/micropython/py/*.c
)

target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    ${other_SRCS}
)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

target_link_libraries(${CMAKE_PROJECT_NAME}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../eez/src/NemaGFX/lib/core/cortex_m7/gcc/libnemagfx-float-abi-hard.a
)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Validate that STM32CubeMX code is compatible with C standard
if((CMAKE_C_STANDARD EQUAL 90) OR (CMAKE_C_STANDARD EQUAL 99))
    message(ERROR "Generated code requires C11 or higher")
endif()

# Generate Intel HEX image next to the ELF output.
if(NOT CMAKE_OBJCOPY)
    find_program(CMAKE_OBJCOPY arm-none-eabi-objcopy)
endif()

if(CMAKE_OBJCOPY)
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O ihex
            $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
            $<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>/$<TARGET_FILE_BASE_NAME:${CMAKE_PROJECT_NAME}>.hex
        COMMENT "Generating HEX file for ${CMAKE_PROJECT_NAME}"
    )
else()
    message(WARNING "objcopy not found; HEX file will not be generated for ${CMAKE_PROJECT_NAME}")
endif()









