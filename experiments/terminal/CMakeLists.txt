# imlui in a terminal, a proof of concept (README.md). Only with IMLUI_TERMINAL_POC.
imlui_skin(terminal DIR skin ICONS material BASE material)
imlui_feature(terminal DIR backend BACKEND DESCRIPTION "the app in the terminal it is started in, drawn in characters")

# ---- the demo app: in the terminal alone, and with both backends (`--backend window`, `--backend terminal`)
function(imlui_terminal_demo name)
    imlui_add_app(${name} app/main.cpp ${ARGN})
    imlui_set_warnings(${name})
    imlui_set_hardening(${name})
    imlui_add_resources(${name} app/resources.lua NAME terminal_demo)
endfunction()
imlui_terminal_demo(imlui_terminal_demo SKINS terminal FEATURES terminal)
imlui_terminal_demo(imlui_both_demo SKINS material terminal FEATURES window terminal)

# ---- the app without a terminal: the pictures and the skin's tests
add_library(imlui_terminal_harness STATIC)
target_sources(imlui_terminal_harness PUBLIC FILE_SET CXX_MODULES FILES harness/host.cppm harness/dump.cppm)
target_link_libraries(imlui_terminal_harness PUBLIC imlui_testing imlui_feature_terminal)
imlui_set_warnings(imlui_terminal_harness)

add_executable(imlui_terminal_dump harness/dump_main.cpp)
target_link_libraries(imlui_terminal_dump PRIVATE imlui_terminal_harness)
imlui_set_skins(imlui_terminal_dump terminal)
imlui_set_features(imlui_terminal_dump terminal)
imlui_set_warnings(imlui_terminal_dump)
target_compile_definitions(imlui_terminal_dump PRIVATE IMLUI_TERMINAL_APP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app")

if(IMLUI_BUILD_TESTS)
    add_subdirectory(tests)
endif()
