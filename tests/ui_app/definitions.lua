---@meta
-- Editor definitions of what the sample's test executable registers itself (main.cpp's setUp): an app gets these
-- from its own host's generated types.lua (imlui_add_lua_definitions); this sample's app host is the test runner, so
-- they are written here. Not embedded (resources.lua lists main.lua only); lua_check.uitest reads it.

---The setUp's stand-in for an app's backend.
---@class Backend
---@field value number
---@field readInSetUp string The files the setUp read through its host's resources, space-separated.
backend = {}

---Sets `value` to 1 after `ms` milliseconds of real time on a worker thread.
---@param ms integer
function backend:work(ms) end
