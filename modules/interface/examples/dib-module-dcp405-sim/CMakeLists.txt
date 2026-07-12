cmake_minimum_required(VERSION 3.10)

set (PROJECT_NAME "dib-module-dcp405-sim")

project(${PROJECT_NAME})

# this project source files
file(GLOB_RECURSE src_files
    src/*.c
    src/*.h
)

add_library(${PROJECT_NAME} SHARED 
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