---@meta
-- Editor definitions of what the camera host (main.cpp) registers for its app, written here because imlui's editor reads
-- the editor host's (tests/CMakeLists.txt), which don't have them. Not embedded, never loaded.

---@class Spot
---@field x number
---@field y number

---What the app's own C++ sees in the camera's pictures (light_finder.cppm).
---@class LightFinder
---@field listener FrameListener For a `Camera`'s `frameListener`.
---@field brightness number Of the whole picture, 0 to 1.
---@field spot Spot Where it is brightest.
---@field picture string The size of the pictures looked at, `"640 x 360"`; `""` while there are none.
light = {}
