# The tui feature (cmake/ImluiFeatures.cmake, imlui_feature()): the backend that shows an app in the terminal it was
# started in, in characters. No third-party library but ImGui. A phone and a browser have no terminal.
if(ANDROID OR EMSCRIPTEN OR IOS)
    return()
endif()
imlui_feature(tui BACKEND SKIN terminal ENTRY imlui::terminal::linkedBackend
              DESCRIPTION "the app in the terminal it is started in, drawn in characters (with SKINS terminal)")
