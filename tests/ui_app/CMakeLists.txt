# The UI test runner end to end (imlui_testing's imlui.testing.ui_tests): a small app (main.lua, manifest
# resources.lua) and two UI test executables built the way an app builds its own:
#
#   imlui_ui_app_tests    the app's UI tests (tests/), every one a CTest through imlui_add_ui_tests (label `uitest`)
#   imlui_ui_app_failing  tests that fail on purpose (failing/); ui_tests.failing (failing_run.cmake) checks the
#                         runner reports each failure, lists, filters and exits as documented
#
# and the watch mode (--watch) of both, in a window (labels `gl` and `uitest`, watch_run.cmake): ui_tests.watch runs
# the app's tests at full speed and expects them to pass, ui_tests.watch_failing the failing ones and expects each
# failure reported.
add_executable(imlui_ui_app_tests main.cpp)
imlui_set_warnings(imlui_ui_app_tests)
imlui_set_hardening(imlui_ui_app_tests)
imlui_add_resources(imlui_ui_app_tests resources.lua NAME ui_app)
imlui_add_resources(imlui_ui_app_tests tests/resources.lua NAME ui_app_tests)
# SNAPSHOTS: the golden images of t:snapshot, also where a build without source folders (clang-ship) runs them.
# SKINS material fluent: imlui's tests link every skin imlui ships, Material the default (the tests draw with Fluent too).
# FEATURES: the features its tests use (file_dialogs_test.lua; gallery_test.lua; sound_test.lua; a Text's `format = "markdown"`; the
# pickers main.lua shows).
imlui_add_ui_tests(imlui_ui_app_tests SNAPSHOTS tests/__snapshots__ SKINS material fluent
                   FEATURES filedialogs audio markdown calendar colorpicker gallery)
