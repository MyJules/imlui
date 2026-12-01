-- The UI test runner's sample app (tests/ui_app/CMakeLists.txt): a counter, a text field and a button whose handler
-- fails, driven by the scripted UI tests in tests/ (imlui_ui_app_tests) and failing/ (imlui_ui_app_failing).
-- `counter` is a global so the tests can read it (a test sees the app's globals).
counter = state { count = 0, name = "" }

return ApplicationWindow {
    title = "UI test app", width = 640, height = 480,
    org = "imlui", app = "ui_test_app", -- ui.storage (in a temporary folder per test)
    Column {
        padding = 16, spacing = 8,
        Text { id = "label", text = function() return ("Count: %d"):format(counter.count) end },
        Button { id = "increment", text = "Increment", onClicked = function() counter.count = counter.count + 1 end },
        TextField { id = "name", label = "Name", text = bind(counter, "name") },
        Button { id = "explode", text = "Fail", onClicked = function() error("the Fail button failed") end },
    },
}
