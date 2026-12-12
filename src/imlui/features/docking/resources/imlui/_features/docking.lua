-- imlui._features.docking: the docking feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES docking), with `ui` and `dsl`. The DockSpace element type is the feature's
-- (src/imlui/features/docking/dock_space.cppm), registered with the program's types when it links the feature.
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.docking is a part of the DSL, not a module: require \"imlui\"", 2)
end

ui.DockSpace = ui.element("DockSpace")
