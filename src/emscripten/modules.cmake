# The modules of the web simulator. Each one is the simulator build of a module
# (the folder with the CMakeLists.txt that builds the module library
# module-<name> for the other simulators), built here as a WebAssembly module:
# module-<name>.wasm in the folder of the web simulator. modules.json there is
# the list of the modules, the web page loads their files from it:
#
#   { "file": "module-<name>.wasm", "mesh": "module-<name>.mesh" }
#
# The mesh is the module in 3D, the file front.mesh in the folder of the module
# (tools/make-front-panel.py makes it). A module without it has a plain mask.
#
# BB3_WEB_MODULES is the list of the folders. Without it, the modules of this
# repository (every modules/*/simulator with a CMakeLists.txt) except the examples
# for module developers, BB3_WEB_EXCLUDED_MODULES. To build other modules:
#
#   emcmake cmake -S . -B build "-DBB3_WEB_MODULES=<folder>;<folder>"

set(BB3_WEB_EXCLUDED_MODULES module-basic module-demo-psu module-demo-scope)

if(NOT BB3_WEB_MODULES)
    file(GLOB BB3_WEB_MODULES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/../../modules/*/simulator/CMakeLists.txt")
    list(TRANSFORM BB3_WEB_MODULES REPLACE "/CMakeLists\\.txt$" "")
    foreach(name ${BB3_WEB_EXCLUDED_MODULES})
        list(FILTER BB3_WEB_MODULES EXCLUDE REGEX "/${name}/simulator$")
    endforeach()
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

    if(EXISTS "${dir}/front.mesh")
        get_property(module_targets GLOBAL PROPERTY BB3_WEB_MODULE_TARGETS)
        list(GET module_targets -1 module_target)
        set(mesh "${WEB_DIR}/${module_target}.mesh")
        add_custom_command(
            OUTPUT "${mesh}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${dir}/front.mesh" "${mesh}"
            DEPENDS "${dir}/front.mesh"
        )
        set_property(GLOBAL APPEND PROPERTY BB3_WEB_MODULE_MESHES "${mesh}")
        set_property(GLOBAL PROPERTY BB3_WEB_MESH_OF_${module_target} "${module_target}.mesh")
    endif()
endfunction()

foreach(dir ${BB3_WEB_MODULES})
    bb3_add_web_module("${dir}")
endforeach()

# modules.json
get_property(module_targets GLOBAL PROPERTY BB3_WEB_MODULE_TARGETS)
set(json "[")
set(separator "")
foreach(module_target ${module_targets})
    string(APPEND json "${separator}\n    { \"file\": \"${module_target}.wasm\"")
    get_property(mesh GLOBAL PROPERTY BB3_WEB_MESH_OF_${module_target})
    if(mesh)
        string(APPEND json ", \"mesh\": \"${mesh}\"")
    endif()
    string(APPEND json " }")
    set(separator ",")
endforeach()
string(APPEND json "\n]\n")
file(WRITE "${WEB_DIR}/modules.json" "${json}")
