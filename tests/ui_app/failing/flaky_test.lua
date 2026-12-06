-- A test that passes on some runs and fails on others, for --repeat's FLAKY report. Registered only with IMLUI_UI_FLAKY
-- set (failing_run.cmake), so the other runs' counts stay. The coin is the microseconds of the runner's real clock
-- (__uitest_host): math.random's seed is made of the time in whole seconds and a stack address, the same for every run
-- in one second of one process, so forty runs could all land on the same side.
if os.getenv("IMLUI_UI_FLAKY") then
    test("a coin flip", function(t)
        local coin = math.floor(__uitest_host:realTime() * 1e6) % 2 + 1 -- 1 or 2, as math.random(2)
        expect(coin, "the coin"):eq(1)
    end)
end
