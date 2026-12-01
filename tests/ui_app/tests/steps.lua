-- A helper module the tests require (`require "steps"`): found next to them, with the test files' globals.
local M = {}

--- Clicks Increment `n` times.
---@param t uitest.T
---@param n integer
function M.increment(t, n)
    for _ = 1, n do t:click("increment") end
end

return M
