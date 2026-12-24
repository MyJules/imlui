# The terminal: its backend (src/imlui/features/tui/) and its skin (src/imlui/skin/terminal/), docs/terminal.md.
include(GoogleTest)

# ---- a small app: in the terminal alone, and with both backends (`--backend gui`, `--backend tui`)
function(imlui_terminal_demo name)
    imlui_add_app(${name} app/main.cpp ${ARGN})
    imlui_set_warnings(${name})
    imlui_set_hardening(${name})
    imlui_add_resources(${name} app/resources.lua NAME terminal_demo)
endfunction()
imlui_terminal_demo(imlui_terminal_demo BACKENDS tui SKINS terminal FEATURES filedialogs)
imlui_terminal_demo(imlui_both_demo BACKENDS gui tui SKINS material terminal FEATURES filedialogs)
imlui_terminal_demo(imlui_terminal_fluent_demo BACKENDS tui SKINS fluent) # without the terminal's own skin

# ---- the app without a terminal: the pictures and the skin's tests
add_library(imlui_terminal_harness STATIC)
target_sources(imlui_terminal_harness PUBLIC FILE_SET CXX_MODULES FILES harness/host.cppm harness/dump.cppm)
target_link_libraries(imlui_terminal_harness PUBLIC imlui_testing imlui_feature_tui)
imlui_set_warnings(imlui_terminal_harness)

add_executable(imlui_terminal_dump harness/dump_main.cpp)
target_link_libraries(imlui_terminal_dump PRIVATE imlui_terminal_harness)
imlui_set_skins(imlui_terminal_dump terminal)
imlui_set_backends(imlui_terminal_dump tui)
imlui_set_features(imlui_terminal_dump docking table calendar colorpicker filedialogs keyhints charts)
imlui_set_warnings(imlui_terminal_dump)
target_compile_definitions(imlui_terminal_dump PRIVATE IMLUI_TERMINAL_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app")

# A test program of the backend's modules: <name> <source> <skin or none> [<feature>...]
function(imlui_terminal_test name source skin)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE imlui_feature_tui imlui_testing ext::imgui ext::gtest_main)
    imlui_set_skins(${name} ${skin})
    imlui_set_backends(${name} tui)
    imlui_set_features(${name} ${ARGN})
    imlui_set_warnings(${name})
endfunction()

