-- The app run.mjs drives: `show(element)` puts an element at the window's top left corner, `video(props)` makes a Video
-- that counts its events. All globals, for the code run.mjs sends; `test` is main.cpp's own object.
---@diagnostic disable: lowercase-global, undefined-field, duplicate-set-field
theme { seed = "#006A6A", dark = false }

local shown = state { page = 0, visible = true }
local element = nil
events = { ended = 0, playing = "", errors = {} }

function show(what)
    element = what
    shown.page = shown.page + 1
end

function setVisible(on) shown.visible = on end

function video(props)
    events = { ended = 0, playing = "", errors = {} }
    local mine = events
    props.onEnded = function() mine.ended = mine.ended + 1 end
    props.onError = function(_, message) mine.errors[#mine.errors + 1] = message end
    props.onPlayingChanged = function(_, on) mine.playing = mine.playing .. (on and "+" or "-") end
    return Video(props)
end

test.onRun = function(code)
    local run, problem = load(code, "=test", "t", _ENV)
    if not run then return test:answer("error: " .. problem) end
    local ok, result = pcall(run)
    test:answer((ok and "" or "error: ") .. tostring(result))
end

return ApplicationWindow {
    title = "Video test", width = 800, height = 600, padding = 0,
    Repeater {
        visible = function() return shown.visible end,
        model = function() return element and { shown.page } or {} end,
        delegate = function() return element end,
    },
}
