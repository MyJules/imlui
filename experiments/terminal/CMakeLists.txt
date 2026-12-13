# imlui in a terminal, a proof of concept (README.md). Only with IMLUI_TERMINAL_POC.
imlui_skin(terminal DIR skin ICONS material BASE material)

add_library(imlui_terminal STATIC)
target_sources(imlui_terminal PUBLIC FILE_SET CXX_MODULES FILES
               cells.cppm cell_font.cppm cell_renderer.cppm screen.cppm input.cppm host.cppm dump.cppm)
target_link_libraries(imlui_terminal PUBLIC imlui_testing)
imlui_set_warnings(imlui_terminal)

add_executable(imlui_terminal_demo main.cpp)
target_link_libraries(imlui_terminal_demo PRIVATE imlui_terminal)
imlui_set_skins(imlui_terminal_demo terminal material)
imlui_set_warnings(imlui_terminal_demo)
target_compile_definitions(imlui_terminal_demo PRIVATE IMLUI_TERMINAL_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app")

# cell_font is an ImFontLoader, which is in ImGui's internal header.
target_link_libraries(imlui_terminal PRIVATE ext::imgui)

# The cell fonts and the cell renderer (tests/cells_test.cpp).
if(IMLUI_BUILD_TESTS)
    add_executable(imlui_terminal_cells_tests tests/cells_test.cpp)
    target_link_libraries(imlui_terminal_cells_tests PRIVATE imlui_terminal ext::gtest_main)
    imlui_set_skins(imlui_terminal_cells_tests material)
    imlui_set_warnings(imlui_terminal_cells_tests)
    gtest_discover_tests(imlui_terminal_cells_tests DISCOVERY_MODE PRE_TEST)
# ---- the terminal's input and output: screen.cppm and input.cppm (tests/io_test.cpp)
if(IMLUI_BUILD_TESTS)
    add_executable(imlui_terminal_io_tests tests/io_test.cpp)
    target_link_libraries(imlui_terminal_io_tests PRIVATE imlui_terminal ext::imgui ext::gtest_main)
    imlui_set_skins(imlui_terminal_io_tests material)
    imlui_set_warnings(imlui_terminal_io_tests)
    if(WIN32) # a Screen for real: a program of its own, which the tests run in a pseudo console
        add_library(imlui_terminal_test_console STATIC)
        target_sources(imlui_terminal_test_console PUBLIC FILE_SET CXX_MODULES FILES tests/pseudo_console.cppm)
        target_compile_features(imlui_terminal_test_console PUBLIC cxx_std_23)
        set_target_properties(imlui_terminal_test_console PROPERTIES CXX_MODULE_STD ON)
        imlui_set_warnings(imlui_terminal_test_console)
        imlui_set_hardening(imlui_terminal_test_console)
        add_executable(imlui_terminal_screen_child tests/screen_child.cpp)
        target_link_libraries(imlui_terminal_screen_child PRIVATE imlui_terminal imlui_terminal_test_console)
        imlui_set_skins(imlui_terminal_screen_child none)
        imlui_set_warnings(imlui_terminal_screen_child)
        target_link_libraries(imlui_terminal_io_tests PRIVATE imlui_terminal_test_console)
        add_dependencies(imlui_terminal_io_tests imlui_terminal_screen_child imlui_terminal_demo)
        target_compile_definitions(imlui_terminal_io_tests
            PRIVATE IMLUI_TERMINAL_SCREEN_CHILD="$<TARGET_FILE:imlui_terminal_screen_child>"
                    IMLUI_TERMINAL_DEMO="$<TARGET_FILE:imlui_terminal_demo>")
    endif()
    include(GoogleTest)
    gtest_discover_tests(imlui_terminal_io_tests DISCOVERY_MODE PRE_TEST)

    # The skin, through the demo app's pages (tests/skin_test.cpp).
    add_executable(imlui_terminal_skin_tests tests/skin_test.cpp)
    target_link_libraries(imlui_terminal_skin_tests PRIVATE imlui_terminal ext::gtest_main)
    imlui_set_skins(imlui_terminal_skin_tests terminal material)
    imlui_set_warnings(imlui_terminal_skin_tests)
    target_compile_definitions(imlui_terminal_skin_tests PRIVATE
                               IMLUI_TERMINAL_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app")
    gtest_discover_tests(imlui_terminal_skin_tests DISCOVERY_MODE PRE_TEST)
endif()
