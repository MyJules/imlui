-- UI tests of the sample app that fail on purpose, at test:/ (module imlui.embedded.ui_app_failing), run by
-- failing_run.cmake through imlui_ui_app_failing: each failure the runner must report, next to a test that passes.
return {
    { prefix = "test", include = "*.lua" },
}
