# Unit tests of BB3+ code that runs without the simulator (C and C++).
# node tests/run.mjs unit configures, builds and runs them.

cmake_minimum_required(VERSION 3.16)

project(bb3plus_unit_tests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/../../src")
# the SYSMCU firmware: the coupling relay rules, the AC power sequence, the
# buzzer patterns and the supervisor
set(SYSMCU "${CMAKE_CURRENT_SOURCE_DIR}/../../eez-bb3plus-sysmcu-firmware/src")
# the module interface: the readings a module keeps for the sample streams,
# and the module runtime
set(INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../../modules/interface")

add_executable(unit-tests
    test_main.cpp
    coupling_relays_test.cpp
    ${SYSMCU}/coupling_relays.c
    ac_power_test.cpp
    ${SYSMCU}/ac_power.c
    buzzer_test.cpp
    ${SYSMCU}/buzzer.c
    supervisor_test.cpp
    ${SYSMCU}/supervisor.c
    uart_bitbang_test.cpp
    ${SRC}/cm5/uart_bitbang.cpp
    readings_test.cpp
    ${INTERFACE}/bb3-readings.c
    module_runtime_test.cpp
    module_streams_test.cpp
    ${INTERFACE}/bb3-module.c
)

target_include_directories(unit-tests PRIVATE "${SYSMCU}")

if(MSVC)
    target_compile_options(unit-tests PRIVATE /W4)
    target_compile_definitions(unit-tests PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(unit-tests PRIVATE -Wall -Wextra)
endif()

# BB3+ code that needs the headers of BB3+ and eez-framework, with the settings
# of the simulator
add_library(bb3 OBJECT
    field_streams_test.cpp
    firmware_mcu_test.cpp
    ${SRC}/bb3/system_update/firmware_mcu.cpp
    ${SRC}/bb3/module/module-field-stream.cpp
    history_test.cpp
    history_detail_test.cpp
    history_recordings_test.cpp
    history_row_maker_test.cpp
    chart_axes_test.cpp
    ${SRC}/bb3/history/chart_axes.cpp
    saved_view_test.cpp
    ${SRC}/bb3/history/saved_view.cpp
    followed_end_test.cpp
    ${SRC}/bb3/history/followed_end.cpp
    touch_tracker_test.cpp
    ${SRC}/bb3/platform/touch_tracker.cpp
    set_value_changes_test.cpp
    ${SRC}/bb3/history/set_value_changes.cpp
    ${SRC}/bb3/history/size_estimate.cpp
    analysis_axes_test.cpp
    ${SRC}/bb3/analysis/analysis_axes.cpp
    analysis_test.cpp
    ${SRC}/bb3/analysis/measurements.cpp
    ${SRC}/bb3/analysis/spectrum.cpp
    ${SRC}/bb3/analysis/spectrum_average.cpp
    ${SRC}/bb3/analysis/spectrum_limits.cpp
    ${SRC}/bb3/analysis/analysis.cpp
    live_average_test.cpp
    ${SRC}/bb3/analysis/live_average.cpp
    live_samples_test.cpp
    ${SRC}/bb3/analysis/live_samples.cpp
    ${SRC}/bb3/analysis/matched_samples.cpp
    recording_test.cpp
    ${SRC}/bb3/dlog/dlog_file.cpp
    dlog_edits_test.cpp
    ${SRC}/bb3/dlog/dlog_edits.cpp
    dlog_view_test.cpp
    ${SRC}/bb3/history/dlog_view.cpp
    ${SRC}/bb3/storage/file.cpp
    ${SRC}/bb3/dlog/dlog_rows.cpp
    ${SRC}/bb3/dlog/recording_data.cpp
    ${SRC}/eez-framework/src/eez/core/unit.cpp
    ${SRC}/bb3/history/detail_file.cpp
    ${SRC}/bb3/history/detail_parts.cpp
    ${SRC}/bb3/history/detail_recorder.cpp
    ${SRC}/bb3/history/detail_writer.cpp
    ${SRC}/bb3/history/recording_sampler.cpp
    ${SRC}/bb3/history/row_maker.cpp
    ${SRC}/bb3/history/samples.cpp
    ${SRC}/bb3/history/sample_times.cpp
    ${SRC}/bb3/history/retention.cpp
    ${SRC}/bb3/history/rule.cpp
    ${SRC}/bb3/history/chunk_file.cpp
    ${SRC}/bb3/history/field_recorder.cpp
    ${SRC}/bb3/history/multiplier.cpp
    ${SRC}/bb3/history/rows.cpp
    ${SRC}/bb3/history/segments.cpp
    ${SRC}/bb3/history/database.cpp
    ${SRC}/bb3/libs/sqlite/sqlite3.c
    load_test.cpp
    ${SRC}/bb3/platform/simulator/load.cpp
)
include(${SRC}/bb3/libs/sqlite/sqlite.cmake)
target_include_directories(bb3 PRIVATE
    ${SRC}
    ${SRC}/bb3/conf
    ${SRC}/bb3/scpi
    ${SRC}/eez-framework/src
    ${SRC}/eez-framework/src/eez/libs/libscpi/inc
    ${INTERFACE}
)
target_compile_definitions(bb3 PRIVATE EEZ_PLATFORM_SIMULATOR SCPI_USER_CONFIG=1 HAVE_STRTOLL)
if(WIN32)
    target_compile_definitions(bb3 PRIVATE EEZ_PLATFORM_SIMULATOR_WIN32 NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_definitions(bb3 PRIVATE EEZ_PLATFORM_SIMULATOR_UNIX)
endif()
target_link_libraries(unit-tests PRIVATE bb3)
