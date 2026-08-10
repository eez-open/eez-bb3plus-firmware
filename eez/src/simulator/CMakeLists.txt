cmake_minimum_required(VERSION 3.22)

set (PROJECT_NAME bb3-plus)

project(${PROJECT_NAME})

set (CMAKE_CXX_STANDARD 17)

if(MSVC)
  set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} /utf-8 /W4 /wd4100 /wd4214 /wd4200 /wd4244 /wd4456 /wd4457 /wd4458 /wd4459 /wd4245 /wd4389 /wd4706 /wd4611 /wd4310")
endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/")

if(${CMAKE_SYSTEM_NAME} STREQUAL "Emscripten")
    set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} -Wunused-const-variable -Wno-nested-anon-types -Wno-dollar-in-identifier-extension -O2 -sUSE_SDL=2")
    set(CMAKE_EXE_LINKER_FLAGS  "${CMAKE_CXX_FLAGS} -s DEMANGLE_SUPPORT=1 -s FORCE_FILESYSTEM=1 -s ALLOW_MEMORY_GROWTH=1 -s INITIAL_MEMORY=83886080 -s LLD_REPORT_UNDEFINED -sUSE_SDL=2 --bind -lidbfs.js --pre-js ${PROJECT_SOURCE_DIR}/src/platform/simulator/emscripten/pre.js")
    #set(CMAKE_EXE_LINKER_FLAGS  "${CMAKE_EXE_LINKER_FLAGS} --preload-file ../../images/eez.png")
    add_definitions(-DEMCC_DEBUG)
endif()

if(NOT(${CMAKE_SYSTEM_NAME} STREQUAL "Emscripten"))
    set(SDL2_BUILDING_LIBRARY 1)
    find_package(SDL2 REQUIRED)
    find_package(SDL2_image REQUIRED)
    include_directories(SYSTEM ${SDL2_INCLUDE_DIRS})
    include_directories(SYSTEM ${SDL2IMAGE_INCLUDE_DIR})
endif()

if (UNIX)
    set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} -fpermissive -pedantic")
endif (UNIX)

add_definitions(-DEEZ_PLATFORM_SIMULATOR)
add_definitions(-DEEZ_USE_SDL)
add_definitions(-DHAVE_STRTOLL)
add_definitions(-DFIRMWARE_VERSION_MAJOR=0)
add_definitions(-DFIRMWARE_VERSION_MINOR=1)
add_definitions(-DSCPI_USER_CONFIG=1)

if(WIN32)
    ENABLE_LANGUAGE(RC)
    add_definitions(-D_CRT_SECURE_NO_WARNINGS)
    add_definitions(-DEEZ_PLATFORM_SIMULATOR_WIN32)
endif()

if (UNIX)
    add_definitions(-DEEZ_PLATFORM_SIMULATOR_UNIX)
endif()

if(${CMAKE_SYSTEM_NAME} STREQUAL "Emscripten")
    add_definitions(-DEEZ_PLATFORM_SIMULATOR_EMSCRIPTEN)
endif()

include_directories(
    ../
    ../bb3/conf
    ../bb3/scpi
    ../eez-framework/src
    ../eez-framework/src/eez/libs/agg
    ../eez-framework/src/eez/libs/libscpi/inc
    ../eez-framework/src/eez/platform/simulator
    ../micropython
    ../micropython/ports/bb3
    ../bb3/libs/mqtt
    ../../../bb3-plus-dib-interface
)

if(WIN32)
    include_directories(../simulator/win32)
endif()

set(src_files)
set(header_files)

################################################################################
# EEZ Framework files
file(GLOB_RECURSE src_eez
    ../bb3/*.cpp
    ../bb3/*.c
    ../eez-framework/src/eez/*.cpp
    ../eez-framework/src/eez/*.c

    # MicroPython files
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
file(GLOB_RECURSE header_eez
    ../eez-framework/src/eez/*.h
)

list (APPEND src_files ${src_eez})
list (APPEND header_files ${header_eez})

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/.." PREFIX "eez" FILES ${src_files} ${header_eez})

################################################################################

if(WIN32)
    set(src_win32_specific
        ./icon.rc
    ) 
    list (APPEND src_files ${src_win32_specific})
    source_group("win32" FILES ${src_win32_specific})

    set(SOURCES ./icon.rc ${src_files})
endif()

add_executable(${PROJECT_NAME} ${src_files} ${header_files})

target_compile_definitions(${PROJECT_NAME} PRIVATE
    TVG_STATIC
    NOMINMAX
)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()

if (UNIX AND NOT(${CMAKE_SYSTEM_NAME} STREQUAL "Emscripten"))
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} Threads::Threads bsd)
endif ()

target_link_libraries(${PROJECT_NAME} ${SDL2_LIBRARIES} ${SDL2_IMAGE_LIBRARIES})

if(WIN32)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(SDL2_ARCH x64)
    else()
        set(SDL2_ARCH x86)
    endif()

    target_link_libraries(${PROJECT_NAME} wsock32 ws2_32)

    # Opt out of user-wide vcpkg integration: its applocal step registers SDL2.dll as a build output,
    # so IncrementalClean deletes it on the next no-change build.
    set_property(TARGET ${PROJECT_NAME} PROPERTY VS_GLOBAL_VcpkgEnabled false)

    file(TO_CMAKE_PATH "$ENV{SDL2DIR}" SDL2DIR)
    file(TO_CMAKE_PATH "$ENV{SDL2IMAGEDIR}" SDL2IMAGEDIR)

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2DIR}/lib/${SDL2_ARCH}/SDL2.dll"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2IMAGEDIR}/lib/${SDL2_ARCH}/libjpeg-9.dll"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)
    
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2IMAGEDIR}/lib/${SDL2_ARCH}/libpng16-16.dll"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2IMAGEDIR}/lib/${SDL2_ARCH}/libtiff-5.dll"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2IMAGEDIR}/lib/${SDL2_ARCH}/libwebp-7.dll"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2IMAGEDIR}/lib/${SDL2_ARCH}/SDL2_image.dll"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2IMAGEDIR}/lib/${SDL2_ARCH}/zlib1.dll"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)
endif()


if(${CMAKE_SYSTEM_NAME} STREQUAL "Emscripten")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${PROJECT_SOURCE_DIR}/src/platform/simulator/emscripten"
        $<TARGET_FILE_DIR:${PROJECT_NAME}>)
endif()
