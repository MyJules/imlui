-- A test that passes on some runs and fails on others (math.random is seeded anew in every test's Lua state), for
-- --repeat's FLAKY report. Registered only with IMLUI_UI_FLAKY set (failing_run.cmake), so the other runs' counts stay.
if os.getenv("IMLUI_UI_FLAKY") then
    test("a coin flip", function(t)
        expect(math.random(2), "the coin"):eq(1)
    end)
end
