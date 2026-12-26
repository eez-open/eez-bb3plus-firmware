cmake_minimum_required(VERSION 3.22)

# The BB3+ simulator for the web browser, built with Emscripten (see README.md):
#
#   emcmake cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build -j
#
# The result is the folder build/web: index.html, bb3-plus.js, bb3-plus.wasm
# and the modules (module-*.wasm, module-*.mesh, modules.json).

set (PROJECT_NAME bb3-plus)

project(${PROJECT_NAME})

include(${CMAKE_CURRENT_SOURCE_DIR}/../version.cmake)

if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "This is the Emscripten build, configure it with emcmake (see README.md)")
endif()

set (CMAKE_CXX_STANDARD 17)

set(WEB_DIR "${CMAKE_BINARY_DIR}/web")

# the modules are built without the flags of BB3+ (see modules.cmake)
set(MODULE_C_FLAGS "${CMAKE_C_FLAGS}")

include(modules.cmake)

# Threads are real threads (web workers), as in the other simulator builds.
# FreeType uses setjmp.
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -pthread -sSUPPORT_LONGJMP=wasm -O2")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pthread -sSUPPORT_LONGJMP=wasm -fwasm-exceptions -Wno-nested-anon-types -Wno-dollar-in-identifier-extension -O2")

################################################################################
# Sources: BB3+ (src/bb3), the EEZ Framework and the files of this folder
file(GLOB_RECURSE src_files
    ../bb3/*.cpp
    ../bb3/*.c
    ../eez-framework/src/eez/*.cpp
    ../eez-framework/src/eez/*.c
)

# here the modules are not libraries loaded with dlopen, see module-bridge-wasm.cpp
list(FILTER src_files EXCLUDE REGEX "/bb3/module/module-bridge-local\\.cpp$")

list(APPEND src_files
    module-bridge-wasm.cpp
    web-page.cpp
)

# shared with SYSMCU: the coupling relay rules and the AC power sequence of the
# simulated board
set(SYSMCU_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-sysmcu-firmware/src")
set(src_sysmcu "${SYSMCU_SRC}/coupling_relays.c" "${SYSMCU_SRC}/ac_power.c")
list(APPEND src_files ${src_sysmcu})
set_source_files_properties(${src_sysmcu} PROPERTIES INCLUDE_DIRECTORIES "${SYSMCU_SRC}")

# shared with the modules: the function generator waveforms
list(APPEND src_files "${CMAKE_CURRENT_SOURCE_DIR}/../../modules/interface/bb3-waveform.c")

# SQLite of the field history
include(../bb3/libs/sqlite/sqlite.cmake)

add_executable(${PROJECT_NAME} ${src_files})

set_target_properties(${PROJECT_NAME} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${WEB_DIR}")

target_compile_definitions(${PROJECT_NAME} PRIVATE
    EEZ_PLATFORM_SIMULATOR
    EEZ_USE_SDL
    HAVE_STRTOLL
    FIRMWARE_VERSION_MAJOR=${BB3_VERSION_MAJOR}
    FIRMWARE_VERSION_MINOR=${BB3_VERSION_MINOR}
    SCPI_USER_CONFIG=1
    TVG_STATIC
)

target_include_directories(${PROJECT_NAME} PRIVATE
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

# FreeType and HarfBuzz of the vector fonts (EEZ_OPTION_GUI_VECTOR_FONTS)
add_subdirectory(../eez-framework/third_party ${CMAKE_BINARY_DIR}/eez-third-party)
target_link_libraries(${PROJECT_NAME} eez-harfbuzz eez-freetype)

target_link_options(${PROJECT_NAME} PRIVATE
    # main() runs in its own thread, so the main thread of the page never waits
    -sPROXY_TO_PTHREAD=1
    -sENVIRONMENT=web,worker,node
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=268435456
    -sMAXIMUM_MEMORY=2147483648
    -Wno-pthreads-mem-growth
    -sSTACK_SIZE=1048576
    -sDEFAULT_PTHREAD_STACK_SIZE=2097152
    -sFORCE_FILESYSTEM=1
    -lidbfs.js
    -lnodefs.js
    -sEXIT_RUNTIME=1
    "-sEXPORTED_RUNTIME_METHODS=FS,IDBFS,NODEFS,addRunDependency,removeRunDependency,ccall,HEAPU8,HEAP32"
    "-sEXPORTED_FUNCTIONS=_main,_malloc,_free"
    "SHELL:--js-library ${CMAKE_CURRENT_SOURCE_DIR}/module-host.js"
    "SHELL:--js-library ${CMAKE_CURRENT_SOURCE_DIR}/web-page-library.js"
    "SHELL:--pre-js ${CMAKE_CURRENT_SOURCE_DIR}/pre.js"
)

set_property(TARGET ${PROJECT_NAME} APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/module-host.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web-page-library.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/pre.js"
)

################################################################################
# The web page

set(web_files
    enclosure.mesh
    enclosure-rear.mesh
    front-panel.js
    index.html
    main.css
    main.js
)

foreach(file ${web_files})
    add_custom_command(
        OUTPUT "${WEB_DIR}/${file}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/web/${file}" "${WEB_DIR}/${file}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/web/${file}"
    )
    list(APPEND web_outputs "${WEB_DIR}/${file}")
endforeach()

# the modules in 3D (modules.cmake)
get_property(module_meshes GLOBAL PROPERTY BB3_WEB_MODULE_MESHES)

add_custom_target(web ALL DEPENDS ${web_outputs} ${module_meshes})
