# The recording feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (the Camera that records,
# the recorder and the platform's encoder), linked by a program that names `recording` in its FEATURES. DEPENDS camera,
# whose element it extends and whose pictures it takes; audio: a recording's sound comes through what it has for that
# (imlui.features.audio.capture), from the microphone feature when the program links that too, which this one doesn't
# need; video: the pictures' formats, and on Windows Media Foundation as its decoder loads it. No files and no Lua names
# of its own: `camera:record()` in a program without it is an error of the camera's Lua part, which names it.
imlui_feature(recording DEPENDS audio video camera
              DESCRIPTION "camera:record(): a Camera's picture, with a microphone's sound, to an MP4 file (Windows, Linux with FFmpeg, Android, a browser)")

# What writes the file (platform_encoder.cppm). Media Foundation's DLLs are loaded, as the video feature's decoder does
# it: linked are its GUIDs and COM. (A feature without files is one target, without a `_core`.)
if(WIN32)
    target_sources(imlui_feature_recording PRIVATE platform/windows_encoder.cpp)
    target_link_libraries(imlui_feature_recording PRIVATE mfuuid ole32)
elseif(ANDROID) # its codecs and its muxer, which every device has
    target_sources(imlui_feature_recording PRIVATE platform/android_encoder.cpp)
    target_link_libraries(imlui_feature_recording PRIVATE mediandk)
elseif(LINUX) # the system's FFmpeg, through the video feature's loader: nothing is linked
    target_sources(imlui_feature_recording PRIVATE platform/linux_encoder.cpp)
else()
    target_sources(imlui_feature_recording PRIVATE platform/other_encoder.cpp)
endif()

# In a browser no encoder: its MediaRecorder writes the camera's own stream (backends/gui.cppm, web/recording.lib.js).
if(EMSCRIPTEN)
    imlui_feature_backend(recording gui)
    set(library ${CMAKE_CURRENT_SOURCE_DIR}/web/recording.lib.js)
    target_link_options(imlui_feature_recording_backend_gui INTERFACE "SHELL:--js-library \"${library}\"")
    set_property(TARGET imlui_feature_recording_backend_gui APPEND PROPERTY INTERFACE_LINK_DEPENDS ${library})
endif()
