-- The terminal demo: an ordinary imlui app.
theme { design = "terminal" }

local s = state { name = "", agree = true, live = false, size = 2, volume = 40, tab = 1, dialog = false, count = 0 }

return ApplicationWindow {
    title = "imlui in a terminal",
    Column {
        padding = 16, spacing = 16,
        Text { text = "imlui in a terminal", style = "titleLarge" },
        TextField { id = "name", label = "Your name", text = bind(s, "name"), width = 320 },
        Checkbox { id = "agree", text = "Agree", checked = bind(s, "agree") },
        Row {
            spacing = 16,
            Button { id = "greet", text = "Greet", onClicked = function() s.count = s.count + 1 end },
            Text { text = function() return ("Hello, %s! (%d)"):format(s.name == "" and "you" or s.name, s.count) end },
        },
    },
}
