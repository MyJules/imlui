# The UI test runner end to end (imlui_testing's imlui.testing.ui_tests): a small app (main.lua, manifest
# resources.lua) and two UI test executables built the way an app builds its own:
#
#   imlui_ui_app_tests    the app's UI tests (tests/), every one a CTest through imlui_add_ui_tests (label `uitest`)
#   imlui_ui_app_failing  tests that fail on purpose (failing/); ui_tests.failing (failing_run.cmake) checks the
#                         runner reports each failure, lists, filters and exits as documented
add_executable(imlui_ui_app_tests main.cpp)
imlui_set_warnings(imlui_ui_app_tests)
imlui_set_hardening(imlui_ui_app_tests)
imlui_add_resources(imlui_ui_app_tests resources.lua NAME ui_app)
imlui_add_resources(imlui_ui_app_tests tests/resources.lua NAME ui_app_tests)
imlui_add_ui_tests(imlui_ui_app_tests)

add_executable(imlui_ui_app_failing failing/main.cpp)
target_link_libraries(imlui_ui_app_failing PRIVATE imlui_testing)
imlui_set_warnings(imlui_ui_app_failing)
imlui_set_hardening(imlui_ui_app_failing)
imlui_add_resources(imlui_ui_app_failing resources.lua NAME ui_app)
imlui_add_resources(imlui_ui_app_failing failing/resources.lua NAME ui_app_failing)
add_test(NAME ui_tests.failing
         COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:imlui_ui_app_failing>
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/failing_run.cmake)
set_tests_properties(ui_tests.failing PROPERTIES LABELS uitest TIMEOUT 300)
