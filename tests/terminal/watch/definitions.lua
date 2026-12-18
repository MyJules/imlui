---@meta
-- Editor definitions of what the watched UI test executable registers itself (main.cpp): its host is the test
-- runner, so they are written here, as tests/ui_app/definitions.lua does. Not embedded (resources.lua lists main.lua
-- only).

---An app's own C++ code, which fails in ways a script can't.
---@class WatchTrouble
trouble = {}

---Throws from a hook at the end of the frame, where no script runs.
function trouble:throwInAFrame() end

---Ends the process at once.
function trouble:abort() end

---Draws "on top" over everything, beside what the watch overlay draws there.
---@param props? table
---@return Element
function OnTop(props) end
