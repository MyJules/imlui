-- The page imlui_bench (main.cpp) loads with ui.__load, as an app loads its main script: the scenario `benchScenario`
-- at `benchCount` (globals the bench sets), built by stress.lua's stress.build.
--
-- stdlib is built here, not in stress.lua: its bindings read standard globals (math, string, tostring) as free names,
-- which an app's script looks up through its own environment (chunkEnv in imlui/_dsl/scripts.lua), not ui.env. A dense
-- grid of small Texts, so a few hundred of them are in view (only those render).
local s = stress.s

local function stdlibCell(i)
    return Text {
        text = function() return string.format("%s%d", tostring(i % 10), math.floor((s.tick + i) / 3) % 100) end,
        width = 70,
    }
end

if benchScenario == "stdlib" then
    return stress.build(benchScenario, benchCount, Grid {
        columns = 14, spacing = 2,
        Repeater { model = function() return benchCount end, delegate = stdlibCell },
    })
end
return stress.build(benchScenario, benchCount)
