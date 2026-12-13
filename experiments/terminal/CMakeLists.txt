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

    # The skin, through the demo app's pages (tests/skin_test.cpp).
    add_executable(imlui_terminal_skin_tests tests/skin_test.cpp)
    target_link_libraries(imlui_terminal_skin_tests PRIVATE imlui_terminal ext::gtest_main)
    imlui_set_skins(imlui_terminal_skin_tests terminal material)
    imlui_set_warnings(imlui_terminal_skin_tests)
    target_compile_definitions(imlui_terminal_skin_tests PRIVATE
                               IMLUI_TERMINAL_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app")
    gtest_discover_tests(imlui_terminal_skin_tests DISCOVERY_MODE PRE_TEST)
endif()
