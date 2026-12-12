# The audio feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here), its files
# (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program that names `audio` in its
# FEATURES. SDL's audio (external/CMakeLists.txt) and the decoders are reached from here only.
imlui_feature(audio NAMES playSound preloadSound onAudioDevicesChanged audio LINKS ext::audio_decoders ext::sdl3)
