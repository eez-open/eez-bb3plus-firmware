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

# The firmware of an STM32 as a CMake target, with the flags of STM32CubeIDE, so both
# builds give the same image.
#
#   stm32_add_firmware(<name>
#       CPU cortex-m33
#       FPU fpv5-sp-d16             # without it: soft float
#       OPTIMIZATION -O2
#       DEFINES STM32H503xx
#       LINKER_SCRIPT cube-ide/STM32H503CBTX_FLASH.ld
#       SOURCE_FOLDERS src src/hw cube-ide/Core/Src ... # the *.c and *.s in these folders
#                                                       # (not in their subfolders), in this order
#       SOURCES path/to/file.c ...  # optional extra source files
#       INCLUDES src cube-ide/Core/Inc ...
#       INFO_SOURCE src/module_fields.c) # the file with the firmware description,
#                                        # module_fields.c (EEZ Studio) in a module
#
# It writes <name>.elf, <name>.bin and <name>.hex into the build folder.
#
# FIRMWARE_BUILD (a CMake variable) is what tells two builds apart in the description
# (bb3_firmware_info_t), at most 31 characters. Without it, it is the last commit that
# changed the folders of the sources: this folder, the cmake files and the folders of
# SOURCES and INCLUDES outside this folder. If files in them are changed, "-dirty" and
# the time are added.

get_filename_component(STM32_FIRMWARE_CMAKE_DIR "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)

set(FIRMWARE_BUILD "" CACHE STRING "Build in the firmware description, without it the commit")

function(stm32_add_firmware NAME)
    cmake_parse_arguments(ARG "" "CPU;FPU;OPTIMIZATION;LINKER_SCRIPT;INFO_SOURCE" "DEFINES;SOURCE_FOLDERS;SOURCES;INCLUDES" ${ARGN})

    set(SOURCES "")
    foreach(FOLDER ${ARG_SOURCE_FOLDERS})
        file(GLOB FOLDER_SOURCES CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/${FOLDER}/*.c" "${CMAKE_CURRENT_SOURCE_DIR}/${FOLDER}/*.s")
        if(NOT FOLDER_SOURCES)
            message(FATAL_ERROR "no sources in ${FOLDER}")
        endif()
        list(APPEND SOURCES ${FOLDER_SOURCES})
    endforeach()
    list(APPEND SOURCES ${ARG_SOURCES})

    if(ARG_FPU)
        set(CPU_FLAGS -mcpu=${ARG_CPU} -mfpu=${ARG_FPU} -mfloat-abi=hard -mthumb)
    else()
        set(CPU_FLAGS -mcpu=${ARG_CPU} -mfloat-abi=soft -mthumb)
    endif()
    set(LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/${ARG_LINKER_SCRIPT}")

    add_executable(${NAME} ${SOURCES})
    set_target_properties(${NAME} PROPERTIES SUFFIX ".elf" LINK_DEPENDS "${LINKER_SCRIPT}")
    target_include_directories(${NAME} PRIVATE ${ARG_INCLUDES})
    target_compile_definitions(${NAME} PRIVATE
        $<$<COMPILE_LANGUAGE:C>:DEBUG> $<$<COMPILE_LANGUAGE:C>:USE_HAL_DRIVER> "$<$<COMPILE_LANGUAGE:C>:${ARG_DEFINES}>")
    target_compile_options(${NAME} PRIVATE
        ${CPU_FLAGS} --specs=nano.specs -g3
        $<$<COMPILE_LANGUAGE:C>:-std=gnu11>
        $<$<COMPILE_LANGUAGE:C>:${ARG_OPTIMIZATION}>
        $<$<COMPILE_LANGUAGE:C>:-ffunction-sections>
        $<$<COMPILE_LANGUAGE:C>:-fdata-sections>
        $<$<COMPILE_LANGUAGE:C>:-Wall>
        # the paths of this computer are not in the image
        "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=.")
    target_link_options(${NAME} PRIVATE
        ${CPU_FLAGS} "-T${LINKER_SCRIPT}" --specs=nosys.specs --specs=nano.specs -static
        -Wl,--gc-sections "-Wl,-Map=$<TARGET_FILE_DIR:${NAME}>/${NAME}.map")
    target_link_libraries(${NAME} PRIVATE -Wl,--start-group c m -Wl,--end-group)

    # the folders of the sources, for the build in the description
    set(BUILD_FOLDERS "${CMAKE_CURRENT_SOURCE_DIR}" "${STM32_FIRMWARE_CMAKE_DIR}")
    foreach(FILE_PATH ${ARG_SOURCES} ${ARG_INCLUDES})
        get_filename_component(FILE_PATH "${FILE_PATH}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT IS_DIRECTORY "${FILE_PATH}")
            get_filename_component(FILE_PATH "${FILE_PATH}" DIRECTORY)
        endif()
        string(FIND "${FILE_PATH}/" "${CMAKE_CURRENT_SOURCE_DIR}/" START)
        if(NOT START EQUAL 0)
            list(APPEND BUILD_FOLDERS "${FILE_PATH}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES BUILD_FOLDERS)
    string(JOIN "|" BUILD_FOLDERS ${BUILD_FOLDERS})

    # the build in the description: checked at every build, the file changes only
    # when the build does
    set(BUILD_HEADER "${CMAKE_CURRENT_BINARY_DIR}/firmware_build.h")
    add_custom_target(${NAME}-build-info
        COMMAND ${CMAKE_COMMAND} "-DHEADER=${BUILD_HEADER}" "-DFOLDERS=${BUILD_FOLDERS}" "-DFIRMWARE_BUILD=${FIRMWARE_BUILD}"
            -P "${STM32_FIRMWARE_CMAKE_DIR}/firmware-build.cmake"
        BYPRODUCTS "${BUILD_HEADER}"
        VERBATIM)
    add_dependencies(${NAME} ${NAME}-build-info)
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/${ARG_INFO_SOURCE}" PROPERTIES
        COMPILE_OPTIONS "-include;${BUILD_HEADER}"
        OBJECT_DEPENDS "${BUILD_HEADER}")

    add_custom_command(TARGET ${NAME} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${NAME}> $<TARGET_FILE_DIR:${NAME}>/${NAME}.bin
        COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${NAME}> $<TARGET_FILE_DIR:${NAME}>/${NAME}.hex
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${NAME}>
        VERBATIM)
endfunction()
