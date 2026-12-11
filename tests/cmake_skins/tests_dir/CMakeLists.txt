# The UI tests of an app that a later directory makes (app_dir/): they take its skins at the end of the configure.
add_executable(app_tests ${main})
imlui_add_ui_tests(app_tests APP app LUA_DEFINITIONS NONE)
