# The gui feature (cmake/ImluiFeatures.cmake, imlui_feature()): the backend that shows an app in an OS window, with SDL
# and a GPU renderer (Direct3D 12, Vulkan, Metal or OpenGL). A program whose BACKENDS name only `tui`
# carries none of SDL's code nor ImGui's platform and renderer backends.
imlui_feature(gui BACKEND DESCRIPTION "the app in an OS window, drawn by the GPU"
              LINKS ext::imgui_sdl ext::sdl3)
# Direct3D 12's vertices for a picture through a shader.
imlui_add_shader(shaders/picture_vertex.slang MODULE imlui.platform.picture_vertex_code
                 NAMESPACE imlui::platform::picture_vertex_code OUTPUT picture_vertex_code.cppm
                 STAGE vertex FORMS dxil)
# The title bar's colors (dwmapi), the window's subclasses (comctl32), an auto-hiding task bar's edge (shell32), the
# task bar told of a fullscreen window (ole32, uuid).
if(WIN32)
    target_link_libraries(imlui_feature_gui PRIVATE dwmapi comctl32 shell32 ole32 uuid)
endif()
