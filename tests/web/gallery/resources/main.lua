-- The app run.mjs drives: the Camera `c` is on, and `save(...)` is saveToGallery(...): `item` is what comes of it, or
-- `failed` why nothing did. All globals, for the code run.mjs sends; `test` is main.cpp's object.
---@diagnostic disable: lowercase-global, undefined-field, duplicate-set-field
ui.app { app = "gallery_test" }
theme { seed = "#006A6A", dark = false }

c = Camera { width = 320 }

function save(...)
    item, failed = nil, nil
    saveToGallery(...):next(function(made) item = made end, function(problem) failed = tostring(problem) end)
end

test.onRun = function(code)
    local run, problem = load(code, "=test", "t", _ENV)
    if not run then return test:answer("error: " .. problem) end
    local ok, result = pcall(run)
    test:answer((ok and "" or "error: ") .. tostring(result))
end

return ApplicationWindow { title = "Gallery test", width = 800, height = 600, c }