# The folder main.cpp's setUp mounts at extra:/ (a mount of the host's own, as an app's host adds one).
target_compile_definitions(imlui_ui_app_tests PRIVATE IMLUI_UI_APP_EXTRA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/extra")

add_executable(imlui_ui_app_failing failing/main.cpp)
target_link_libraries(imlui_ui_app_failing PRIVATE imlui_testing)
imlui_set_skins(imlui_ui_app_failing material fluent)
imlui_set_features(imlui_ui_app_failing calendar colorpicker)
imlui_set_warnings(imlui_ui_app_failing)
imlui_set_hardening(imlui_ui_app_failing)
imlui_tidy_depends(imlui_ui_app_tests imlui_ui_app_failing)
imlui_add_resources(imlui_ui_app_failing resources.lua NAME ui_app)
imlui_add_resources(imlui_ui_app_failing failing/resources.lua NAME ui_app_failing)
add_test(NAME ui_tests.failing
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_failing>
                 -DSNAPSHOTS=${CMAKE_CURRENT_SOURCE_DIR}/failing/__snapshots__
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/failing_run.cmake)
set_tests_properties(ui_tests.failing PROPERTIES LABELS uitest TIMEOUT 300)

# The watch mode: a window, the real clock, unattended (--no-pause: no stop at a failure, and the window doesn't take
# the focus, so the pointer of whoever works meanwhile isn't moved).
add_test(NAME ui_tests.watch
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests> "-DARGS=--watch;--slow;0;--no-pause"
                 -DEXPECT=0 "-DLINES=[==========] Running 142 UI tests.;[  PASSED  ] 142 tests." "-DNOT_LINES=FAILED"
                 "-DERR_LINES=watch mode: setUp mounted late:/ <- directory"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set(failing_lines
    "expected 42, got 0"
    "[  FAILED  ] expect_test.lua::wrong value"
    "element 'no_such_element' is not on screen"
    "the Fail button failed"
    "the test rendered more than 200 frames"
    "[  FAILED  ] broken_test.lua"
    "[       OK ] expect_test.lua::passes"
    "[  FAILED  ] expect_test.lua::breaks the app on its way out (script errors after it ended)"
    "6 elements match { type = \"Button\" }"
    "no element matches { text = \"Nope\", type = \"Button\" }"
    "[  FAILED  ] held_input_test.lua::fails with a finger and a drop held"
    "[       OK ] held_input_test.lua::starts with nothing held"
    "the onQuit callback failed"
    "[  FAILED  ] quit_test.lua::an onQuit callback raises"
    "t:quit: the app has quit in this test already (an app quits once)"
    "[  FAILED  ] 13 tests, listed below:")
add_test(NAME ui_tests.watch_failing
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_failing> "-DARGS=--watch;--slow;0;--no-pause"
                 -DEXPECT=1 "-DLINES=${failing_lines}"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
# Injected input with multi-viewports on (IMLUI_UI_APP_VIEWPORTS=1, read by main.lua), in a window too small for
# ImGui's implicit Debug window to fit in (it then has a viewport of its own, which the ImGui backend reported as the
# hovered one while the OS pointer is over no window of the app: every click missed). The watch mode drops the real
# pointer's events and doesn't take the focus, so the backend never sees the OS pointer over the window: the result
# doesn't depend on where the real pointer is.
add_test(NAME ui_tests.watch_viewports
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests>
                 "-DARGS=--watch;--slow;0;--no-pause;--size;400x300;--filter;counter_test.lua"
                 -DEXPECT=0 "-DLINES=[       OK ] counter_test.lua::counts clicks;[  PASSED  ] 2 tests."
                 "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set_tests_properties(ui_tests.watch_viewports PROPERTIES ENVIRONMENT IMLUI_UI_APP_VIEWPORTS=1)
# The window minimized while the tests run, as someone may do meanwhile (IMLUI_UI_APP_MINIMIZED=1, read by main.lua):
# the frames go on without a display to pace them, so the tests pass and fail as in a window that shows. (Without the
# app's frames the elements weren't on screen, and a test that breaks the app on its way out passed.)
add_test(NAME ui_tests.watch_minimized
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests> "-DARGS=--watch;--slow;0;--no-pause"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 142 tests." "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
add_test(NAME ui_tests.watch_failing_minimized
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_failing> "-DARGS=--watch;--slow;0;--no-pause"
                 -DEXPECT=1 "-DLINES=${failing_lines}"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set_tests_properties(ui_tests.watch_minimized ui_tests.watch_failing_minimized
                     PROPERTIES ENVIRONMENT IMLUI_UI_APP_MINIMIZED=1)
# --platform: the app loaded as another platform than the build's (macos), headless and in watch mode;
# tests/platform_test.lua reads the platform asked for from IMLUI_UI_APP_PLATFORM. watch_run.cmake checks the output.
add_test(NAME ui_tests.platform
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests>
                 "-DARGS=--platform;macos;--filter;platform_test.lua"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 2 tests." "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set_tests_properties(ui_tests.platform PROPERTIES LABELS uitest TIMEOUT 300 ENVIRONMENT IMLUI_UI_APP_PLATFORM=macos)
add_test(NAME ui_tests.watch_platform
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests>
                 "-DARGS=--watch;--slow;0;--no-pause;--platform;macos;--filter;platform_test.lua"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 2 tests." "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set_tests_properties(ui_tests.watch_platform PROPERTIES ENVIRONMENT IMLUI_UI_APP_PLATFORM=macos)
# --language: the app in a language of its own (translations/uk.lua), the same two ways; tests/language_test.lua reads
# the one asked for from IMLUI_UI_APP_LANGUAGE.
add_test(NAME ui_tests.language
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests>
                 "-DARGS=--language;uk;--filter;language_test.lua"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 1 test." "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set_tests_properties(ui_tests.language PROPERTIES LABELS uitest TIMEOUT 300 ENVIRONMENT IMLUI_UI_APP_LANGUAGE=uk)
add_test(NAME ui_tests.watch_language
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests>
                 "-DARGS=--watch;--slow;0;--no-pause;--language;uk;--filter;language_test.lua"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 1 test." "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set_tests_properties(ui_tests.watch_language PROPERTIES ENVIRONMENT IMLUI_UI_APP_LANGUAGE=uk)
# The check of an app's translations (imlui_rc --translations): the app's file lacks nothing its script shows.
add_test(NAME ui_tests.translations
         COMMAND imlui::imlui_rc --translations ${CMAKE_CURRENT_SOURCE_DIR}/resources.lua)
set_tests_properties(ui_tests.translations PROPERTIES LABELS uitest)
# A long t:wait in watch mode skips the clock ahead instead of sleeping (--max-wait; 0: every wait skips at once):
# tests/long_wait_test.lua waits 16 minutes of the app's clock, which took 16 minutes to watch. The TIMEOUT keeps it
# to seconds.
add_test(NAME ui_tests.watch_long_wait
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests>
                 "-DARGS=--watch;--slow;0;--no-pause;--max-wait;0;--filter;long_wait_test.lua"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 2 tests." "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
# t:quit in the window: the Engine's own end of the app, for each test's, and not once more for the last test's when the
# loop ends.
add_test(NAME ui_tests.watch_quit
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_tests>
                 "-DARGS=--watch;--slow;0;--no-pause;--filter;quit_test.lua"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 5 tests." "-DNOT_LINES=FAILED"
                 "-DERR_LINES=onQuit: run 1" "-DNOT_ERR_LINES=onQuit: run 2"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/watch_run.cmake)
set_tests_properties(ui_tests.watch ui_tests.watch_failing ui_tests.watch_quit ui_tests.watch_viewports ui_tests.watch_platform
                     ui_tests.watch_language ui_tests.watch_minimized ui_tests.watch_failing_minimized
                     PROPERTIES LABELS "gl;uitest" TIMEOUT 300 RUN_SERIAL ON)
set_tests_properties(ui_tests.watch_long_wait PROPERTIES LABELS "gl;uitest" TIMEOUT 60 RUN_SERIAL ON)
