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

# bb3_embed_file(<target> <file> <name>): makes <name>.h with the bytes of the file,
#
#   static const unsigned char <name>[] = { ... };
#
# for the sources of the target, made again when the file changes. E.g. the
# picture of the front mask of a module in the simulator (bb3_sim_front_t in
# bb3-module-library.h).

if(CMAKE_SCRIPT_MODE_FILE)
    # the build step: cmake -DIN=... -DOUT=... -DNAME=... -P embed-file.cmake
    file(READ "${IN}" bytes HEX)
    string(REGEX REPLACE "(................................)" "\\1\n" bytes "${bytes}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
    get_filename_component(file_name "${IN}" NAME)
    file(WRITE "${OUT}" "// made from ${file_name} by embed-file.cmake\nstatic const unsigned char ${NAME}[] = {\n${bytes}\n};\n")
    return()
endif()

set(BB3_EMBED_FILE_SCRIPT "${CMAKE_CURRENT_LIST_FILE}")

function(bb3_embed_file target file name)
    get_filename_component(file "${file}" ABSOLUTE)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/embedded")
    set(out "${dir}/${name}.h")
    file(MAKE_DIRECTORY "${dir}")
    add_custom_command(
        OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} "-DIN=${file}" "-DOUT=${out}" "-DNAME=${name}" -P "${BB3_EMBED_FILE_SCRIPT}"
        DEPENDS "${file}" "${BB3_EMBED_FILE_SCRIPT}"
        VERBATIM
    )
    target_sources(${target} PRIVATE "${out}")
    target_include_directories(${target} PRIVATE "${dir}")
endfunction()
