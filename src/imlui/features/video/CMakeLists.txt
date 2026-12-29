# The video feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the Video
# element, the player under it, what shows moving pictures), its files (resources.lua: its Lua part and editor
# definitions) and linked.cpp, linked by a program that names `video` in its FEATURES. DEPENDS audio: a video's sound
# goes through its mixer, and the controls are its transport, which audio's own tests draw under every skin.
imlui_feature(video DEPENDS audio
              DESCRIPTION "the Video element: files, the app's resources and URLs, with the system's decoders (Windows, Android, Linux with FFmpeg, a browser's)"
              NAMES Video)

# What converts a picture's colors on the GPU.
imlui_add_shader(shaders/picture.slang MODULE imlui.features.video.picture_shader_code
                 NAMESPACE imlui::video::picture_shader_code OUTPUT picture_shader_code.cppm)

# What plays a video (playback.cppm), with the modules: imlui's player with the platform's decoder (platform.cppm), or in
# a browser the browser. There the player's modules are compiled too, but nothing imports them, so no page has them: it
# has no threads, and they would need some.
if(EMSCRIPTEN)
    set(platform playback/browser.cpp)
elseif(WIN32)
    set(platform playback/player.cpp platform/windows.cpp)
elseif(ANDROID)
    set(platform playback/player.cpp platform/android.cpp)
elseif(LINUX)
    set(platform playback/player.cpp platform/linux.cpp)
else()
    set(platform playback/player.cpp platform/other.cpp)
endif()
target_sources(imlui_feature_video_core PRIVATE ${platform})
# Media Foundation's DLLs and Direct3D 11's are loaded when a video opens (Windows N lacks the former): linked are their
# GUIDs, and COM.
if(WIN32)
    target_link_libraries(imlui_feature_video_core PRIVATE mfuuid dxguid ole32)
    target_sources(imlui_feature_video_core PUBLIC FILE_SET CXX_MODULES FILES platform/windows_media.cppm)
endif()
# Android's extractor and codecs (in every device from API 21 on), and SDL for the Java VM a URL is read through.
if(ANDROID)
    target_link_libraries(imlui_feature_video_core PRIVATE mediandk ext::sdl3)
endif()
# FFmpeg is loaded when a video opens, or the recording feature records (a system may lack it): nothing of it is linked.
if(LINUX)
    target_link_libraries(imlui_feature_video_core PRIVATE ${CMAKE_DL_LIBS})
    target_sources(imlui_feature_video_core PUBLIC FILE_SET CXX_MODULES
                   FILES platform/linux_ffmpeg.cppm platform/linux_gpu.cppm)
endif()
# The browser's side (web/*.lib.js), linked into a page whose program links the feature.
if(EMSCRIPTEN)
    foreach(library IN ITEMS video picture)
        target_link_options(imlui_feature_video_core INTERFACE
                            "SHELL:--js-library \"${CMAKE_CURRENT_SOURCE_DIR}/web/${library}.lib.js\"")
        set_property(TARGET imlui_feature_video_core APPEND PROPERTY INTERFACE_LINK_DEPENDS
                     ${CMAKE_CURRENT_SOURCE_DIR}/web/${library}.lib.js)
    endforeach()
endif()
