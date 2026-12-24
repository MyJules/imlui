# The video feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the Video
# element, the player under it, what shows moving pictures), its files (resources.lua: its Lua part and editor
# definitions) and linked.cpp, linked by a program that names `video` in its FEATURES. DEPENDS audio: a video's sound
# goes through its mixer, and the controls are its transport, which audio's own tests draw under every skin.
imlui_feature(video DEPENDS audio
              DESCRIPTION "the Video element: files, the app's resources and URLs, with the system's decoders (Windows, Android)"
              NAMES Video)

# What plays a video (playback.cppm), with the modules: imlui's player with the platform's decoder (platform.cppm).
if(WIN32)
    set(platform playback/player.cpp platform/windows.cpp)
elseif(ANDROID)
    set(platform playback/player.cpp platform/android.cpp)
else()
    set(platform playback/player.cpp platform/other.cpp)
endif()
target_sources(imlui_feature_video_core PRIVATE ${platform})
# Media Foundation's DLLs are loaded when a video opens (Windows N lacks them): linked are its GUIDs, and COM.
if(WIN32)
    target_link_libraries(imlui_feature_video_core PRIVATE mfuuid ole32)
endif()
# Android's extractor and codecs (in every device from API 21 on), and SDL for the Java VM a URL is read through.
if(ANDROID)
    target_link_libraries(imlui_feature_video_core PRIVATE mediandk ext::sdl3)
endif()
