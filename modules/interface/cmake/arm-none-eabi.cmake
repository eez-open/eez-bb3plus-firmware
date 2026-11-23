# EEZ BB3+ module interface
#
# MIT License
# Copyright (C) 2026-present, Envox d.o.o.
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

# CMake toolchain file for the firmware of an STM32: arm-none-eabi-gcc, the version of
# STM32CubeIDE 1.19 (13.3.rel1). Looked for in the folder ARM_GCC_BIN (a CMake or an
# environment variable), in PATH, then on Windows in C:/ST/STM32CubeIDE_*.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

if(NOT ARM_GCC_BIN)
    set(ARM_GCC_BIN "$ENV{ARM_GCC_BIN}")
endif()
# for the compiler checks of CMake, they run this file again
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ARM_GCC_BIN)

if(NOT ARM_GCC_BIN)
    find_program(ARM_GCC_IN_PATH arm-none-eabi-gcc)
    if(ARM_GCC_IN_PATH)
        get_filename_component(ARM_GCC_BIN "${ARM_GCC_IN_PATH}" DIRECTORY)
    else()
        file(GLOB ARM_GCC_FOLDERS
            "C:/ST/STM32CubeIDE_*/STM32CubeIDE/plugins/*gnu-tools-for-stm32.13.3.rel1.win32*/tools/bin")
        if(NOT ARM_GCC_FOLDERS)
            message(FATAL_ERROR "arm-none-eabi-gcc not found, set ARM_GCC_BIN to its folder")
        endif()
        list(SORT ARM_GCC_FOLDERS COMPARE NATURAL)
        list(GET ARM_GCC_FOLDERS -1 ARM_GCC_BIN)
    endif()
endif()

set(ARM_GCC_SUFFIX "")
if(CMAKE_HOST_WIN32)
    set(ARM_GCC_SUFFIX ".exe")
endif()
set(CMAKE_C_COMPILER "${ARM_GCC_BIN}/arm-none-eabi-gcc${ARM_GCC_SUFFIX}")
set(CMAKE_ASM_COMPILER "${CMAKE_C_COMPILER}")
set(CMAKE_OBJCOPY "${ARM_GCC_BIN}/arm-none-eabi-objcopy${ARM_GCC_SUFFIX}")
set(CMAKE_SIZE "${ARM_GCC_BIN}/arm-none-eabi-size${ARM_GCC_SUFFIX}")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
