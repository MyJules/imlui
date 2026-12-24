# The tests that need a real browser (docs/development.md, "Browser tests"): apps built for the web with
# IMLUI_WEB_TESTS=ON (the preset `web-tests`), each driven by a Node.js script that serves its folder and opens it in a
# headless Chrome through its DevTools protocol (browser.mjs). Skipped where there is no Chrome (the environment variable
# CHROME names one in another place). What a script tests of an app it does through the app's Lua: imlui_test_run() in
# main.cpp.
find_program(IMLUI_NODE node DOC "Node.js, for the web.* tests")
mark_as_advanced(IMLUI_NODE)
if(NOT IMLUI_NODE)
    message(FATAL_ERROR "imlui: IMLUI_WEB_TESTS needs Node.js 22 or later (node on PATH, or IMLUI_NODE)")
endif()

# The Video element: tests/web/video/run.mjs, with the clips of the native tests.
imlui_add_app(imlui_web_video_page video/main.cpp BACKENDS gui SKINS material FEATURES video LABEL "Video test")
imlui_add_resources(imlui_web_video_page video/resources/resources.lua NAME imlui_web_video_page)
imlui_set_warnings(imlui_web_video_page)
imlui_set_hardening(imlui_web_video_page)
add_test(NAME web.video
         COMMAND ${IMLUI_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/video/run.mjs $<TARGET_FILE_DIR:imlui_web_video_page>
                 ${PROJECT_SOURCE_DIR}/tests/features/video/data)
set_tests_properties(web.video PROPERTIES LABELS web TIMEOUT 180 SKIP_RETURN_CODE 77)
