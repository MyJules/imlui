-- Docked windows in the terminal, with the keys an app would bind (tests/terminal/skin_test.cpp).

local dock = DockSpace {
    layout = {
        split = "left", ratio = 0.25, "files",
        { split = "right", ratio = 0.3, "side", { split = "down", ratio = 0.3, "bottom", "main" } },
    },
}

for side, key in pairs { left = "LeftArrow", right = "RightArrow", up = "UpArrow", down = "DownArrow" } do
    shortcut("Alt+" .. key, function() dock:focusArea(side) end)
    shortcut("Alt+Shift+" .. key, function() dock:moveWindow(side) end)
    shortcut("Alt+Ctrl+" .. key, function() dock:resizeArea(side) end)
end
shortcut("F6", function() dock:selectTab("next") end)

return ApplicationWindow {
    title = "Dock", docking = true, padding = 0, scrollable = false,
    dock,
    Window { title = "Files", dock = "files", Button { "Open" } },
    Window { title = "Main", dock = "main", Text { "first" }, Button { "Go" } },
    Window { title = "Other", dock = "main", Text { "second" }, Button { "Run" } },
    Window { title = "Log", dock = "bottom", Text { "started" } },
    Window { title = "Info", dock = "side", Checkbox { text = "Bold" } },
}
