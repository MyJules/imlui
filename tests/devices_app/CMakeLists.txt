# UI tests of an app with a camera and a microphone, both made up, whose recordings fail when a test says so, set up as
# docs/ui-tests.md says ("Made-up cameras and microphones", "Recordings that fail"): headless, every one a CTest (label
# `uitest`), and watched in a window (label `gl`), which brings the system's own and mustn't replace them.
add_executable(imlui_devices_app_tests main.cpp)
target_link_libraries(imlui_devices_app_tests PRIVATE imlui::testing_camera imlui::testing_microphone
                                                      imlui::testing_recording)
imlui_set_warnings(imlui_devices_app_tests)
imlui_set_hardening(imlui_devices_app_tests)
imlui_add_resources(imlui_devices_app_tests resources.lua NAME devices_app)
imlui_add_resources(imlui_devices_app_tests tests/resources.lua NAME devices_app_tests)
imlui_add_ui_tests(imlui_devices_app_tests SKINS material FEATURES camera microphone recording)
imlui_tidy_depends(imlui_devices_app_tests)
add_test(NAME ui_tests.watch_devices
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_devices_app_tests> "-DARGS=--watch;--slow;0;--no-pause"
                 -DEXPECT=0 "-DLINES=[  PASSED  ] 7 tests." "-DNOT_LINES=FAILED"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/../ui_app/watch_run.cmake)
set_tests_properties(ui_tests.watch_devices PROPERTIES LABELS "gl;uitest" TIMEOUT 300 RUN_SERIAL ON)
