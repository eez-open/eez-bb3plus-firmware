cmake_minimum_required(VERSION 3.22)

set (PROJECT_NAME bb3-plus)

project(${PROJECT_NAME})

set (CMAKE_CXX_STANDARD 17)

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/")

set(SDL2_BUILDING_LIBRARY 1)
find_package(SDL2 REQUIRED)
include_directories(SYSTEM ${SDL2_INCLUDE_DIRS})

set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} -fpermissive -pedantic -Wno-int-to-pointer-cast -O2 -g -fno-omit-frame-pointer")

add_definitions(-DEEZ_USE_SDL)
add_definitions(-DHAVE_STRTOLL)
include(${CMAKE_CURRENT_SOURCE_DIR}/../version.cmake)
add_definitions(-DFIRMWARE_VERSION_MAJOR=${BB3_VERSION_MAJOR})
add_definitions(-DFIRMWARE_VERSION_MINOR=${BB3_VERSION_MINOR})
# the version of the Debian package (debian/rules)
if(BB3_PACKAGE_VERSION)
    add_definitions(-DBB3_PACKAGE_VERSION="${BB3_PACKAGE_VERSION}")
endif()
add_definitions(-DSCPI_USER_CONFIG=1)

add_definitions(-DEEZ_PLATFORM_CM5_RASPI)

include_directories(
    ../
    ../bb3/conf
    ../bb3/scpi
    ../eez-framework/src
    ../eez-framework/src/eez/libs/libscpi/inc
    ../bb3/libs/mqtt
    ../../eez-bb3plus-module-interface
    # the repository, for the files shared with SYSMCU
    ../..
)

################################################################################
# Sources: BB3+ (src/bb3), the EEZ Framework and the CM5 platform (this folder)

file(GLOB_RECURSE src_bb3
    ../bb3/*.cpp
    ../bb3/*.c
)

file(GLOB_RECURSE src_eez
    ../eez-framework/src/eez/*.cpp
    ../eez-framework/src/eez/*.c
)

file(GLOB_RECURSE header_eez
    ../eez-framework/src/eez/*.h
)

file(GLOB src_cm5
    ./*.cpp
)

set(src_files ${src_bb3} ${src_eez} ${src_cm5})

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/.." PREFIX "eez" FILES ${src_files} ${header_eez})

# shared with SYSMCU: the coupling relay rules
set(SYSMCU_CORE "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-sysmcu-firmware/Core")
list(APPEND src_files "${SYSMCU_CORE}/Src/coupling_relays.c")
set_source_files_properties("${SYSMCU_CORE}/Src/coupling_relays.c" PROPERTIES INCLUDE_DIRECTORIES "${SYSMCU_CORE}/Inc")
source_group("sysmcu" FILES "${SYSMCU_CORE}/Src/coupling_relays.c")

################################################################################

add_executable(${PROJECT_NAME} ${src_files} ${header_eez})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    TVG_STATIC
)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(${PROJECT_NAME} Threads::Threads)

target_link_libraries(${PROJECT_NAME} ${SDL2_LIBRARIES})

# FreeType and HarfBuzz of the vector fonts (EEZ_OPTION_GUI_VECTOR_FONTS)
add_subdirectory(../eez-framework/third_party ${CMAKE_BINARY_DIR}/eez-third-party)
target_link_libraries(${PROJECT_NAME} eez-harfbuzz eez-freetype)

# the Python script language plugin, next to bb3-plus in the build folder
add_subdirectory(../script-plugins/python ${CMAKE_BINARY_DIR}/script-python-build)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)

# the folder of the script language plugins (src/bb3/scripting/plugins.cpp)
install(TARGETS script-python LIBRARY DESTINATION lib/bb3-plus/scripting)
install(DIRECTORY ../script-plugins/python/lib/ DESTINATION lib/bb3-plus/scripting/script-python
    PATTERN __pycache__ EXCLUDE)