imlui_terminal_test(imlui_terminal_cells_tests cells_test.cpp material)
gtest_discover_tests(imlui_terminal_cells_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# The skin, through the app's pages, and the features' looks for it (data/).
imlui_terminal_test(imlui_terminal_skin_tests skin_test.cpp terminal docking table calendar colorpicker keyhints)
target_link_libraries(imlui_terminal_skin_tests PRIVATE imlui_terminal_harness)
target_compile_definitions(imlui_terminal_skin_tests PRIVATE IMLUI_TERMINAL_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app"
                                                             IMLUI_TERMINAL_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
                                                             IMLUI_TERMINAL_DOCK_DIR="${CMAKE_CURRENT_SOURCE_DIR}/dock")
gtest_discover_tests(imlui_terminal_skin_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# Charts and canvas lines in braille dots (charts/: an empty page each test fills), with Material too: a chart in cells
# under it draws with the terminal's look.
imlui_terminal_test(imlui_terminal_charts_tests charts_test.cpp "terminal;material" charts)
target_link_libraries(imlui_terminal_charts_tests PRIVATE imlui_terminal_harness)
target_compile_definitions(imlui_terminal_charts_tests
                           PRIVATE IMLUI_TERMINAL_CHARTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/charts")
gtest_discover_tests(imlui_terminal_charts_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# What the UI tests' --watch draws over the app, in cells.
imlui_terminal_test(imlui_terminal_watch_overlay_tests watch_test.cpp terminal)
target_link_libraries(imlui_terminal_watch_overlay_tests PRIVATE imlui_terminal_harness)
target_compile_definitions(imlui_terminal_watch_overlay_tests
                           PRIVATE IMLUI_TERMINAL_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app")
gtest_discover_tests(imlui_terminal_watch_overlay_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# The app's UI tests, as an app has them: the same files in both backends. SNAPSHOTS: also where a build without source
# folders (clang-ship) runs them.
add_executable(imlui_terminal_ui_tests ui/main.cpp)
imlui_set_warnings(imlui_terminal_ui_tests)
imlui_set_hardening(imlui_terminal_ui_tests)
imlui_add_resources(imlui_terminal_ui_tests app/resources.lua NAME terminal_demo)
imlui_add_resources(imlui_terminal_ui_tests ui/tests/resources.lua NAME terminal_ui_tests)
imlui_add_ui_tests(imlui_terminal_ui_tests APP imlui_both_demo BACKENDS tui gui
                   SNAPSHOTS ui/tests/__snapshots__ LUA_DEFINITIONS NONE)

# imlui's own file picker, through an app that asks for files, and its UI tests.
imlui_add_app(imlui_picker_demo picker/main.cpp BACKENDS tui SKINS terminal FEATURES filedialogs)
imlui_set_warnings(imlui_picker_demo)
imlui_set_hardening(imlui_picker_demo)
imlui_add_resources(imlui_picker_demo picker/resources.lua NAME picker_demo)
add_executable(imlui_picker_ui_tests picker/ui_tests.cpp)
imlui_set_warnings(imlui_picker_ui_tests)
imlui_set_hardening(imlui_picker_ui_tests)
imlui_add_resources(imlui_picker_ui_tests picker/resources.lua NAME picker_demo)
imlui_add_resources(imlui_picker_ui_tests picker/tests/resources.lua NAME picker_ui_tests)
imlui_add_ui_tests(imlui_picker_ui_tests APP imlui_picker_demo LUA_DEFINITIONS NONE)

# UI tests for io_test.cpp to watch (`--watch`) in a pseudo console: not CTests of their own, as some fail on purpose.
add_executable(imlui_terminal_watch_tests watch/main.cpp)
target_link_libraries(imlui_terminal_watch_tests PRIVATE imlui_testing ext::imgui)
imlui_set_skins(imlui_terminal_watch_tests terminal)
imlui_set_backends(imlui_terminal_watch_tests tui)
imlui_set_warnings(imlui_terminal_watch_tests)
imlui_set_hardening(imlui_terminal_watch_tests)
imlui_add_resources(imlui_terminal_watch_tests watch/resources.lua NAME terminal_watch)
imlui_add_resources(imlui_terminal_watch_tests watch/tests/resources.lua NAME terminal_watch_tests)

# The terminal's input and output.
imlui_terminal_test(imlui_terminal_io_tests io_test.cpp material)
if(WIN32) # a Screen for real: a program of its own, which the tests run in a pseudo console, and the demos
    add_library(imlui_terminal_test_console STATIC)
    target_sources(imlui_terminal_test_console PUBLIC FILE_SET CXX_MODULES FILES pseudo_console.cppm)
    target_compile_features(imlui_terminal_test_console PUBLIC cxx_std_23)
    set_target_properties(imlui_terminal_test_console PROPERTIES CXX_MODULE_STD ON)
    imlui_set_warnings(imlui_terminal_test_console)
    imlui_set_hardening(imlui_terminal_test_console)
    add_executable(imlui_terminal_screen_child screen_child.cpp)
    target_link_libraries(imlui_terminal_screen_child PRIVATE imlui_feature_tui imlui_terminal_test_console)
    imlui_set_skins(imlui_terminal_screen_child none)
    imlui_set_warnings(imlui_terminal_screen_child)
    target_link_libraries(imlui_terminal_io_tests PRIVATE imlui_terminal_test_console)
    target_link_libraries(imlui_terminal_watch_tests PRIVATE imlui_terminal_test_console)
    add_dependencies(imlui_terminal_io_tests imlui_terminal_screen_child imlui_terminal_demo imlui_both_demo
                     imlui_terminal_fluent_demo imlui_terminal_ui_tests imlui_terminal_watch_tests)
    target_compile_definitions(imlui_terminal_io_tests
        PRIVATE IMLUI_TERMINAL_SCREEN_CHILD="$<TARGET_FILE:imlui_terminal_screen_child>"
                IMLUI_TERMINAL_DEMO="$<TARGET_FILE:imlui_terminal_demo>" IMLUI_BOTH_DEMO="$<TARGET_FILE:imlui_both_demo>"
                IMLUI_TERMINAL_FLUENT_DEMO="$<TARGET_FILE:imlui_terminal_fluent_demo>"
                IMLUI_TERMINAL_UI_TESTS="$<TARGET_FILE:imlui_terminal_ui_tests>"
                IMLUI_TERMINAL_WATCH_TESTS="$<TARGET_FILE:imlui_terminal_watch_tests>")
endif()
# The test that times a hundred key repeats runs with no other test beside it: in a full parallel run of a debug build
# it took as long as the pile-up it looks for would (6.6 s).
gtest_discover_tests(imlui_terminal_io_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
                     TEST_FILTER "-ScreenInAConsole.AHeldKeysRepeatsDontPileUp")
gtest_discover_tests(imlui_terminal_io_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
                     TEST_FILTER "ScreenInAConsole.AHeldKeysRepeatsDontPileUp" TEST_LIST imlui_terminal_io_timed_tests
                     PROPERTIES RUN_SERIAL ON)

# The other way around too: a program for the terminal alone has none of SDL, of the GPU renderers, or of ImGui's
# backends for them, also with the file dialogs, whose system's dialogs are SDL's; the one with both backends, the check's
# control, has them.
if(CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC" OR MSVC)
    set(map_option "/MAP:")
else()
    set(map_option "-Map=")
endif()
foreach(program imlui_terminal_demo imlui_both_demo imlui_terminal_charts_tests)
    target_link_options(${program} PRIVATE "LINKER:${map_option}${CMAKE_CURRENT_BINARY_DIR}/${program}.map")
endforeach()
foreach(pattern SDL_ ImGui_ImplSDL SdlWindow showFileDialog)
    add_test(NAME terminal.link_map.${pattern}
             COMMAND ${CMAKE_COMMAND} -DABSENT=${CMAKE_CURRENT_BINARY_DIR}/imlui_terminal_demo.map
                     -DPRESENT=${CMAKE_CURRENT_BINARY_DIR}/imlui_both_demo.map -DPATTERNS=${pattern}
                     -P ${PROJECT_SOURCE_DIR}/tests/link_map_check.cmake)
endforeach()
# A program for the terminal without the charts has none of them, their terminal look included; the charts' tests here
# are the control.
add_test(NAME feature_isolation.terminal_charts
         COMMAND ${CMAKE_COMMAND} -DABSENT=${CMAKE_CURRENT_BINARY_DIR}/imlui_terminal_demo.map
                 -DPRESENT=${CMAKE_CURRENT_BINARY_DIR}/imlui_terminal_charts_tests.map
                 "-DPATTERNS=@charts@,6charts,charts::,TerminalChartLook" -P ${PROJECT_SOURCE_DIR}/tests/link_map_check.cmake)
set_tests_properties(feature_isolation.terminal_charts PROPERTIES LABELS feature)

# An app with docked windows, through its own UI tests.
add_executable(imlui_dock_ui_tests dock/ui_tests.cpp)
imlui_set_warnings(imlui_dock_ui_tests)
imlui_set_hardening(imlui_dock_ui_tests)
imlui_add_resources(imlui_dock_ui_tests dock/resources.lua NAME dock_demo)
imlui_add_resources(imlui_dock_ui_tests dock/tests/resources.lua NAME dock_ui_tests)
imlui_add_ui_tests(imlui_dock_ui_tests SKINS terminal BACKENDS tui FEATURES docking LUA_DEFINITIONS NONE)
