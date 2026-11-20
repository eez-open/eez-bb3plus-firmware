# The same file as in eez-bb3plus-module-interface/cmake.

# Writes the header with BB3_FIRMWARE_BUILD, see stm32-firmware.cmake:
#   cmake -DHEADER=... -DSOURCE_DIR=... -DFIRMWARE_BUILD=... -P firmware-build.cmake

if(NOT FIRMWARE_BUILD)
    execute_process(COMMAND git -C "${SOURCE_DIR}" rev-parse --short=7 HEAD
        OUTPUT_VARIABLE COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE RESULT)
    string(TIMESTAMP NOW "%Y-%m-%d %H:%M")
    if(NOT RESULT EQUAL 0)
        set(FIRMWARE_BUILD "${NOW}")
    else()
        execute_process(COMMAND git -C "${SOURCE_DIR}" status --porcelain --untracked-files=no
            OUTPUT_VARIABLE CHANGES OUTPUT_STRIP_TRAILING_WHITESPACE)
        set(FIRMWARE_BUILD "${COMMIT}")
        if(CHANGES)
            string(APPEND FIRMWARE_BUILD "-dirty ${NOW}")
        endif()
    endif()
endif()

string(SUBSTRING "${FIRMWARE_BUILD}" 0 31 FIRMWARE_BUILD)
set(TEXT "#define BB3_FIRMWARE_BUILD \"${FIRMWARE_BUILD}\"\n")

set(OLD "")
if(EXISTS "${HEADER}")
    file(READ "${HEADER}" OLD)
endif()
if(NOT OLD STREQUAL TEXT)
    file(WRITE "${HEADER}" "${TEXT}")
endif()
