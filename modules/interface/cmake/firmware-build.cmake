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

# Writes the header with BB3_FIRMWARE_BUILD, see stm32-firmware.cmake:
#   cmake -DHEADER=... -DFOLDERS=<folder>|<folder>... -DFIRMWARE_BUILD=... -P firmware-build.cmake
#
# Without FIRMWARE_BUILD: the last commit that changed one of the folders (each folder is
# asked in its own repository), with "-dirty" and the time if files in them are changed.

if(NOT FIRMWARE_BUILD)
    string(REPLACE "|" ";" FOLDERS "${FOLDERS}")
    set(COMMIT "")
    set(COMMIT_TIME 0)
    set(CHANGES "")
    foreach(FOLDER ${FOLDERS})
        execute_process(COMMAND git -C "${FOLDER}" log -1 --abbrev=7 "--format=%ct %h" -- .
            OUTPUT_VARIABLE LAST OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE RESULT)
        if(RESULT EQUAL 0 AND LAST)
            string(REPLACE " " ";" LAST "${LAST}")
            list(GET LAST 0 TIME)
            list(GET LAST 1 HASH)
            if(TIME GREATER COMMIT_TIME)
                set(COMMIT_TIME ${TIME})
                set(COMMIT ${HASH})
            endif()
            execute_process(COMMAND git -C "${FOLDER}" status --porcelain --untracked-files=no -- .
                OUTPUT_VARIABLE FOLDER_CHANGES OUTPUT_STRIP_TRAILING_WHITESPACE)
            string(APPEND CHANGES "${FOLDER_CHANGES}")
        endif()
    endforeach()
    string(TIMESTAMP NOW "%Y-%m-%d %H:%M")
    if(NOT COMMIT)
        set(FIRMWARE_BUILD "${NOW}")
    else()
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
