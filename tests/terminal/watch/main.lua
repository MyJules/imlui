-- What io_test.cpp waits for is `word`: five letters that are none of them in the same place in the next one, as only
-- the cells that change are sent. A global on purpose, for the tests to read.
---@diagnostic disable-next-line: lowercase-global
demo = state { word = "ready", name = "", clicks = 0 }

return ApplicationWindow {
    padding = 16, scrollable = false,
    Column {
        spacing = 16,
        Text { text = bind(demo, "word") },
        OnTop {},
        TextField { id = "name", label = "Name", width = 160, text = bind(demo, "name") },
        -- Low, where a failure's panel isn't, in the 100 x 40 cells of the test.
        Column { height = 352 },
        Button { id = "go", text = "Go", onClicked = function()
            demo.clicks = demo.clicks + 1
            if demo.word == "FAILS" then demo.word = "mouse" end
        end },
    },
}
