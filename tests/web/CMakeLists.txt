# The tests that need a real browser (docs/development.md, "Browser tests"): apps built for the web with
# IMLUI_WEB_TESTS=ON (the preset `web-tests`), each driven by a Node.js script that serves its folder and opens it in a
# headless Chrome through its DevTools protocol (browser.mjs). Skipped where there is no Chrome (the environment variable
# CHROME names one in another place). What a script tests of an app it does through the app's Lua: imlui_test_run() in
# lua_runner.cppm. No test here can reach a real camera or microphone: browser.mjs has Chrome make them up.
find_program(IMLUI_NODE node DOC "Node.js, for the web.* tests")
mark_as_advanced(IMLUI_NODE)
if(NOT IMLUI_NODE)
    message(FATAL_ERROR "imlui: IMLUI_WEB_TESTS needs Node.js 22 or later (node on PATH, or IMLUI_NODE)")
endif()

# One test's app: <name>/main.cpp with the feature of that name, or FEATURES, its Lua in <name>/resources. TARGET: another
# name, for a second app of the same files.
function(imlui_add_web_page name label)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "TARGET" "FEATURES")
    set(page imlui_web_${name}_page)
    set(target ${page})
    if(arg_TARGET)
        set(target ${arg_TARGET})
    endif()
    if(NOT arg_FEATURES)
        set(arg_FEATURES ${name})
    endif()
    imlui_add_app(${target} ${name}/main.cpp BACKENDS gui SKINS material FEATURES ${arg_FEATURES} LABEL "${label}")
    target_sources(${target} PRIVATE FILE_SET CXX_MODULES FILES lua_runner.cppm)
    imlui_add_resources(${target} ${name}/resources/resources.lua NAME ${page})
    imlui_set_warnings(${target})
    imlui_set_hardening(${target})
endfunction()

# The Video element: tests/web/video/run.mjs, with the clips of the native tests.
imlui_add_web_page(video "Video test")
add_test(NAME web.video
         COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/video/run.mjs $<TARGET_FILE_DIR:imlui_web_video_page>
                 ${PROJECT_SOURCE_DIR}/tests/features/video/data)

# The Camera element: tests/web/camera/run.mjs, with the camera Chrome makes up.
# What the page's own C++ sees of it is the camera host's example.
imlui_add_web_page(camera "Camera test")
target_sources(imlui_web_camera_page PRIVATE FILE_SET CXX_MODULES BASE_DIRS ${PROJECT_SOURCE_DIR}/tests/camera_host
                                             FILES ${PROJECT_SOURCE_DIR}/tests/camera_host/light_finder.cppm)
add_test(NAME web.camera
         COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/camera/run.mjs $<TARGET_FILE_DIR:imlui_web_camera_page>)

# The Microphone element: tests/web/microphone/run.mjs, with the microphones Chrome makes up.
imlui_add_web_page(microphone "Microphone test")
add_test(NAME web.microphone
         COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/microphone/run.mjs $<TARGET_FILE_DIR:imlui_web_microphone_page>)

# Camera:record(): tests/web/recording/run.mjs, with both, and an app without the microphone feature.
imlui_add_web_page(recording "Recording test" FEATURES recording microphone)
imlui_add_web_page(recording "Recording test" FEATURES recording TARGET imlui_web_silent_recording_page)
add_test(NAME web.recording
         COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/recording/run.mjs
                 $<TARGET_FILE_DIR:imlui_web_recording_page> $<TARGET_FILE_DIR:imlui_web_silent_recording_page>)
# saveToGallery(): tests/web/gallery/run.mjs, with a photo of the camera Chrome makes up and a recording of it.
imlui_add_web_page(gallery "Gallery test" FEATURES gallery recording)
add_test(NAME web.gallery
         COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/gallery/run.mjs $<TARGET_FILE_DIR:imlui_web_gallery_page>)
set_tests_properties(web.video web.camera web.microphone web.recording web.gallery
                     PROPERTIES LABELS web TIMEOUT 300 SKIP_RETURN_CODE 77)
