cmake_minimum_required(VERSION 3.10)

set(PROJECT_NAME "module-mio168plus")

project(${PROJECT_NAME} C)

set(CMAKE_C_STANDARD 11)

set(FW_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Core/Src/mio168")
set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-cm5-firmware/eez-bb3plus-module-interface")

# Only the part of the firmware that doesn't depend on the STM32 HAL: the comm
# protocol with BB3+, the assets, the SCPI commands and the logic of the inputs
# and outputs. The hardware drivers (ADC, DIN, DOUT, DACs, PWM, SPI,
# USB, ...) are replaced by src/module.c.
add_library(${PROJECT_NAME} SHARED
    src/module.c
    ${BB3_INTERFACE_DIR}/bb3-module.c
    ${FW_DIR}/protocol.c
    ${FW_DIR}/module_assets.c
    ${FW_DIR}/scpi.c
    ${FW_DIR}/module_scpi.c
    ${FW_DIR}/module_fields.c
    ${FW_DIR}/aout.c
    ${FW_DIR}/pwm.c
    ${FW_DIR}/funcgen.c
    ${FW_DIR}/cal.c
    ${FW_DIR}/acan.c
    ${FW_DIR}/afe3/ain.c
    ${FW_DIR}/readings.c
    ${FW_DIR}/streams.c
)

# The readings are kept for 1 s (64 ms in the firmware), the frame exchanges
# with BB3+ are not as regular as the firmware main loop.
target_compile_definitions(${PROJECT_NAME} PRIVATE MIO168_SIMULATOR READINGS_RING_SIZE=16384)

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
elseif(UNIX AND NOT EMSCRIPTEN)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-cm5-firmware/src/simulator/build/linux")
endif()

if(SIMULATOR_DIR)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SIMULATOR_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${PROJECT_NAME}> "${SIMULATOR_DIR}")
endif()
