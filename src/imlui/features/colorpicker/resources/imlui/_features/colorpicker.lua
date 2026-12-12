-- imlui._features.colorpicker: the colorpicker feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES colorpicker), with `ui` and `dsl`. The ColorPicker element type is the feature's
-- (src/imlui/features/colorpicker/color_picker.cppm), registered with the program's types when it links the feature.
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.colorpicker is a part of the DSL, not a module: require \"imlui\"", 2)
end

ui.ColorPicker = ui.element("ColorPicker")
