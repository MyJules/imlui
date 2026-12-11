-- imlui._features.notifications: the notifications feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES notifications), with `ui` and `dsl` (what the parts share: see "The parts" and "The
-- optional features" there). Its native functions are the feature's (src/imlui/features/notifications/
-- lua_functions.cppm).
--
-- Notifications: the cross-platform subset (no scheduling, no actions; a payload reaches only the run that showed it).
-- A bad argument, an undeclared `notifications` permission or an app without a name raises at the caller's line.
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.notifications is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native
local newRecord, addRecord, dropRecord, removeFrom = dsl.newRecord, dsl.addRecord, dsl.dropRecord, dsl.removeFrom
local liveFns, callReporting = dsl.liveFns, dsl.callReporting

--- notify{ title, text?, payload?, id? } -> id, or nil when it can't be shown (not permitted, blocked, none here).
function ui.notify(options)
    local id, err = native.notify(options)
    if err ~= nil then error(err, 2) end
    return id
end

--- cancelNotification(id): removes the notification `id` (notify's).
function ui.cancelNotification(id)
    local _, err = native.cancelNotification(id)
    if err ~= nil then error(err, 2) end
end

local callbacks = {} -- records (see newRecord in the elements part)
dsl.callbackLists[#dsl.callbackLists + 1] = callbacks

--- Calls fn(payload) when the user taps a notification this run showed (notify's `payload`, nil without one): on the
--- main thread, at the start of the next frame. All of them run, in the order they were added. Scoped like onFrame:
--- inside a component instance or delegate, dropped with it. Returns a function that removes it.
function ui.onNotification(fn)
    if type(fn) ~= "function" then error("onNotification: a function expected, got " .. type(fn), 2) end
    local rec = newRecord(fn)
    addRecord(callbacks, rec)
    return function()
        dropRecord(rec)
        removeFrom(callbacks, rec)
    end
end

-- Each frame: the notifications tapped since the last one (nil, no table, when none); every onNotification handler gets
-- each tap's payload (false in the list for none).
dsl.tickHooks[#dsl.tickHooks + 1] = function()
    local taps = native.notificationTaps()
    if taps == nil then return end
    local fns = {}
    local n = liveFns(callbacks, fns)
    for i = 1, #taps do
        local payload = taps[i] or nil
        for j = 1, n do callReporting(fns[j], payload) end
    end
end
