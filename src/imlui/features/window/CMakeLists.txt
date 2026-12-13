# The window feature (cmake/ImluiFeatures.cmake, imlui_feature()): the backend that shows an app in an OS window, with SDL
# and a GPU renderer (Direct3D 12, Vulkan, Metal or OpenGL). Every program has it unless its FEATURES name another
# backend (`terminal`) without it: then it carries none of SDL's code nor ImGui's platform and renderer backends.
imlui_feature(window BACKEND DESCRIPTION "the app in an OS window, drawn by the GPU: what a program has unless it names another backend"
              LINKS ext::imgui_sdl ext::sdl3)
# The title bar's colors (dwmapi), the window's subclasses (comctl32), an auto-hiding task bar's edge (shell32).
if(WIN32)
    target_link_libraries(imlui_feature_window PRIVATE dwmapi comctl32 shell32)
endif()
