-- imlui._features.camera: the camera feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES camera), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there; dsl.deviceList is the audio feature's, which this one brings). Its native functions are the feature's (src/imlui/features/camera/lua_functions.cppm).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.camera is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native

--- Camera { "front", ... }: a camera's live picture as an element (src/imlui/features/camera/camera.cppm).
local camera = ui.element("Camera")
-- What the element writes back when it changes: these until then, so a script reads them at once.
local defaults = {
    status = "off", currentDevice = "", videoWidth = 0, videoHeight = 0, videoFrameRate = 0,
    recording = false, recordedTime = 0,
}
function ui.Camera(props)
    if type(props) ~= "table" then props = { props } end
    for k, v in pairs(defaults) do rawset(props, k, v) end
    return (camera(props)) -- (not a tail call: a dev build's check of the props looks for the caller's frame)
end

--- cameras(): the system's cameras, `{ id, name, facing, formats }` each, and whether they are known yet: the first
--- call starts to look for them, without turning one on, and gives an empty list. The same table until they change.
--- onCamerasChanged(fn): calls fn() once the cameras are known, and whenever one is plugged in or out (cameras() then
--- lists them). Scoped like onFrame. Returns a function that removes it.
ui.cameras, ui.onCamerasChanged = dsl.deviceList("onCamerasChanged", native.cameraDevices, native.cameraVersion)
