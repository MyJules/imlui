---@meta imlui_feature_microphone
-- The microphone feature's editor definitions (imlui_add_app's FEATURES microphone): written next to imlui.lua as
-- feature_microphone.lua by the Lua definitions step when the program links the feature. Shipped with the feature's
-- files as imlui:/definitions/features/microphone.lua. The Microphone element's own fields and props are in types.lua,
-- generated from the program's registered types (Microphone among them when the feature is linked).

---One of the system's microphones.
---@class MicrophoneDevice
---@field id string What `Microphone`'s `device` takes. It stays the same between runs, so an app may keep it.
---@field name string For the user to read; in a browser `"Microphone 1"` until its user allowed a microphone.
---@field default boolean Whether it is the system's default one.

---The system's microphones, and whether they are known yet: the first call starts to look for them, without turning one
---on, and gives an empty list. A binding follows the list; the table stays the same until it changes.
---
---Needs `FEATURES microphone` (docs/features.md).
---@return MicrophoneDevice[] microphones
---@return boolean known
function microphones() end

---Calls `fn()` once the microphones are known, and whenever one is plugged in or out (`microphones()` then lists them).
---Scoped like onFrame. Returns a function that removes it.
---
---Needs `FEATURES microphone` (docs/features.md).
---@param fn fun()
---@return fun() stop
function onMicrophonesChanged(fn) end

ui.microphones = microphones
ui.onMicrophonesChanged = onMicrophonesChanged

---@class imlui.native
---@field microphoneDevices fun(): MicrophoneDevice[]? The microphones, nil while they aren't known: starts to look for them.
---@field microphoneVersion fun(): integer How often the list changed; 0 until it is known.
---@field microphoneNone fun() Tests: the system's microphones aren't here, so none is turned on. A UI test starts so; made-up ones its setUp chose stay.
