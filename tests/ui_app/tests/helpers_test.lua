-- A test file requires helpers next to it (steps.lua), loaded once per test.
local steps = require "steps"

test("a helper drives the app", function(t)
    steps.increment(t, 3)
    expect(counter.count):eq(3)
    expect(require "steps"):eq(steps) -- once per test
end)
