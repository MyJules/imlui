-- imlui._features.camera: the camera feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES camera), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there; dsl.deviceList is the audio feature's, which this one brings). Its native functions are the feature's
-- (src/imlui/features/camera/lua_functions.cppm).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.camera is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native

--- Camera { "front", ... }: a camera's live picture as an element (src/imlui/features/camera/camera.cppm).
local camera = ui.element("Camera")
-- What the element writes back when it changes: these until then, so a script reads them at once.
local defaults = { status = "off", currentDevice = "", videoWidth = 0, videoHeight = 0, videoFrameRate = 0,
    minZoom = 1, maxZoom = 1, hasTorch = false, canFocus = false, canMeter = false,
    minExposure = 0, maxExposure = 0 }
-- record() and what belongs to it are the recording feature's (imlui.features.recording.recording_camera). Without it
-- the two methods say so, and the two properties aren't there.
local canRecord = dsl.isLinked("recording")
if canRecord then defaults.recording, defaults.recordedTime = false, 0 end
local function noRecord() dsl.notLinked("Camera:record", "recording", 2) end
local function noStopRecording() dsl.notLinked("Camera:stopRecording", "recording", 2) end
function ui.Camera(props)
    if type(props) ~= "table" then props = { props } end
    for k, v in pairs(defaults) do rawset(props, k, v) end
    if props.zoom == nil then props.zoom = 1 end -- for `camera.zoom = camera.zoom * scale`
    if props.exposure == nil then props.exposure = 0 end
    local element = camera(props)
    if not canRecord then
        rawset(element, "record", noRecord)
        rawset(element, "stopRecording", noStopRecording)
    end
    return element -- (not a tail call: a dev build's check of the props looks for the caller's frame)
end

--- cameras(): the system's cameras, `{ id, name, facing, formats }` each, and whether they are known yet: the first
--- call starts to look for them, without turning one on, and gives an empty list. The same table until they change.
--- onCamerasChanged(fn): calls fn() once the cameras are known, and whenever one is plugged in or out (cameras() then
--- lists them). Scoped like onFrame. Returns a function that removes it.
ui.cameras, ui.onCamerasChanged = dsl.deviceList("onCamerasChanged", native.cameraDevices, native.cameraVersion)
