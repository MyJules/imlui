# The microphone feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (the Microphone element,
# the list of microphones, what hands a microphone's sound to a recorder), its files (resources.lua: its Lua part and
# editor definitions) and linked.cpp, linked by a program that names `microphone` in its FEATURES. DEPENDS audio: what a
# microphone gives becomes the mixer's format by its converter.
imlui_feature(microphone DEPENDS audio
              DESCRIPTION "the Microphone element (a microphone that is on, and how loud it is) and the list of microphones"
              NAMES Microphone microphones onMicrophonesChanged)

# The system's microphones (backends/gui.cppm), only in a program with a window: a terminal has none, and a test harness
# neither. miniaudio's, as what the audio feature plays, and SDL for the Java VM on Android; in a browser its own
# (web/microphone.lib.js).
if(EMSCRIPTEN)
    imlui_feature_backend(microphone gui MODULES backends/gui/platform.cppm)
    target_sources(imlui_feature_microphone_backend_gui PRIVATE backends/gui/web.cpp)
    set(library ${CMAKE_CURRENT_SOURCE_DIR}/web/microphone.lib.js)
    target_link_options(imlui_feature_microphone_backend_gui INTERFACE "SHELL:--js-library \"${library}\"")
    set_property(TARGET imlui_feature_microphone_backend_gui APPEND PROPERTY INTERFACE_LINK_DEPENDS ${library})
else()
    imlui_feature_backend(microphone gui MODULES backends/gui/platform.cppm LINKS ext::miniaudio ext::sdl3)
    target_sources(imlui_feature_microphone_backend_gui PRIVATE backends/gui/miniaudio.cpp)
endif()
