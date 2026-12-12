-- imlui._features.app_style: the app_style test feature's part of the DSL (tests/features/app_style), run by
-- src/resources/imlui.lua when the program links it.
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.app_style is a part of the DSL, not a module: require \"imlui\"", 2)
end

--- appStyleGreet(name) -> string
function ui.appStyleGreet(name) return "hello " .. tostring(name) end
