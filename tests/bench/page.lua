-- The page imlui_bench (main.cpp) loads with ui.__load, as an app loads its main script: the scenario `benchScenario`
-- at `benchCount` (globals the bench sets), built by stress.lua's stress.build.
return stress.build(benchScenario, benchCount)
