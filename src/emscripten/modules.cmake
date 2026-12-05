# The modules of the web simulator. Each one is the simulator build of a module
# (the folder with the CMakeLists.txt that builds the module library
# module-<name> for the other simulators), built here as a WebAssembly module:
# module-<name>.wasm in the folder of the web simulator. modules.json there is
# the list of the module files, the web page loads them from it.
#
# BB3_WEB_MODULES is the list of the folders. Without it, the modules of this
# repository. To build other modules:
#
#   emcmake cmake -S . -B build "-DBB3_WEB_MODULES=<folder>;<folder>"

if(NOT BB3_WEB_MODULES)
    set(BB3_WEB_MODULES
        "${CMAKE_CURRENT_LIST_DIR}/../../modules/module-dcp405plus/simulator"
        "${CMAKE_CURRENT_LIST_DIR}/../../modules/module-mio168plus/simulator"
        "${CMAKE_CURRENT_LIST_DIR}/../../modules/module-demo-psu/simulator"
        "${CMAKE_CURRENT_LIST_DIR}/../../modules/module-demo-scope/simulator")
endif()

# The CMakeLists.txt of a module makes a shared library (add_library(module-<name>
# SHARED ...)). While a module is added it makes a WebAssembly module instead:
# without main and without the Emscripten JavaScript (BB3+ makes its instances,
# see module-bridge-wasm.cpp), which exports bb3_get_module_library
# (BB3_DLLEXPORT), malloc and the function table (the functions of
# bb3_module_library_t are called through it).
function(add_library name)
    if(BB3_WEB_MODULE_IS_ADDED AND "${ARGV1}" STREQUAL "SHARED")
        set(sources ${ARGN})
        list(REMOVE_AT sources 0)
        add_executable(${name} ${sources})

        set_target_properties(${name} PROPERTIES
            SUFFIX ".wasm"
            RUNTIME_OUTPUT_DIRECTORY "${WEB_DIR}"
        )

        target_link_options(${name} PRIVATE
            --no-entry
            -sSTANDALONE_WASM=1
            -sALLOW_MEMORY_GROWTH=1
            "-sEXPORTED_FUNCTIONS=_bb3_get_module_library,_malloc,_free"
            -Wl,--export-table
        )

        set_property(GLOBAL APPEND PROPERTY BB3_WEB_MODULE_TARGETS ${name})
    else()
        _add_library(${name} ${ARGN})
    endif()
endfunction()

function(bb3_add_web_module dir)
    get_filename_component(dir "${dir}" ABSOLUTE)
    if(NOT EXISTS "${dir}/CMakeLists.txt")
        message(FATAL_ERROR "No module in ${dir}, a folder of BB3_WEB_MODULES. If it is "
            "an old value in CMakeCache.txt, configure again with -UBB3_WEB_MODULES or "
            "delete the build folder.")
    endif()

    set(BB3_WEB_MODULE_IS_ADDED TRUE)

    # A module has its own memory and no threads
    set(CMAKE_C_FLAGS "${MODULE_C_FLAGS}")

    # Not UNIX for the CMakeLists.txt of the module: the settings of its
    # library for Linux (the .so suffix, the copy to the folder of the Linux
    # simulator) are not for this build.
    set(UNIX FALSE)

    string(MD5 hash "${dir}")
    add_subdirectory("${dir}" "${CMAKE_BINARY_DIR}/modules/${hash}")
    message(STATUS "Module: ${dir}")
endfunction()

foreach(dir ${BB3_WEB_MODULES})
    bb3_add_web_module("${dir}")
endforeach()

# modules.json
get_property(module_targets GLOBAL PROPERTY BB3_WEB_MODULE_TARGETS)
set(json "[")
set(separator "")
foreach(module_target ${module_targets})
    string(APPEND json "${separator}\n    \"${module_target}.wasm\"")
    set(separator ",")
endforeach()
string(APPEND json "\n]\n")
file(WRITE "${WEB_DIR}/modules.json" "${json}")
