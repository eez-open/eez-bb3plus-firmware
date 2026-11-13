# The script language plugin of the tests (script-test.c), built with the
# simulator (src/simulator/CMakeLists.txt) into the folder of its executable.

add_library(script-test SHARED script-test.c)

target_include_directories(script-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/bb3/scripting)

# script-test.dll (.so, .dylib) next to bb3-plus, the folder BB3+ loads the
# plugins from; with Visual Studio the configuration subfolder is added
set_target_properties(script-test PROPERTIES
    PREFIX ""
    C_VISIBILITY_PRESET hidden
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)
