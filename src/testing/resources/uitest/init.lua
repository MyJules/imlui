-- STUB of the UI test library (`require "uitest"`, imlui:/uitest/init.lua), just enough for the runner's own tests
-- (tests/ui_app/tests/): `test`, `t:frames`, `t:idle`, `t:click`, `expect(v):eq(x)`. The real library replaces this
-- file.
--
-- The runner (imlui.testing.ui_tests) drives it through this protocol:
--   uitest.loadFile(name)  runs test file `name` (a resource name), which registers its tests with test(name, fn);
--                          raises on a load error
--   uitest.names()         the names of the tests registered, in definition order
--   uitest.start(name)     starts that test (a coroutine)
--   uitest.step()          runs it to its next wait and returns what the runner does next:
--                            "frames", n    render n frames, then step() again
--                            "idle", s      advance the clock by s seconds without rendering, render one frame, step()
--                            "pass"         the test passed
--                            "fail", msg    it failed (msg with the location)
local ui = require "imlui"
local resource = require "imlui.resource"

local uitest = {}

local tests = {} -- name -> function(t)
local order = {} -- the names, in definition order
local running = nil -- the coroutine of the test started

local T = {}
T.__index = T

function T:frames(n) coroutine.yield("frames", n or 1) end
function T:idle(seconds) coroutine.yield("idle", seconds) end

function T:click(id)
    local r = ui.rectOf(id)
    if not r then error(("click: '%s' isn't on screen"):format(tostring(id)), 2) end
    local s = ui.native.dpiScale()
    local x, y = (r.x + r.width / 2) * s, (r.y + r.height / 2) * s
    ui.native.injectMouse(x, y)
    coroutine.yield("frames", 1)
    ui.native.injectMouse(x, y, true)
    coroutine.yield("frames", 1)
    ui.native.injectMouse(x, y, false)
    coroutine.yield("frames", 1)
end

local function expect(actual)
    return {
        eq = function(_, expected)
            if actual ~= expected then
                error(("expected %s, got %s"):format(tostring(expected), tostring(actual)), 2)
            end
        end,
    }
end

local function test(name, fn)
    if tests[name] then error(("test '%s' is defined twice"):format(name), 2) end
    tests[name] = fn
    order[#order + 1] = name
end

function uitest.loadFile(name)
    tests, order = {}, {}
    local env = setmetatable({ test = test, expect = expect }, { __index = ui.env })
    local chunk, err = resource.load(name, env)
    if not chunk then error(err, 0) end
    chunk()
end

function uitest.names()
    return { table.unpack(order) }
end

function uitest.start(name)
    local fn = tests[name]
    if not fn then error(("no test named '%s'"):format(tostring(name)), 0) end
    local t = setmetatable({}, T)
    running = coroutine.create(function() fn(t) end)
end

function uitest.step()
    if not running then return "fail", "no test started" end
    local ok, what, arg = coroutine.resume(running)
    if not ok then
        local message = debug.traceback(running, tostring(what))
        running = nil
        return "fail", message
    end
    if coroutine.status(running) == "dead" then
        running = nil
        return "pass"
    end
    return what, arg
end

return uitest
