cmake_minimum_required(VERSION 3.12)

set(PROJECT_NAME "module-mio168plus")

project(${PROJECT_NAME} C)

set(CMAKE_C_STANDARD 11)

get_filename_component(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src" ABSOLUTE)
set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../interface")

# The sources of the module: everything in src/ except src/hw/, the hardware
# drivers (ADC, DIN, DOUT, DACs, PWM, SPI, USB, ...) that use the STM32 HAL.
# src/simulator/hw_sim.c replaces them.
file(GLOB_RECURSE SOURCES RELATIVE "${SRC_DIR}" CONFIGURE_DEPENDS "${SRC_DIR}/*.c")
list(FILTER SOURCES EXCLUDE REGEX "^hw/")
list(TRANSFORM SOURCES PREPEND "${SRC_DIR}/")

add_library(${PROJECT_NAME} SHARED
    ${SOURCES}
    ${BB3_INTERFACE_DIR}/bb3-module.c
    ${BB3_INTERFACE_DIR}/bb3-module-sim.c
    ${BB3_INTERFACE_DIR}/bb3-waveform.c
)

# The picture of the front mask for the front panel of the simulator
include(${BB3_INTERFACE_DIR}/cmake/embed-file.cmake)
bb3_embed_file(${PROJECT_NAME} "${SRC_DIR}/simulator/front_mask.qoi" front_mask_qoi)

# The code of src/ that is different in the simulator tests BB3_MODULE_SIMULATOR
target_compile_definitions(${PROJECT_NAME} PRIVATE BB3_MODULE_SIMULATOR)

# The readings are kept for 1 s (64 ms in the firmware), the frame exchanges
# with BB3+ are not as regular as the firmware main loop.
target_compile_definitions(${PROJECT_NAME} PRIVATE READINGS_RING_SIZE=16384)

target_include_directories(${PROJECT_NAME} PRIVATE
    "${SRC_DIR}"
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
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/simulator/build/win64/$<CONFIG>")
elseif(APPLE)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/simulator/build/macos")
elseif(UNIX AND NOT EMSCRIPTEN)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/simulator/build/linux")
endif()

if(SIMULATOR_DIR)
    add_custom_target(${PROJECT_NAME}-copy ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SIMULATOR_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${PROJECT_NAME}> "${SIMULATOR_DIR}")
    add_dependencies(${PROJECT_NAME}-copy ${PROJECT_NAME})
endif()
