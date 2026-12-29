-- The app run.mjs drives: `show(element)` puts an element at the window's top left corner, `record(name, options)` records
-- it: `r` is what comes of it, or `failed` why nothing did. All globals, for the code run.mjs sends; `test` is main.cpp's
-- object.
---@diagnostic disable: lowercase-global, undefined-field, duplicate-set-field
theme { seed = "#006A6A", dark = false }

local shown = state { page = 0, visible = true }
local element

function show(it)
    element = it
    shown.page = shown.page + 1
end

function setVisible(on) shown.visible = on end

function record(name, options)
    r, failed = nil, nil
    future = c:record(name, options)
    future:next(function(video) r = video end, function(problem) failed = tostring(problem) end)
end

test.onRun = function(code)
    local run, problem = load(code, "=test", "t", _ENV)
    if not run then return test:answer("error: " .. problem) end
    local ok, result = pcall(run)
    test:answer((ok and "" or "error: ") .. tostring(result))
end

return ApplicationWindow {
    title = "Recording test", width = 800, height = 600, padding = 0,
    Column {
        spacing = 0,
        visible = function() return shown.visible end,
        Repeater {
            model = function() return shown.page > 0 and { shown.page } or {} end,
            delegate = function() return element end,
        },
    },
}
