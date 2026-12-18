---@meta
-- Editor definitions of what the picker's UI test executable registers itself (ui_tests.cpp's setUp): its host is the
-- test runner, so they are written here, as tests/ui_app/definitions.lua does. Not embedded (resources.lua lists
-- main.lua only, tests/resources.lua the tests' folder).

---A fresh temp folder for each test, removed with it. Its paths are `/`-separated, relative to it.
---@class PickerTestFiles
files = {}

---The system's path of `name` ("": the temp folder), as a dialog answers it.
---@param name string
---@return string
function files:path(name) end

---Writes `bytes` bytes to `name`, making its folders.
---@param name string
---@param bytes integer
function files:write(name, bytes) end

---Makes the folder `name` and its parents.
---@param name string
function files:folder(name) end

---Marks `name` hidden (Windows' attribute; elsewhere a name with a dot is hidden as it is).
---@param name string
function files:hide(name) end

---Removes `name`, a file or a folder with what it holds.
---@param name string
function files:remove(name) end

---Whether `name` exists.
---@param name string
---@return boolean
function files:exists(name) end
