# The camera feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (the Camera element, the list
# of cameras, what runs a camera that blocks), its files (resources.lua: its Lua part and editor definitions) and
# linked.cpp, linked by a program that names `camera` in its FEATURES. DEPENDS video: a camera's picture is shown and
# converted as a video's frames are; audio: a recording's sound comes through what it has for that
# (imlui.features.audio.capture), from the microphone feature when the program links that too.
imlui_feature(camera DEPENDS audio video
              DESCRIPTION "the Camera element (a live preview, photos, recordings) and the list of cameras (Windows, Linux, Android, a browser's)"
              NAMES Camera cameras onCamerasChanged)

# What writes a recording's file (platform_encoder.cppm). Media Foundation's DLLs are loaded, as the video feature's
# decoder does it: linked are its GUIDs and COM.
if(WIN32)
    target_sources(imlui_feature_camera_core PRIVATE platform/windows_encoder.cpp)
    target_link_libraries(imlui_feature_camera_core PRIVATE mfuuid ole32)
else()
    target_sources(imlui_feature_camera_core PRIVATE platform/other_encoder.cpp)
endif()

# The system's cameras (backends/gui.cppm), only in a program with a window: a terminal shows none, and a test harness
# has none. SDL's camera drivers, with what they take of SDL (external/CMakeLists.txt, ext::sdl_camera); on Android the
# NDK's cameras and image reader (in every device from API 24 on), and SDL for the Java VM; in a browser its own
# (web/camera.lib.js).
if(EMSCRIPTEN)
    set(platform backends/gui/web.cpp)
    set(links "")
elseif(TARGET imlui_ext_sdl_camera)
    set(platform backends/gui/sdl.cpp)
    set(links ext::sdl_camera)
elseif(ANDROID)
    set(platform backends/gui/android.cpp)
    set(links camera2ndk mediandk ext::sdl3)
else()
    set(platform backends/gui/other.cpp)
    set(links "")
endif()
imlui_feature_backend(camera gui MODULES backends/gui/platform.cppm LINKS ${links})
target_sources(imlui_feature_camera_backend_gui PRIVATE ${platform})
if(EMSCRIPTEN)
    set(library ${CMAKE_CURRENT_SOURCE_DIR}/web/camera.lib.js)
    target_link_options(imlui_feature_camera_backend_gui INTERFACE "SHELL:--js-library \"${library}\"")
    set_property(TARGET imlui_feature_camera_backend_gui APPEND PROPERTY INTERFACE_LINK_DEPENDS ${library})
endif()
