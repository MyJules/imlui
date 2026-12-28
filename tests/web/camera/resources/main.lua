-- The app run.mjs drives: `show(element, ...)` puts elements at the window's top left corner, `camera(props)` makes a
-- Camera that notes its status words and errors. All globals, for the code run.mjs sends; `test` is main.cpp's object.
---@diagnostic disable: lowercase-global, undefined-field, duplicate-set-field
theme { seed = "#006A6A", dark = false }

local shown = state { page = 0, visible = true }
local elements = {}
changes = 0 -- of the list of cameras
onCamerasChanged(function() changes = changes + 1 end)

function show(...)
    elements = { ... }
    shown.page = shown.page + 1
end

function setVisible(on) shown.visible = on end

function camera(props)
    words, errors = {}, {}
    local mine, wrong = words, errors
    props.onStatusChanged = function(_, status) mine[#mine + 1] = status end
    props.onError = function(_, message) wrong[#wrong + 1] = message end
    return Camera(props)
end

--- The cameras as text: "id|name|facing|how many formats", a line each.
function list()
    local lines = {}
    for i, c in ipairs(cameras()) do lines[i] = table.concat({ c.id, c.name, c.facing, #c.formats }, "|") end
    return table.concat(lines, "\n")
end

test.onRun = function(code)
    local run, problem = load(code, "=test", "t", _ENV)
    if not run then return test:answer("error: " .. problem) end
    local ok, result = pcall(run)
    test:answer((ok and "" or "error: ") .. tostring(result))
end

return ApplicationWindow {
    title = "Camera test", width = 800, height = 600, padding = 0,
    Column {
        spacing = 0,
        visible = function() return shown.visible end,
        Repeater {
            model = function()
                local places = {}
                for i = 1, #elements do places[i] = shown.page * 10 + i end
                return shown.page and places
            end,
            delegate = function(place) return elements[place % 10] end,
        },
    },
}
