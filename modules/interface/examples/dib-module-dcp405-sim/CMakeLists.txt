cmake_minimum_required(VERSION 3.10)

set (PROJECT_NAME "dib-module-dcp405-sim")

project(${PROJECT_NAME})

include_directories(
    include
)

# libscpi
set (LIB_SCPI "../../libs/scpi-parser/libscpi")
include_directories(${LIB_SCPI}/inc)
add_definitions(-DHAVE_STRTOLL=1)
file(GLOB_RECURSE libscpi_files
    ${LIB_SCPI}/inc/*.h
    ${LIB_SCPI}/src/*.c
    ${LIB_SCPI}/src/*.h
)

# libscpi is a third-party library, silence its MSVC warnings
if(MSVC)
    set_source_files_properties(${libscpi_files} PROPERTIES
        COMPILE_DEFINITIONS _CRT_SECURE_NO_WARNINGS
        COMPILE_FLAGS "/wd4244 /wd4146"
    )
endif()

# this project source files
file(GLOB_RECURSE src_files
    src/*.c
    src/*.h
)

add_library(${PROJECT_NAME} SHARED 
    ${libscpi_files}

    ${src_files}
)

source_group(TREE "../../../..")

if(EMSCRIPTEN)
    set_target_properties(${PROJECT_NAME} PROPERTIES SUFFIX ".wasm")
    target_link_options(${PROJECT_NAME} PRIVATE -s SIDE_MODULE=1)
else()
    # Ensure consistent output name without extra 'lib' prefix on Unix,
    # so the built library is named dib-module-dcp405-sim.so (not
    # libdib-module-dcp405-sim.so), matching what the firmware's DIB module
    # loader looks for.
    set_target_properties(${PROJECT_NAME} PROPERTIES
        OUTPUT_NAME ${PROJECT_NAME}
        PREFIX ""
    )

    if(UNIX)
        set(THREADS_PREFER_PTHREAD_FLAG ON)
        find_package(Threads REQUIRED)
        target_link_libraries(${PROJECT_NAME} m Threads::Threads)
    endif()
endif()