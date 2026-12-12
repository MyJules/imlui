# The audio feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here), its files
# (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program that names `audio` in its
# FEATURES. miniaudio (external/CMakeLists.txt: the output devices and the decoders) is reached from here only; SDL
# for its events (an app going to the background on Android).
imlui_feature(audio NAMES playSound preloadSound onAudioDevicesChanged audio LINKS ext::miniaudio ext::sdl3)
