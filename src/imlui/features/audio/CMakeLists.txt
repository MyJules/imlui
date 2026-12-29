# The audio feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here), its files
# (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program that names `audio` in its
# FEATURES. miniaudio (external/CMakeLists.txt: the output devices and the decoders) is reached from here only; SDL
# for its events (an app going to the background on Android). CONTROLS: AudioPlayer's transport is drawn from the
# skin's controls, so its tests run the skin test kit too.
imlui_feature(audio CONTROLS
              DESCRIPTION "playSound and the AudioPlayer element: WAV, Ogg, MP3 and FLAC, the output devices"
              NAMES playSound preloadSound onAudioDevicesChanged audio AudioPlayer
              LINKS ext::miniaudio ext::sdl3)
# The formats a program decodes (imlui_add_app's AUDIO_FORMATS): its linkedFormats() has only theirs, so the linker
# keeps only their decoders.
imlui_feature_option(audio formats TYPE FormatDecoder
                     CHOICES "wav=wavDecoder()" "ogg=vorbisDecoder()" "mp3=mp3Decoder()" "flac=flacDecoder()")
# The way from a captured sound to its recorder in a browser.
if(EMSCRIPTEN)
    set(library ${CMAKE_CURRENT_SOURCE_DIR}/web/streams.lib.js)
    target_link_options(imlui_feature_audio_core INTERFACE "SHELL:--js-library \"${library}\"")
    set_property(TARGET imlui_feature_audio_core APPEND PROPERTY INTERFACE_LINK_DEPENDS ${library})
endif()
