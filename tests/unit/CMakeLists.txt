# Unit tests of BB3+ code that runs without the simulator (C and C++).
# node tests/run.mjs unit configures, builds and runs them.

cmake_minimum_required(VERSION 3.16)

project(bb3plus_unit_tests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/../../src")

add_executable(unit-tests
    test_main.cpp
    coupling_relays_test.cpp
    ${SRC}/bb3/coupling/coupling_relays.c
    uart_bitbang_test.cpp
    ${SRC}/cm5/uart_bitbang.cpp
)

if(MSVC)
    target_compile_options(unit-tests PRIVATE /W4)
    target_compile_definitions(unit-tests PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(unit-tests PRIVATE -Wall -Wextra)
endif()
