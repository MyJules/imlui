-- imlui._features.filedialogs: the filedialogs feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES filedialogs), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there). Its native functions are the feature's (src/imlui/features/filedialogs/lua_functions.cppm).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.filedialogs is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native

-- The system's file dialogs, over the window, and the files they name. A bad argument raises at the caller's line.
local function picker(show)
    return function(options)
        local f, err = show(options)
        if f == nil then error(err, 2) end
        return f
    end
end

-- In a terminal there is no system dialog: imlui's own picker shows the one that is up (native.shownFileDialog(); nil in
-- a window, and while a UI test answers). Its file runs when the first one shows. Each tick asks only for the number of
-- the one up (native.shownFileDialogNumber()), and fetches the dialog, a new table, only when another one is.
local openPicker
local shown        -- the picker on screen
local leaving = {} -- those closed: functions, whether it is gone
local function showPicker()
    for i = #leaving, 1, -1 do
        if leaving[i]() then table.remove(leaving, i) end
    end
    local number = native.shownFileDialogNumber()
    if shown and number ~= shown.number then
        leaving[#leaving + 1] = shown.close() -- answered, or its future was cancelled
        shown = nil
    end
    if number and not shown then
        local request = native.shownFileDialog()
        if request then
            openPicker = openPicker or dsl.runModule("imlui._features.filedialogs.picker")
            shown = openPicker(request)
        end
    end
    if shown then shown.update() end
end
if native.shownFileDialog then table.insert(dsl.tickHooks, showPicker) end
--- pickFile{ filters?, folder?, title? } -> future of the path, nil when the user cancelled. It fails when the system
--- can't show the dialog.
ui.pickFile = picker(native.pickFile)
--- pickFiles(options) -> the same for several files: future of a list of paths, or nil.
ui.pickFiles = picker(native.pickFiles)
--- pickSaveFile{ name?, filters?, folder?, title? } -> future of the path to write to, or nil.
ui.pickSaveFile = picker(native.pickSaveFile)
--- pickFolder{ folder?, title? } -> future of the folder's path, or nil.
ui.pickFolder = picker(native.pickFolder)
--- readFile(path) -> the file's bytes, or nil and a message. For the user's files (a dialog's, a dropped one).
function ui.readFile(path)
    local bytes, err, bad = native.readFile(path)
    if bad then error(err, 2) end
    return bytes, err
end
--- writeFile(path, bytes) -> true, or false and a message. Replaces the file whole.
function ui.writeFile(path, bytes)
    local ok, err, bad = native.writeFile(path, bytes)
    if bad then error(err, 2) end
    return ok or false, err
end
