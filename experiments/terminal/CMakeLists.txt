# imlui in a terminal, a proof of concept (README.md). Only with IMLUI_TERMINAL_POC.
imlui_skin(terminal DIR skin ICONS material BASE material)
imlui_feature(terminal DIR backend BACKEND DESCRIPTION "the app in the terminal it is started in, drawn in characters")

if(IMLUI_BUILD_TESTS)
    add_subdirectory(tests)
endif()
