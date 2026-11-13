# The Python script language plugin (script-python.cpp), built with the
# simulator (src/simulator) and for the CM5 (src/cm5). Into the folder of the
# bb3-plus executable, where BB3+ loads the plugins from:
#
#   script-python.dll (.so)  the plugin
#   script-python/           runner.py and the bb3 package (lib)
#   python/                  Windows: the embeddable Python
#
# With Visual Studio the folder is the configuration subfolder.

add_library(script-python SHARED script-python.cpp helper_process.cpp json.cpp)

target_include_directories(script-python PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../bb3/scripting)

set_target_properties(script-python PROPERTIES
    PREFIX ""
    CXX_STANDARD 17
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)

if(WIN32)
    target_compile_definitions(script-python PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(script-python PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()

# the Python files are copied on every build, they change without the library
set(copy_commands
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/lib $<TARGET_FILE_DIR:script-python>/script-python
)

if(WIN32)
    # the embeddable Python of python.org (Python 3.13, as on the CM5),
    # downloaded into the build tree
    include(FetchContent)
    FetchContent_Declare(python_embed
        URL https://www.python.org/ftp/python/3.13.17/python-3.13.17-embed-amd64.zip
        URL_HASH SHA256=9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38
    )
    FetchContent_MakeAvailable(python_embed)
    list(APPEND copy_commands
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            ${python_embed_SOURCE_DIR} $<TARGET_FILE_DIR:script-python>/python
    )
endif()

add_custom_target(script-python-files ALL ${copy_commands} VERBATIM)
add_dependencies(script-python-files script-python)
