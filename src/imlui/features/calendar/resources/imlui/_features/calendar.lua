-- imlui._features.calendar: the calendar feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES calendar), with `ui` and `dsl`. The element types are the feature's
-- (src/imlui/features/calendar/), registered with the program's types when it links the feature.
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.calendar is a part of the DSL, not a module: require \"imlui\"", 2)
end

ui.DatePicker = ui.element("DatePicker")
ui.Calendar = ui.element("Calendar")
ui.TimePicker = ui.element("TimePicker")
