cmake_minimum_required(VERSION 3.10)

set (PROJECT_NAME "module-custom1")

project(${PROJECT_NAME})

# this project source files
file(GLOB_RECURSE src_files
    src/*.c
    src/*.h
)

add_library(${PROJECT_NAME} SHARED 
    ${src_files}
    ../interface/bb3-module.c
    ../interface/bb3-module-sim.c
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ../interface
)

source_group(TREE "../../..")

if(EMSCRIPTEN)
    set_target_properties(${PROJECT_NAME} PROPERTIES SUFFIX ".wasm")
    target_link_options(${PROJECT_NAME} PRIVATE -s SIDE_MODULE=1)
else()
    # Ensure consistent output name without extra 'lib' prefix on Unix,
    # so the built library is named module-custom1.so (not
    # libmodule-custom1.so), matching what the firmware's module
    # loader looks for.
    set_target_properties(${PROJECT_NAME} PROPERTIES
        OUTPUT_NAME ${PROJECT_NAME}
        PREFIX ""
    )

    if(UNIX)
        target_link_libraries(${PROJECT_NAME} m)
    endif()
endif()

if(MSVC)
    target_compile_definitions(${PROJECT_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Copy the library next to the BB3+ simulator executable, where the simulator
# loads module-* libraries from.
if(WIN32)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../src/simulator/build/win64/$<CONFIG>")
elseif(APPLE)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../src/simulator/build/macos")
elseif(UNIX AND NOT EMSCRIPTEN)
    set(SIMULATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../src/simulator/build/linux")
endif()

if(SIMULATOR_DIR)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SIMULATOR_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${PROJECT_NAME}> "${SIMULATOR_DIR}")
endif()
