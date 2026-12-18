---@meta
-- Editor definitions of what the smoke host (main.cpp) registers for its app (tests/data/smoke_app/): written here, as
-- tests/ui_app/definitions.lua does for its own, because imlui's editor reads the editor host's definitions
-- (tests/CMakeLists.txt), which don't have them. Not beside the app: smoke.modes compares the files of its folder.

---The layout probe, the last element of the app's column: the host notes where it was rendered.
---@class Probe: Element<Probe>

---@param props? table
---@return Probe
function Probe(props) end
