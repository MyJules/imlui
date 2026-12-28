-- imlui._features.camera: the camera feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES camera), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there). Its native functions are the feature's (src/imlui/features/camera/lua_functions.cppm).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.camera is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native
local newRecord, addRecord, dropRecord, removeFrom = dsl.newRecord, dsl.addRecord, dsl.dropRecord, dsl.removeFrom
local liveFns, callReporting = dsl.liveFns, dsl.callReporting

--- Camera { "front", ... }: a camera's live picture as an element (src/imlui/features/camera/camera.cppm).
local camera = ui.element("Camera")
-- What the element writes back when it changes: these until then, so a script reads them at once.
local defaults = { status = "off", currentDevice = "", videoWidth = 0, videoHeight = 0, videoFrameRate = 0 }
function ui.Camera(props)
    if type(props) ~= "table" then props = { props } end
    for k, v in pairs(defaults) do rawset(props, k, v) end
    return (camera(props)) -- (not a tail call: a dev build's check of the props looks for the caller's frame)
end

local list, listVersion = nil, -1 -- the list of that version, made once

--- cameras(): the system's cameras, `{ id, name, facing, formats }` each, and whether they are known yet: the first
--- call starts to look for them, without turning one on, and gives an empty list. The same table until they change.
function ui.cameras()
    local version = native.cameraVersion()
    if list == nil or version ~= listVersion then
        list = native.cameraDevices()
        listVersion = native.cameraVersion()
    end
    return list or {}, list ~= nil
end

local cameraCallbacks = {} -- records (see newRecord in the elements part)
dsl.callbackLists[#dsl.callbackLists + 1] = cameraCallbacks
local liveCameraFns = {}
local toldVersion = nil -- the last version the handlers know; nil: there were none

--- Calls fn() once the cameras are known, and whenever one is plugged in or out (cameras() then lists them). Scoped
--- like onFrame. Returns a function that removes it.
function ui.onCamerasChanged(fn)
    if type(fn) ~= "function" then error("onCamerasChanged: a function expected, got " .. type(fn), 2) end
    local rec = newRecord(fn)
    addRecord(cameraCallbacks, rec)
    if toldVersion == nil then toldVersion = native.cameraVersion() end
    ui.cameras() -- looks for them from now on
    return function()
        dropRecord(rec)
        removeFrom(cameraCallbacks, rec)
    end
end

-- Each frame: whether the cameras changed.
dsl.tickHooks[#dsl.tickHooks + 1] = function()
    if toldVersion == nil then return end
    local version = native.cameraVersion()
    if version == toldVersion then return end
    toldVersion = version
    local n = liveFns(cameraCallbacks, liveCameraFns)
    local fns = table.move(liveCameraFns, 1, n, 1, {})
    for i = 1, n do
        callReporting(fns[i])
        liveCameraFns[i] = nil
    end
end
