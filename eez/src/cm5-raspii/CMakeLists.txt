cmake_minimum_required(VERSION 3.22)

set (PROJECT_NAME bb3-plus)

project(${PROJECT_NAME})

set (CMAKE_CXX_STANDARD 17)

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/")

set(SDL2_BUILDING_LIBRARY 1)
find_package(SDL2 REQUIRED)
find_package(SDL2_image REQUIRED)
include_directories(SYSTEM ${SDL2_INCLUDE_DIRS})
include_directories(SYSTEM ${SDL2IMAGE_INCLUDE_DIR})

find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED wayland-client)

set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} -fpermissive -pedantic -Wno-int-to-pointer-cast -O2 -g")

add_definitions(-DEEZ_USE_SDL)
add_definitions(-DHAVE_STRTOLL)
add_definitions(-DFIRMWARE_VERSION_MAJOR=0)
add_definitions(-DFIRMWARE_VERSION_MINOR=1)
add_definitions(-DSCPI_USER_CONFIG=1)

add_definitions(-DEEZ_PLATFORM_CM5_RASPI)

# add_definitions(-DEEZ_USE_WAYLAND)

include_directories(
    ../
    ../bb3/conf
    ../bb3/scpi
    ../eez-framework/src
    ../eez-framework/src/eez/libs/agg
    ../eez-framework/src/eez/libs/libscpi/inc
    ../eez-framework/src/eez/platform/simulator
    ../bb3/libs/mqtt
)

include_directories(SYSTEM
    ../micropython
    ../micropython/ports/bb3
)

set(src_files)
set(header_files)

set(LAYER_SHELL_PROTOCOL ${CMAKE_CURRENT_SOURCE_DIR}/wlr-layer-shell-unstable-v1.xml)
set(XDG_SHELL_PROTOCOL ${CMAKE_CURRENT_SOURCE_DIR}/xdg-shell.xml)
set(LAYER_SHELL_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(LAYER_SHELL_PROTOCOL_HEADER ${LAYER_SHELL_GENERATED_DIR}/wlr-layer-shell-unstable-v1-client-protocol.h)
set(LAYER_SHELL_PROTOCOL_SOURCE ${LAYER_SHELL_GENERATED_DIR}/wlr-layer-shell-unstable-v1-protocol.c)
set(XDG_SHELL_PROTOCOL_HEADER ${LAYER_SHELL_GENERATED_DIR}/xdg-shell-client-protocol.h)
set(XDG_SHELL_PROTOCOL_SOURCE ${LAYER_SHELL_GENERATED_DIR}/xdg-shell-protocol.c)

add_custom_command(
    OUTPUT
        ${LAYER_SHELL_PROTOCOL_HEADER}
        ${LAYER_SHELL_PROTOCOL_SOURCE}
        ${XDG_SHELL_PROTOCOL_HEADER}
        ${XDG_SHELL_PROTOCOL_SOURCE}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${LAYER_SHELL_GENERATED_DIR}
    COMMAND wayland-scanner client-header ${LAYER_SHELL_PROTOCOL} ${LAYER_SHELL_PROTOCOL_HEADER}
    COMMAND wayland-scanner private-code ${LAYER_SHELL_PROTOCOL} ${LAYER_SHELL_PROTOCOL_SOURCE}
    COMMAND wayland-scanner client-header ${XDG_SHELL_PROTOCOL} ${XDG_SHELL_PROTOCOL_HEADER}
    COMMAND wayland-scanner private-code ${XDG_SHELL_PROTOCOL} ${XDG_SHELL_PROTOCOL_SOURCE}
    DEPENDS ${LAYER_SHELL_PROTOCOL} ${XDG_SHELL_PROTOCOL}
)

################################################################################
# EEZ Framework files
file(GLOB_RECURSE src_eez
    ./touch.cpp
    ../bb3/*.cpp
    ../bb3/*.c
    ../eez-framework/src/eez/*.cpp
    ../eez-framework/src/eez/*.c
)

file(GLOB_RECURSE src_micropython
    ../micropython/extmod/virtpin.c
    ../micropython/extmod/utime_mphal.c

    ../micropython/ports/bb3/main.c
    ../micropython/ports/bb3/gccollect.cpp
    ../micropython/ports/bb3/mphalport.cpp

    ../micropython/ports/bb3/mod/eez/modeez_table.c
    ../micropython/ports/bb3/mod/eez/modeez.cpp
    ../micropython/ports/bb3/mod/utime/modutime.c

    ../micropython/py/*.c
)
set_source_files_properties(${src_micropython} PROPERTIES COMPILE_FLAGS "-w")

file(GLOB_RECURSE header_eez
    ../eez-framework/src/eez/*.h
)

list (APPEND src_files ${src_eez} ${src_micropython})
list (APPEND src_files
    ./layer_shell_display.cpp
    ./sysmcu.cpp
    ${LAYER_SHELL_PROTOCOL_SOURCE}
    ${XDG_SHELL_PROTOCOL_SOURCE}
)
list (APPEND header_files ${header_eez})

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/.." PREFIX "eez" FILES ${src_files} ${header_eez})

################################################################################

add_executable(${PROJECT_NAME} ${src_files} ${header_files})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LAYER_SHELL_GENERATED_DIR}
    ${WAYLAND_CLIENT_INCLUDE_DIRS}
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    TVG_STATIC
    NOMINMAX
)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(${PROJECT_NAME} Threads::Threads bsd)

target_link_libraries(${PROJECT_NAME} ${SDL2_LIBRARIES} ${SDL2_IMAGE_LIBRARIES} ${WAYLAND_CLIENT_LIBRARIES})
