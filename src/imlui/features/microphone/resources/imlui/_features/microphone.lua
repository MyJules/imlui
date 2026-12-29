-- imlui._features.microphone: the microphone feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES microphone), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there; dsl.deviceList is the audio feature's, which this one brings). Its native functions are the feature's
-- (src/imlui/features/microphone/lua_functions.cppm).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.microphone is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native

--- Microphone { "default" }: a microphone that is on, and its level (src/imlui/features/microphone/microphone.cppm).
local microphone = ui.element("Microphone")
-- What the element writes back when it changes: these until then, so a script reads them at once.
local defaults = { status = "off", currentDevice = "", level = 0 }
function ui.Microphone(props)
    if type(props) ~= "table" then props = { props } end
    for k, v in pairs(defaults) do rawset(props, k, v) end
    return (microphone(props)) -- (not a tail call: a dev build's check of the props looks for the caller's frame)
end

--- microphones(): the system's microphones, `{ id, name, default }` each, and whether they are known yet: the first call
--- starts to look for them, without turning one on, and gives an empty list. The same table until they change.
--- onMicrophonesChanged(fn): calls fn() once they are known, and whenever one is plugged in or out. Scoped like onFrame.
--- Returns a function that removes it.
ui.microphones, ui.onMicrophonesChanged =
    dsl.deviceList("onMicrophonesChanged", native.microphoneDevices, native.microphoneVersion)
