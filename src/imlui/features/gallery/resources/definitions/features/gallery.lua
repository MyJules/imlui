---@meta imlui_feature_gallery
-- The gallery feature's editor definitions (imlui_add_app's FEATURES gallery): written next to imlui.lua as
-- feature_gallery.lua by the Lua definitions step when the program links the feature. Shipped with the feature's files
-- as imlui:/definitions/features/gallery.lua.

---What `saveToGallery` takes.
---@class GalleryOptions
---@field name? string The file's name, with or without its ending. Left out: the date and the time, `IMG_20261229_154210.jpg` or `VID_...`. One that is taken gets a number: nothing is written over.
---@field album? string|false The folder in the user's pictures or videos. Left out: the app's name (`ui.app`). `false`: none.
---@field format? "jpeg"|"png" What a `Picture` is saved as: `"jpeg"` unless said. Not for a file, which stays as it is.
---@field move? boolean `true`: the file is removed from its place once it is in the gallery. Not for a `Picture`.

---What `saveToGallery` made.
---@class GalleryItem
---@field path string Where it is: a full path; on Android its `content://` address; in a browser the download's name. The first two are a `source` for an `Image` or a `Video`.
---@field name string The file's name, to show the user: the one asked for, or that with a number.
---@field album string The folder it is in, `""` for none.

---Puts a picture or a video where the user's others are: the phone's gallery on Android, the user's Pictures or Videos
---folder on Windows and Linux; a browser has no gallery and downloads it. The future fails when it can't be, and its
---`progress` tells how much of a file is copied; cancelled, it leaves nothing.
---
---Needs `FEATURES gallery` (docs/features.md).
---@param source table|string A `Picture` (`camera:capture()`), what `camera:record()` gave, or the full path of a finished picture or video file.
---@param options? GalleryOptions
---@return Future<GalleryItem>
function saveToGallery(source, options) end

ui.saveToGallery = saveToGallery

---@class imlui.native
---@field galleryKind fun(name: string): "picture"|"video"|nil What a file is by its name's ending.
---@field galleryProblem fun(name: string, album?: string): string? What is wrong with a name and an album, nil when nothing.
---@field saveFileToGallery fun(path: string, move: boolean, name: string, album?: string): Future<GalleryItem>?, string? Backs `saveToGallery()`: nil and the message for a bad argument. `album`: nil for the app's name, `""` for none.
---@field savePictureToGallery fun(bytes: string, name: string, album?: string): Future<GalleryItem>?, string? The same for a picture's encoded bytes.
---@field injectGallery fun(folder: string|false) What is saved goes to this folder (a full path) and is noted (UI tests: one of the test's); false or a new Lua state: the user's gallery again.
---@field savedToGallery fun(): { path: string, name: string, album: string, size: integer }[] What was noted since `injectGallery(folder)`, the first one first.
