# The video feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the Video
# element, the player under it, what shows moving pictures), its files (resources.lua: its Lua part and editor
# definitions) and linked.cpp, linked by a program that names `video` in its FEATURES. DEPENDS audio: a video's sound
# goes through its mixer, and the controls are its transport, which audio's own tests draw under every skin.
imlui_feature(video DEPENDS audio
              DESCRIPTION "the Video element: files, the app's resources and URLs, with the system's decoders (Windows)"
              NAMES Video)

# imlui.features.video.platform's implementation for the platform (platform.cppm), with the modules.
target_sources(imlui_feature_video_core PRIVATE platform/other.cpp)
