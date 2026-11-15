cmake_minimum_required(VERSION 3.10)

set(PROJECT_NAME "module-dcp405plus")

project(${PROJECT_NAME} C)

# _Static_assert
set(CMAKE_C_STANDARD 11)

set(FW_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Core/Src/dcp405")
set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-cm5-firmware/eez-bb3plus-module-interface")

# The firmware files compiled for the simulator: everything in Core/Src/dcp405
# that doesn't use the STM32 HAL. The files that do (dcp405.c, hw.c, dac.c,
# adc.c, ioexp.c, spi3.c, spi.c, usb.c: the hardware and the links with BB3+)
# are replaced by src/module.c. dcp405.h and src/module.c refer to this list.
add_library(${PROJECT_NAME} SHARED
    src/module.c
    ${BB3_INTERFACE_DIR}/bb3-module.c
    ${FW_DIR}/protocol.c
    ${FW_DIR}/channel.c
    ${FW_DIR}/coupling.c
    ${FW_DIR}/cal.c
    ${FW_DIR}/transient.c
    ${FW_DIR}/scpi.c
    ${FW_DIR}/module_scpi.c
    ${FW_DIR}/module_fields.c
    ${FW_DIR}/dac_output.c
    ${FW_DIR}/streams.c
    ${FW_DIR}/module_assets.c
)

target_compile_definitions(${PROJECT_NAME} PRIVATE DCP405_SIMULATOR)

target_include_directories(${PROJECT_NAME} PRIVATE
    "${BB3_INTERFACE_DIR}"
)

# Name must be module-*.dll/.so/.dylib, without the 'lib' prefix on Unix,
# that's what the BB3+ simulator module loader looks for.
set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME ${PROJECT_NAME}
    PREFIX ""
)

if(APPLE)
    set_target_properties(${PROJECT_NAME} PROPERTIES SUFFIX ".dylib")
elseif(UNIX)
    set_target_properties(${PROJECT_NAME} PROPERTIES SUFFIX ".so")
endif()

if(UNIX)
    target_link_libraries(${PROJECT_NAME} m)
endif()

if(MSVC)
    target_compile_definitions(${PROJECT_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Copy the library next to the BB3+ simulator executable, where the simulator
# loads module-* libraries from.
if(WIN32)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-cm5-firmware/src/simulator/build/win64/$<CONFIG>")
elseif(APPLE)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-cm5-firmware/src/simulator/build/macos")
elseif(UNIX)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-cm5-firmware/src/simulator/build/linux")
endif()

if(SIMULATOR_DIR)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SIMULATOR_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${PROJECT_NAME}> "${SIMULATOR_DIR}")
endif()
