---@meta imlui_feature_camera
-- The camera feature's editor definitions (imlui_add_app's FEATURES camera): written next to imlui.lua as
-- feature_camera.lua by the Lua definitions step when the program links the feature. Shipped with the feature's files as
-- imlui:/definitions/features/camera.lua. The Camera element, its constructor, its props and its methods (capture, focusAt) are in
-- types.lua, generated from the program's registered types (Camera among them when the feature is linked); the Picture
-- that capture() gives is in the video feature's file.

---A size and a rate a camera can give.
---@class CameraFormat
---@field width integer Pixels, as the camera has them: a phone's are wider than high however it is held.
---@field height integer
---@field frameRate number The most pictures a second, `30` or `29.97`.

---One of the system's cameras.
---@class CameraDevice
---@field id string What `Camera`'s `device` takes. It stays the same between runs, so an app may keep it.
---@field name string For the user to read; in a browser `"Camera 1"` until its user allowed a camera, and `""` when the system doesn't tell.
---@field facing "front"|"back"|"unknown" Where it looks: from a phone's screen, from its back, or not known (a desktop's).
---@field formats CameraFormat[] The sizes and rates it has, smallest first; empty when the system doesn't tell.

---The system's cameras, and whether they are known yet: the first call starts to look for them, without turning one on,
---and gives an empty list. A binding follows the list; the table stays the same until it changes.
---
---Needs `FEATURES camera` (docs/features.md).
---@return CameraDevice[] cameras
---@return boolean known
function cameras() end

---Calls `fn()` once the cameras are known, and whenever one is plugged in or out (`cameras()` then lists them). Scoped
---like onFrame. Returns a function that removes it.
---
---Needs `FEATURES camera` (docs/features.md).
---@param fn fun()
---@return fun() stop
function onCamerasChanged(fn) end

---What a `Camera`'s `frameListener` takes: the app's own C++ that gets the camera's pictures. A property of the app's gives
---one (docs/extending.md, "Reading a camera's pictures in your own C++"); a script only hands it on.
---@class FrameListener

ui.cameras = cameras
ui.onCamerasChanged = onCamerasChanged

---@class imlui.native
---@field cameraDevices fun(): CameraDevice[]? The cameras, nil while they aren't known: starts to look for them.
---@field cameraVersion fun(): integer How often the list changed; 0 until it is known.
---@field cameraNone fun() Tests: the system's cameras aren't here, so none is turned on. A UI test starts so; made-up ones its setUp chose stay.
