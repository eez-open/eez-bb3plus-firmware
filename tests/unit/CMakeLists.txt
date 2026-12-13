# Unit tests of BB3+ code that runs without the simulator (C and C++).
# node tests/run.mjs unit configures, builds and runs them.

cmake_minimum_required(VERSION 3.16)

project(bb3plus_unit_tests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/../../src")
# the SYSMCU firmware: the coupling relay rules, the AC power sequence, the
# buzzer patterns and the supervisor
set(SYSMCU "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-sysmcu-firmware/src")
# the module interface: the readings a module keeps for the sample streams,
# and the module runtime
set(INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../../modules/interface")

add_executable(unit-tests
    test_main.cpp
    coupling_relays_test.cpp
    ${SYSMCU}/coupling_relays.c
    ac_power_test.cpp
    ${SYSMCU}/ac_power.c
    buzzer_test.cpp
    ${SYSMCU}/buzzer.c
    supervisor_test.cpp
    ${SYSMCU}/supervisor.c
    uart_bitbang_test.cpp
    ${SRC}/cm5/uart_bitbang.cpp
    readings_test.cpp
    ${INTERFACE}/bb3-readings.c
    module_runtime_test.cpp
    module_streams_test.cpp
    ${INTERFACE}/bb3-module.c
)

target_include_directories(unit-tests PRIVATE "${SYSMCU}")

if(MSVC)
    target_compile_options(unit-tests PRIVATE /W4)
    target_compile_definitions(unit-tests PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(unit-tests PRIVATE -Wall -Wextra)
endif()
