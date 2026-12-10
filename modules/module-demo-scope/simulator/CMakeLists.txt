cmake_minimum_required(VERSION 3.12)

set(PROJECT_NAME "module-demo-scope")

project(${PROJECT_NAME} C)

# _Static_assert
set(CMAKE_C_STANDARD 11)

# The hardware of the scope (src/scope_config.h):
#   cmake -S . -B build/win64 -A x64 -DSCOPE_NUM_CHANNELS=4 -DSCOPE_ADC_BITS=8
set(SCOPE_NUM_CHANNELS 2 CACHE STRING "The number of input channels: 2 or 4")
set(SCOPE_SAMPLE_RATE_MHZ 50 CACHE STRING "The sample rate of the ADC in MSa/s: 20, 50, 80 or 100")
set(SCOPE_ADC_BITS 12 CACHE STRING "The resolution of the ADC: 8, 10, 12 or 16 bits")
set(SCOPE_MEMORY_MB 16 CACHE STRING "The sample memory in MB: 8, 16, 32 or 64")

get_filename_component(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src" ABSOLUTE)
set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../interface")

# The sources of the module: everything in src/ except src/hw/, the code that
# only runs on a board (this example has none). src/simulator/hw_sim.c
# simulates the hardware.
file(GLOB_RECURSE SOURCES RELATIVE "${SRC_DIR}" CONFIGURE_DEPENDS "${SRC_DIR}/*.c")
list(FILTER SOURCES EXCLUDE REGEX "^hw/")
list(TRANSFORM SOURCES PREPEND "${SRC_DIR}/")

add_library(${PROJECT_NAME} SHARED
    ${SOURCES}
    ${BB3_INTERFACE_DIR}/bb3-module.c
    ${BB3_INTERFACE_DIR}/bb3-module-sim.c
)

# The code of src/ that is different in the simulator tests BB3_MODULE_SIMULATOR
target_compile_definitions(${PROJECT_NAME} PRIVATE
    BB3_MODULE_SIMULATOR
    SCOPE_NUM_CHANNELS=${SCOPE_NUM_CHANNELS}
    SCOPE_SAMPLE_RATE_MHZ=${SCOPE_SAMPLE_RATE_MHZ}
    SCOPE_ADC_BITS=${SCOPE_ADC_BITS}
    SCOPE_MEMORY_MB=${SCOPE_MEMORY_MB}
)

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
# loads module-* libraries from. Another configuration of the scope is built
# with -DSIMULATOR_DIR= (empty), so that it stays in its build folder.
if(WIN32)
    set(DEFAULT_SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/simulator/build/win64/$<CONFIG>")
elseif(APPLE)
    set(DEFAULT_SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/simulator/build/macos")
elseif(UNIX)
    set(DEFAULT_SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/simulator/build/linux")
endif()
set(SIMULATOR_DIR "${DEFAULT_SIMULATOR_DIR}" CACHE STRING "Where the library is copied to, the folder of the BB3+ simulator (empty: not copied)")

if(SIMULATOR_DIR)
    add_custom_target(${PROJECT_NAME}-copy ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SIMULATOR_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${PROJECT_NAME}> "${SIMULATOR_DIR}")
    add_dependencies(${PROJECT_NAME}-copy ${PROJECT_NAME})
endif()
