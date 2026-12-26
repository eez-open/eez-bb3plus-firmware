cmake_minimum_required(VERSION 3.22)

set (PROJECT_NAME bb3-plus)

project(${PROJECT_NAME})

set (CMAKE_CXX_STANDARD 17)

if(MSVC)
  set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} /utf-8 /W4 /wd4100 /wd4214 /wd4200 /wd4244 /wd4456 /wd4457 /wd4458 /wd4459 /wd4245 /wd4389 /wd4706 /wd4611 /wd4310")
endif()

# The debug build is optimized too, for the speed of the simulator. (/RTC1, the run time
# checks of MSVC, can't be used with /O2.)
foreach(flags CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG)
    if(MSVC)
        string(REGEX REPLACE "/(Od|RTC1|Ob[0-9])" "" ${flags} "${${flags}}")
        string(APPEND ${flags} " /O2")
    else()
        string(APPEND ${flags} " -O2")
    endif()
endforeach()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/")

# (the simulator for the web browser, built with Emscripten, is in ../emscripten)

if(WIN32)
    # SDL2 for Windows: the prebuilt package from the SDL releases, downloaded into the build tree
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(SDL2
        URL https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-VC.zip
        URL_HASH SHA256=af347939395a58b365846aaea27391e69f9ec9d4dd650d6ac40802159b418a6e
    )
    FetchContent_MakeAvailable(SDL2)
    find_package(SDL2 CONFIG REQUIRED PATHS "${sdl2_SOURCE_DIR}/cmake" NO_DEFAULT_PATH)
    # without SDL2::SDL2main
    set(SDL2_LIBRARIES SDL2::SDL2)
else()
    set(SDL2_BUILDING_LIBRARY 1)
    find_package(SDL2 REQUIRED)
    include_directories(SYSTEM ${SDL2_INCLUDE_DIRS})
endif()

if (UNIX)
    set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} -fpermissive -pedantic")
endif (UNIX)

add_definitions(-DEEZ_PLATFORM_SIMULATOR)
add_definitions(-DEEZ_USE_SDL)
add_definitions(-DHAVE_STRTOLL)
include(${CMAKE_CURRENT_SOURCE_DIR}/../version.cmake)
add_definitions(-DFIRMWARE_VERSION_MAJOR=${BB3_VERSION_MAJOR})
add_definitions(-DFIRMWARE_VERSION_MINOR=${BB3_VERSION_MINOR})
add_definitions(-DSCPI_USER_CONFIG=1)

if(WIN32)
    ENABLE_LANGUAGE(RC)
    add_definitions(-D_CRT_SECURE_NO_WARNINGS)
    add_definitions(-DEEZ_PLATFORM_SIMULATOR_WIN32)
endif()

if (UNIX)
    add_definitions(-DEEZ_PLATFORM_SIMULATOR_UNIX)
endif()

include_directories(
    ../
    ../bb3/conf
    ../bb3/scpi
    ../eez-framework/src
    ../eez-framework/src/eez/libs/libscpi/inc
    ../bb3/libs/mqtt
    ../../modules/interface
    # the repository, for the files shared with SYSMCU
    ../..
)

if(WIN32)
    include_directories(../simulator/win32)
endif()

set(src_files)
set(header_files)

################################################################################
# Sources: BB3+ (src/bb3) and the EEZ Framework
file(GLOB_RECURSE src_eez
    ../bb3/*.cpp
    ../bb3/*.c
    ../eez-framework/src/eez/*.cpp
    ../eez-framework/src/eez/*.c
)
file(GLOB_RECURSE header_eez
    ../eez-framework/src/eez/*.h
)

list (APPEND src_files ${src_eez})
list (APPEND header_files ${header_eez})

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/.." PREFIX "eez" FILES ${src_files} ${header_eez})

# shared with SYSMCU: the coupling relay rules and the AC power sequence of the
# simulated board
set(SYSMCU_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-sysmcu-firmware/src")
set(src_sysmcu "${SYSMCU_SRC}/coupling_relays.c" "${SYSMCU_SRC}/ac_power.c")
list(APPEND src_files ${src_sysmcu})
set_source_files_properties(${src_sysmcu} PROPERTIES INCLUDE_DIRECTORIES "${SYSMCU_SRC}")
source_group("sysmcu" FILES ${src_sysmcu})

# shared with the modules: the function generator waveforms
set(BB3_INTERFACE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../modules/interface")
list(APPEND src_files "${BB3_INTERFACE_DIR}/bb3-waveform.c")
source_group("interface" FILES "${BB3_INTERFACE_DIR}/bb3-waveform.c")

################################################################################

if(WIN32)
    set(src_win32_specific
        ./icon.rc
    ) 
    list (APPEND src_files ${src_win32_specific})
    source_group("win32" FILES ${src_win32_specific})
endif()

add_executable(${PROJECT_NAME} ${src_files} ${header_files})

# SQLite of the field history
include(../bb3/libs/sqlite/sqlite.cmake)

# the sounds (src/bb3/sounds/*.wav)
include(../bb3/sounds/sounds.cmake)
bb3_add_sounds(${PROJECT_NAME})

target_compile_definitions(${PROJECT_NAME} PRIVATE
    TVG_STATIC
)

if(WIN32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX)
endif()

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()

if (UNIX)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} Threads::Threads)
endif ()

target_link_libraries(${PROJECT_NAME} ${SDL2_LIBRARIES})

# FreeType and HarfBuzz of the vector fonts (EEZ_OPTION_GUI_VECTOR_FONTS)
add_subdirectory(../eez-framework/third_party ${CMAKE_BINARY_DIR}/eez-third-party)
target_link_libraries(${PROJECT_NAME} eez-harfbuzz eez-freetype)

# the script language plugins: Python, and the one of the tests
# (tests/script-plugin)
add_subdirectory(../script-plugins/python ${CMAKE_BINARY_DIR}/script-python-build)
add_dependencies(${PROJECT_NAME} script-python-files)
add_subdirectory(../../tests/script-plugin ${CMAKE_BINARY_DIR}/script-test)
add_dependencies(${PROJECT_NAME} script-test)

if(WIN32)
    target_link_libraries(${PROJECT_NAME} wsock32 ws2_32)

    # Opt out of user-wide vcpkg integration: its applocal step registers SDL2.dll as a build output,
    # so IncrementalClean deletes it on the next no-change build.
    set_property(TARGET ${PROJECT_NAME} PROPERTY VS_GLOBAL_VcpkgEnabled false)

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:SDL2::SDL2>
            $<TARGET_FILE_DIR:${PROJECT_NAME}>)
endif()

