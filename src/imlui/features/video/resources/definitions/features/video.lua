---@meta imlui_feature_video
-- The video feature's editor definitions (imlui_add_app's FEATURES video): written next to imlui.lua as
-- feature_video.lua by the Lua definitions step when the program links the feature. Shipped with the feature's files as
-- imlui:/definitions/features/video.lua. The Video element, its constructor and its props are in types.lua, generated
-- from the program's registered types (Video among them when the feature is linked).

---A still picture taken from a video or a camera (the `capture()` of `Video` and `Camera`), upright and at its full size.
---@class Picture
---@field source string Its name for an `Image`'s `source`, good while this value is kept and not released.
---@field width integer Pixels.
---@field height integer Pixels.
local Picture = {}
---Saves it to `path`, as a PNG or a JPEG by the name's end (`.png`, `.jpg`, `.jpeg`), in place of what was there. In a
---browser it is downloaded under the path's last part. The future's value is the path. A camera's photo says in its
---metadata (EXIF) when it was taken, and nothing of the camera, the app or the place.
---@param path string
---@return Future<string>
function Picture:save(path) end
---The bytes of a file of it, for `writeFile`, a server or a database, with the metadata `save` writes.
---@param format "png"|"jpeg"
---@return Future<string>
function Picture:encode(format) end
---Frees the memory of its pixels (4 bytes each) at once, not when Lua collects it. A `save`, `encode` or `saveToGallery`
---called before is finished; one called afterwards gives a future that fails. An `Image` that shows it goes on showing it.
---`local picture <close> = await(camera:capture())` releases it at the end of the block.
function Picture:release() end
