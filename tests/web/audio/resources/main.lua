-- The app run.mjs drives: `show(element, ...)` puts elements into the window, `microphone(props)` makes a Microphone
-- that notes its status words and errors. All globals, for the code run.mjs sends; `test` and `recorder` are main.cpp's
-- objects.
---@diagnostic disable: lowercase-global, undefined-field, duplicate-set-field
local shown = state { page = 0, visible = true }
local elements = {}
changes = 0 -- of the list of microphones
m = nil     -- the Microphone run.mjs shows
onMicrophonesChanged(function() changes = changes + 1 end)

function show(...)
    elements = { ... }
    shown.page = shown.page + 1
end

function setVisible(on) shown.visible = on end

function microphone(props)
    words, errors = {}, {}
    local mine, wrong = words, errors
    props.onStatusChanged = function(_, status) mine[#mine + 1] = status end
    props.onError = function(_, message) wrong[#wrong + 1] = message end
    return Microphone(props)
end

--- The microphones as text: "id|name", the default one with "|default", a line each.
function list()
    local lines = {}
    for i, m in ipairs(microphones()) do lines[i] = m.id .. "|" .. m.name .. (m.default and "|default" or "") end
    return table.concat(lines, "\n")
end

test.onRun = function(code)
    local run, problem = load(code, "=test", "t", _ENV)
    if not run then return test:answer("error: " .. problem) end
    local ok, result = pcall(run)
    test:answer((ok and "" or "error: ") .. tostring(result))
end

return ApplicationWindow {
    title = "Microphone test", width = 800, height = 600,
    Column {
        visible = function() return shown.visible end,
        Repeater {
            model = function()
                local places = {}
                for i = 1, #elements do places[i] = shown.page * 10 + i end
                return shown.page and places
            end,
            delegate = function(place) return elements[place % 10] end,
        },
        ProgressBar { value = function() return m and m.level or 0 end },
    },
}
