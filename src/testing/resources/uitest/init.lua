--[[
  uitest — scripted UI tests for imlui apps, run headlessly by the imlui_testing runner.

  Not part of the library's resources (src/resources/): the imlui_testing target embeds it and serves it as
  imlui:/uitest/init.lua, so a shipped app never contains it. `require "uitest"` finds it there.

  A test file registers tests; each test is a function that drives the app through `t` and checks it with `expect`:

      test("save increments the counter", function(t)
          t:click("saveButton")
          t:type("nameField", "Ann")
          t:press("Ctrl+S")
          t:waitUntil(function() return counter.text == "1" end)
          expect(state.count):eq(1)
          expect("toast"):visible()
      end)

  Free names in a test file resolve like a UI script's (ui.env: the app's globals, `ui` and its members, the Lua
  globals, the app-level ids), after the test file's own globals (`test`, `expect` and what the file assigns, which
  stays in the file and doesn't reach the app).

  The runner gives each test a fresh Lua state with the app loaded and no frame rendered yet, loads the test file
  (its top level runs once per test, so it can serve as a "before each"), then steps the test:

      uitest.loadFile(name)   runs test file `name` (a resource name); raises on a load or run error
      uitest.names()          the tests to run, in definition order (test.only narrows it, test.skip leaves out)
      uitest.skipped()        the tests left out (test.skip, or not test.only while some test is)
      uitest.start(name)      starts test `name` as a coroutine with a fresh `t`
      uitest.step()           resumes it; returns
                                "frames", n     render n frames, then step again
                                "idle", seconds advance the clock by `seconds` without rendering, render one frame,
                                                step again
                                "pass"
                                "fail", message the file:line of the failing call and why; for an unexpected error,
                                                the error and a traceback
                                "action"        only while uitest.holdActions is set: the test is about to perform
                                                uitest.lastAction; step again (now, or after showing it) to perform it

  What the test does, for a runner that shows it (the watch mode's driver, imlui:/uitest/watch.lua):

      uitest.lastAction       the last action a test started, recorded by every action of `t` (headless too):
                                { kind = "click" | "doubleClick" | "hover" | "drag" | "scroll" | "press" | "type" |
                                         "fill",
                                  label = 'click "increment"' (how a caption shows it),
                                  target = '"increment"' (the target as the label names it; nil for press, and for
                                           type without a target),
                                  rect = { x, y, width, height } (the target's, dp; nil without a target),
                                  x, y = where the mouse goes, window pixels (nil without a target),
                                  toX, toY = where a drag ends, window pixels,
                                  text = what type and fill type, keys = the key combination of press,
                                  seq = a number that grows with every action }
                              nil before the first action of the state
      uitest.pointer          the mouse as the tests left it: { x, y (window pixels), down }; nil before any action
                              moved it
      uitest.holdActions      false by default (headless: no "action" step). When true, each action yields "action"
                              to the runner once its target is on screen and before it injects anything: the runner
                              may wait (slow motion, a key to step) without that time counting against the wait
                              that found the target.
]]

local ui = require("imlui")
local native = ui.native
local resource = require("imlui.resource")

local uitest = {}

uitest.holdActions = false
uitest.lastAction = nil
uitest.pointer = nil
local actionSeq = 0

-- Raw coroutine functions where the DSL's wrappers don't matter: yield and running aren't wrapped. create, resume and
-- close are the DSL's (they give the test coroutine a scope stack of its own, starting at app level).
local yield, running = coroutine.yield, coroutine.running
local traceback = debug.traceback

-- This file's chunk name as tracebacks print it, to find the first frame outside the library.
local ownSource = traceback("", 1):match("stack traceback:\n\t(.-):%d+:")

-- Marks the library's own yields, so a test that yields by itself (coroutine.yield) is told so.
local TOKEN = setmetatable({}, { __name = "uitest.yield" })

-------------------------------------------------------------------------------
-- Failures
-------------------------------------------------------------------------------

-- A failed expectation or call: raised as this table, so step() tells it from an unexpected error (which gets a
-- traceback). `where` is "file:line" of the code that called into the library.
local Failure = {}
Failure.__index = Failure
Failure.__tostring = function(f) return f.where and (f.where .. ": " .. f.message) or f.message end

-- "file:line" of the innermost frame outside this library: the test file line (or the helper of the test file) that
-- called the failing method. Scripts get debug.traceback alone, not debug.getinfo, so it reads the traceback.
local function callerLocation()
    for src, line in traceback("", 2):gmatch("\n\t([^\n]-):(%d+):") do
        if src ~= ownSource then return src .. ":" .. line end
    end
    return nil
end

local function fail(message)
    error(setmetatable({ message = message, where = callerLocation() }, Failure), 0)
end

local function isFailure(v) return getmetatable(v) == Failure end

-------------------------------------------------------------------------------
-- Showing values
-------------------------------------------------------------------------------

local function quote(s) return (("%q"):format(s):gsub("\\\n", "\\n")) end

-- An element is a table with a metatable (the type's, or the DSL's plain one) and its props as raw fields.
local function elementId(v)
    if type(v) ~= "table" or getmetatable(v) == nil then return nil end
    local id = rawget(v, "id")
    return type(id) == "string" and id or nil
end

local show

local function showTable(v, depth)
    local mt = getmetatable(v)
    if mt ~= nil and rawget(mt, "__tostring") then return tostring(v) end
    local id = elementId(v)
    if id then return "<element '" .. id .. "'>" end
    if depth > 2 then return "{...}" end
    local parts, n, max = {}, 0, 8
    local len = #v
    for i = 1, len do
        n = n + 1
        if n > max then break end
        parts[n] = show(v[i], depth + 1)
    end
    local keys = {}
    for k in pairs(v) do
        if not (math.type(k) == "integer" and k >= 1 and k <= len) then keys[#keys + 1] = k end
    end
    table.sort(keys, function(a, b)
        if type(a) == type(b) and (type(a) == "string" or type(a) == "number") then return a < b end
        return type(a) < type(b)
    end)
    for _, k in ipairs(keys) do
        n = n + 1
        if n > max then break end
        local key = type(k) == "string" and k:match("^[%a_][%w_]*$") and k or "[" .. show(k, depth + 1) .. "]"
        parts[n] = key .. " = " .. show(v[k], depth + 1)
    end
    if n > max then parts[max + 1] = "..." end
    return "{ " .. table.concat(parts, ", ", 1, math.min(n, max + 1)) .. " }"
end

--- A value as a failure message shows it: strings quoted, tables (two levels, eight entries) spelled out, an element
--- by its id.
show = function(v, depth)
    depth = depth or 1
    if type(v) == "string" then return quote(v) end
    if type(v) == "table" then return showTable(v, depth) end
    return tostring(v)
end

-- A target as messages name it.
local function describe(target)
    if type(target) == "string" then return "element '" .. target .. "'" end
    local id = elementId(target)
    if id then return "element '" .. id .. "'" end
    return "the element " .. show(target)
end

-------------------------------------------------------------------------------
-- Equality
-------------------------------------------------------------------------------

-- Deep equality: `==` (so __eq), NaN equal to NaN, or tables with the same keys and deeply equal values (pairs, so a
-- state proxy compares by its data). `seen` pairs tables already being compared (cycles).
local function deepEqual(a, b, seen)
    if a == b then return true end
    if type(a) == "number" and type(b) == "number" then return a ~= a and b ~= b end
    if type(a) ~= "table" or type(b) ~= "table" then return false end
    seen = seen or {}
    if seen[a] == b then return true end
    seen[a] = b
    local count = 0
    for k, v in pairs(a) do
        count = count + 1
        if not deepEqual(v, b[k], seen) then return false end
    end
    for _ in pairs(b) do count = count - 1 end
    return count == 0
end

-------------------------------------------------------------------------------
-- Tests
-------------------------------------------------------------------------------

local tests, byName = {}, {} -- { name, fn, skip, only } in definition order; by name
local loading = false          -- while loadFile runs the file's top level
local current = nil            -- the running test: { co, t, test, done }

local function register(name, fn, how, level)
    if not loading then error("test: tests are registered at the top level of a test file", level + 1) end
    if type(name) ~= "string" or name == "" then
        error("test: the name must be a non-empty string, got " .. show(name), level + 1)
    end
    if type(fn) ~= "function" then error("test '" .. name .. "': a function expected, got " .. type(fn), level + 1) end
    if byName[name] then error("test: duplicate test name '" .. name .. "'", level + 1) end
    local entry = { name = name, fn = fn, skip = how == "skip", only = how == "only" }
    tests[#tests + 1] = entry
    byName[name] = entry
end

--- test(name, fn) registers a test: fn(t) drives the app through `t`. test.skip(name, fn) registers one that doesn't
--- run; test.only(name, fn) runs only the tests so marked.
local test = setmetatable({
    skip = function(name, fn) register(name, fn, "skip", 2) end,
    only = function(name, fn) register(name, fn, "only", 2) end,
}, { __call = function(_, name, fn) register(name, fn, nil, 2) end })

local function anyOnly()
    for _, e in ipairs(tests) do
        if e.only then return true end
    end
    return false
end

local function runs(e, only) return not e.skip and (e.only or not only) end

function uitest.names()
    local only, list = anyOnly(), {}
    for _, e in ipairs(tests) do
        if runs(e, only) then list[#list + 1] = e.name end
    end
    return list
end

function uitest.skipped()
    local only, list = anyOnly(), {}
    for _, e in ipairs(tests) do
        if not runs(e, only) then list[#list + 1] = e.name end
    end
    return list
end

-------------------------------------------------------------------------------
-- t: driving the app
-------------------------------------------------------------------------------

local T = {}
T.__index = T

-- The test whose coroutine is running now, or nil (code outside a test, or in a timer, handler or other coroutine).
local function runningTest()
    if current ~= nil and not current.done and running() == current.co then return current end
    return nil
end

-- Asks the runner for `n` frames. Only from the test's own coroutine: a yield from a timer, a handler or an async
-- function would go to the wrong resumer.
local function frames(what, n)
    if runningTest() == nil then
        fail(what .. ": call it from the test function itself (not from a timer, a handler or an async function)")
    end
    if n > 0 then yield(TOKEN, "frames", n) end
end

-- Calls check() every frame until it returns a truthy value (returned), for `timeoutMs` of the simulated clock and at
-- least one frame. On timeout returns nil, the frames rendered and the ms waited. A frame cap (one per ms) guards
-- against a clock that doesn't move.
local function poll(what, timeoutMs, check)
    local start, count = ui.time(), 0
    local cap = math.ceil(timeoutMs) + 10
    while true do
        local v = check()
        if v then return v end
        local waited = (ui.time() - start) * 1000
        if (waited >= timeoutMs and count > 0) or count >= cap then return nil, count, waited end
        frames(what, 1)
        count = count + 1
    end
end

local function checkTarget(what, target)
    if type(target) ~= "string" and type(target) ~= "table" then
        fail(what .. ": a target is an element or an app-level id, got " .. show(target))
    end
end

local function checkTimeout(what, ms)
    if type(ms) ~= "number" or not (ms >= 0 and ms < math.huge) then
        fail(what .. ": the timeout must be a finite number of milliseconds >= 0, got " .. show(ms))
    end
    return ms
end

local function notOnScreen(target, waited)
    local why = ""
    if type(target) == "string" and ui.ids[target] == nil then why = " (no app-level element has this id)" end
    return ("%s is not on screen%s after %d ms"):format(describe(target), why, math.floor(waited + 0.5))
end

-- The target's rect after a frame (the screen catches up with what the test just changed: the last frame's rect could
-- be stale), waiting up to `timeoutMs` (default t.timeout) for it to be rendered.
local function rectOf(self, what, target, timeoutMs)
    checkTarget(what, target)
    local ms = checkTimeout(what, timeoutMs or self.timeout)
    frames(what, 1)
    local r, _, waited = poll(what, ms, function() return ui.rectOf(target) end)
    if r == nil then fail(what .. ": " .. notOnScreen(target, waited)) end
    return r
end

-- The point of `target` in window pixels: its center, or (opts.x, opts.y) dp from its top-left.
local function pointOf(self, what, target, opts)
    if opts ~= nil and type(opts) ~= "table" then fail(what .. ": the options must be a table, got " .. show(opts)) end
    local r = rectOf(self, what, target, opts and opts.timeout)
    local x = r.x + (opts and opts.x or r.width / 2)
    local y = r.y + (opts and opts.y or r.height / 2)
    local s = native.dpiScale()
    return x * s, y * s, r
end

-- The mouse to window pixels (x, y), pressed or released when `down` isn't nil, scrolled by `wheel`; remembered so a
-- test that ends with the button held lets it go.
local function mouse(self, x, y, down, wheel)
    native.injectMouse(x, y, down, wheel)
    self.mouseX, self.mouseY = x, y
    if down ~= nil then self.mouseDown = down end
    uitest.pointer = { x = x, y = y, down = self.mouseDown or false }
end

-- A target as captions name it: '"save"' for an id (given, or the element's), else what show() makes of it.
local function targetLabel(target)
    if type(target) == "string" then return quote(target) end
    local id = elementId(target)
    if id then return quote(id) end
    return show(target)
end

-- The caption of an action: 'click "increment"', 'type "Ann" into "name"', 'press Ctrl+S', 'drag "a" to "b"'.
local function actionLabel(a)
    local k = a.kind
    if k == "press" then return "press " .. a.keys end
    if k == "type" then return "type " .. quote(a.text) .. (a.target and (" into " .. a.target) or "") end
    if k == "fill" then return "fill " .. a.target .. " with " .. quote(a.text) end
    if k == "scroll" then return ("scroll %s over %s"):format(show(a.dy), a.target) end
    if k == "drag" then return "drag " .. a.target .. " to " .. a.to end
    return k .. " " .. a.target
end

-- Records `action` (see uitest.lastAction in the header) as the one the test performs now and, while
-- uitest.holdActions is set, hands it to the runner ("action") before it is performed.
local function announce(what, action)
    actionSeq = actionSeq + 1
    action.seq = actionSeq
    if action.target ~= nil then action.target = targetLabel(action.target) end
    action.label = actionLabel(action)
    uitest.lastAction = action
    if uitest.holdActions then
        if runningTest() == nil then
            fail(what .. ": call it from the test function itself (not from a timer, a handler or an async function)")
        end
        yield(TOKEN, "action")
    end
end

-- The rect of a target in dp, copied (rectOf's table belongs to the caller).
local function rectCopy(r) return r and { x = r.x, y = r.y, width = r.width, height = r.height } or nil end

--- Renders `n` frames (default 1).
function T:frames(n)
    n = n == nil and 1 or n
    if math.type(n) ~= "integer" or n < 0 then fail("t:frames: a frame count >= 0 expected, got " .. show(n)) end
    frames("t:frames", n)
end

--- Lets `ms` milliseconds pass on the app's clock without rendering (the app idles: timers come due), then renders
--- one frame.
function T:wait(ms)
    if type(ms) ~= "number" or not (ms >= 0 and ms < math.huge) then
        fail("t:wait: a finite number of milliseconds >= 0 expected, got " .. show(ms))
    end
    if runningTest() == nil then
        fail("t:wait: call it from the test function itself (not from a timer, a handler or an async function)")
    end
    yield(TOKEN, "idle", ms / 1000)
end

--- Renders frames until fn() returns a truthy value, which it returns. Fails after `timeoutMs` (default 2000) of the
--- app's clock, with `message` (what was awaited) when given.
function T:waitUntil(fn, timeoutMs, message)
    if type(fn) ~= "function" then fail("t:waitUntil: a function expected, got " .. show(fn)) end
    local ms = checkTimeout("t:waitUntil", timeoutMs or 2000)
    local v, count, waited = poll("t:waitUntil", ms, fn)
    if v then return v end
    fail(("t:waitUntil: %s after %d ms (%d frames)"):format(message and ("timed out waiting for " .. message) or
        "the condition was still false", math.floor(waited + 0.5), count))
end

--- Where `target` (an element, or an app-level id) is on screen: { x, y, width, height } in dp (ui.rectOf). Renders a
--- frame first (the screen catches up with what the test changed), then waits up to `timeoutMs` (default t.timeout)
--- for it to be rendered.
function T:rect(target, timeoutMs) return rectOf(self, "t:rect", target, timeoutMs) end

--- Moves the mouse over `target` (its center, or opts.x / opts.y dp from its top-left) and renders a frame.
function T:hover(target, opts)
    local x, y, r = pointOf(self, "t:hover", target, opts)
    announce("t:hover", { kind = "hover", target = target, rect = rectCopy(r), x = x, y = y })
    mouse(self, x, y)
    frames("t:hover", 1)
end

-- Moves to (x, y) and clicks `times` times there.
local function clickAt(self, what, x, y, times)
    mouse(self, x, y)
    frames(what, 1)
    for _ = 1, times do
        mouse(self, x, y, true)
        frames(what, 1) -- ImGui sees a press and its release in different frames
        mouse(self, x, y, false)
        frames(what, 1)
    end
end

local function click(self, what, kind, target, opts, times)
    local x, y, r = pointOf(self, what, target, opts)
    announce(what, { kind = kind, target = target, rect = rectCopy(r), x = x, y = y })
    clickAt(self, what, x, y, times)
end

--- Clicks `target` with the left button: its center, or opts.x / opts.y dp from its top-left. Moves there, presses
--- and releases, a frame after each.
function T:click(target, opts) click(self, "t:click", "click", target, opts, 1) end

--- Two clicks in a row, as a double click.
function T:doubleClick(target, opts) click(self, "t:doubleClick", "doubleClick", target, opts, 2) end

--- Presses on `from` (a target), moves to `to` (a target, or { dx =, dy = } dp from the press) in opts.steps moves
--- (default 5, a frame each) and releases. opts.x / opts.y: where on `from` to press, as for t:click.
function T:drag(from, to, opts)
    local x0, y0, r = pointOf(self, "t:drag", from, opts)
    local x1, y1, toLabel
    if type(to) == "table" and getmetatable(to) == nil and (to.dx ~= nil or to.dy ~= nil) then
        local s = native.dpiScale()
        local dx, dy = tonumber(to.dx) or 0, tonumber(to.dy) or 0
        x1, y1 = x0 + dx * s, y0 + dy * s
        toLabel = ("(%+g, %+g)"):format(dx, dy)
    else
        x1, y1 = pointOf(self, "t:drag", to)
        toLabel = targetLabel(to)
    end
    local steps = opts and opts.steps or 5
    if math.type(steps) ~= "integer" or steps < 1 then fail("t:drag: steps must be an integer >= 1, got " .. show(steps)) end
    announce("t:drag", { kind = "drag", target = from, to = toLabel, rect = rectCopy(r), x = x0, y = y0, toX = x1,
                         toY = y1 })
    mouse(self, x0, y0)
    frames("t:drag", 1)
    mouse(self, x0, y0, true)
    frames("t:drag", 1)
    for i = 1, steps do
        mouse(self, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps)
        frames("t:drag", 1)
    end
    mouse(self, x1, y1, false)
    frames("t:drag", 1)
end

--- Turns the mouse wheel over `target` by `dy` notches: positive scrolls down (the content moves up), negative up.
--- Renders two frames after (the view scrolls, then writes its position back).
function T:scroll(target, dy, opts)
    if type(dy) ~= "number" or dy ~= dy then fail("t:scroll: a number of wheel notches expected, got " .. show(dy)) end
    local x, y, r = pointOf(self, "t:scroll", target, opts)
    announce("t:scroll", { kind = "scroll", target = target, dy = dy, rect = rectCopy(r), x = x, y = y })
    mouse(self, x, y)
    frames("t:scroll", 1)
    mouse(self, x, y, nil, -dy) -- ImGui's wheel is positive up
    frames("t:scroll", 2)
end

local MODIFIERS = { ctrl = "ctrl", control = "ctrl", shift = "shift", alt = "alt", option = "alt" }

-- "Ctrl+Shift+S" -> "S", { ctrl = true, shift = true }.
local function parseCombo(what, combo)
    if type(combo) ~= "string" or combo == "" then fail(what .. ": a key expected (\"Enter\", \"Ctrl+S\"), got " .. show(combo)) end
    local parts = {}
    for part in combo:gmatch("[^+]+") do parts[#parts + 1] = part:match("^%s*(.-)%s*$") end
    if combo:sub(-1) == "+" or #parts == 0 then fail(what .. ": no key after the modifiers in " .. quote(combo)) end
    local mods = {}
    for i = 1, #parts - 1 do
        local m = MODIFIERS[parts[i]:lower()]
        if m == nil then
            fail(what .. ": unknown modifier " .. quote(parts[i]) .. " in " .. quote(combo) .. " (Ctrl, Shift or Alt)")
        end
        mods[m] = true
    end
    return parts[#parts], mods
end

-- Presses and releases `combo`, announced as `kind` when given (an action of its own, not a step of another).
local function pressCombo(what, combo, kind)
    local key, mods = parseCombo(what, combo)
    if kind then announce(what, { kind = kind, keys = combo }) end
    local ok, err = pcall(native.injectKey, key, true, mods.ctrl or false, mods.shift or false, mods.alt or false)
    if not ok then fail(what .. ": " .. quote(combo) .. ": " .. tostring(err)) end
    frames(what, 1)
    native.injectKey(key, false) -- and the modifiers up
    frames(what, 1)
end

--- Presses and releases each key in turn: t:press("Enter"), t:press("Ctrl+S"), t:press("Tab", "Tab", "Space").
--- Modifiers: Ctrl, Shift, Alt (case-insensitive); keys are native.injectKey's names. A frame after each press and
--- each release.
function T:press(...)
    local n = select("#", ...)
    if n == 0 then fail("t:press: a key expected (\"Enter\", \"Ctrl+S\")") end
    for i = 1, n do pressCombo("t:press", (select(i, ...)), "press") end
end

--- t:type(text) types `text` (UTF-8) into the focused field; t:type(target, text) clicks `target` first. A frame
--- after. Only characters: editing keys (Backspace, Enter) go through t:press.
function T:type(target, text)
    if text == nil then target, text = nil, target end
    if type(text) ~= "string" then fail("t:type: a string to type expected, got " .. show(text)) end
    if target ~= nil then
        local x, y, r = pointOf(self, "t:type", target)
        announce("t:type", { kind = "type", target = target, text = text, rect = rectCopy(r), x = x, y = y })
        clickAt(self, "t:type", x, y, 1)
    else
        announce("t:type", { kind = "type", text = text })
    end
    native.injectText(text)
    frames("t:type", 1)
end

--- Replaces the text of the field `target`: clicks it, selects all (Ctrl+A) and types `text` over it.
function T:fill(target, text)
    if type(text) ~= "string" then fail("t:fill: a string expected, got " .. show(text)) end
    local x, y, r = pointOf(self, "t:fill", target)
    announce("t:fill", { kind = "fill", target = target, text = text, rect = rectCopy(r), x = x, y = y })
    clickAt(self, "t:fill", x, y, 1)
    pressCombo("t:fill", "Ctrl+A")
    if text == "" then
        pressCombo("t:fill", "Delete")
    else
        native.injectText(text)
        frames("t:fill", 1)
    end
end

--- The value of prop `name` of `target` (an element or an app-level id) as the element shows it: a binding
--- (`text = function(self) ... end`) is called with the element, as the renderer reads it. For a prop whose value is
--- itself a function (`onClicked`, a `model` function, a delegate), read the field directly instead. Doesn't wait or
--- render: read it after the frame that shows what you expect (an action renders one).
function T:prop(target, name)
    checkTarget("t:prop", target)
    if type(name) ~= "string" then fail("t:prop: the prop name must be a string, got " .. show(name)) end
    local el = target
    if type(target) == "string" then
        el = ui.ids[target]
        if el == nil then fail("t:prop: no app-level element has the id " .. quote(target)) end
    end
    local v = el[name]
    if type(v) == "function" then v = v(el) end
    return v
end

--- t:prop(target, "text"): the text an element shows.
function T:text(target) return self:prop(target, "text") end

--- Runs `fn(t)` (actions, frames) and one more frame, expecting the app to report a script error containing `text`
--- (plain text) meanwhile: a handler or a binding that raises, `ui.reportError`. Those errors don't fail the test; any
--- other error does, and so does none at all. Returns the expected errors' messages. Only in the UI test runner,
--- which counts the app's errors (`__uitest_errors`, imlui.testing.expected_errors).
function T:expectError(text, fn)
    if type(text) ~= "string" or text == "" then
        fail("t:expectError: the text of the expected error must be a non-empty string, got " .. show(text))
    end
    if type(fn) ~= "function" then fail("t:expectError: a function expected, got " .. show(fn)) end
    local errors = rawget(_G, "__uitest_errors")
    if errors == nil then fail("t:expectError: the app's errors are counted only in the UI test runner") end
    errors:begin(text)
    local ok, err = pcall(fn, self)
    if not ok then
        errors:finish()
        error(err, 0)
    end
    frames("t:expectError", 1)
    local taken = errors:finish()
    if #taken == 0 then fail("t:expectError: no script error containing " .. show(text) .. " was reported") end
    return taken
end

--- Resizes the window to `width` x `height` dp (native.setWindowSize, the app's own call) and renders until the app
--- shows that size, laid out (up to a second): the headless display, or in watch mode the real window. Fails when the
--- window doesn't get that size (in watch mode, a window larger than the screen's work area is made smaller).
function T:resize(width, height)
    if type(width) ~= "number" or type(height) ~= "number" or not (width >= 1 and height >= 1) then
        fail("t:resize: a width and a height in dp (>= 1) expected, got " .. show(width) .. ", " .. show(height))
    end
    local w, h = math.floor(width + 0.5), math.floor(height + 0.5)
    native.setWindowSize(w, h)
    local function there()
        local cw, ch = native.windowSize()
        return math.abs(cw - w) < 1 and math.abs(ch - h) < 1
    end
    if not poll("t:resize", 1000, there) then
        local cw, ch = native.windowSize()
        fail(("t:resize: the window is %g x %g dp, not %d x %d (larger than the screen allows?)"):format(cw, ch, w, h))
    end
    frames("t:resize", 2) -- the frames that lay the app out at the new size
end

--- Takes a screenshot and compares it with its golden image (a PNG kept with the test files): renders a frame, which
--- the runner draws on the CPU (`__uitest_snapshots`, imlui.testing.snapshots), whole or cropped to `opts.target`'s
--- rect. A pixel differs when a channel does by more than `opts.tolerance` (of 255, default 2); the test fails when
--- more than `opts.maxDiffRatio` (default 0.001) of them differ, or the golden image is missing. In watch mode it is
--- skipped (a frame, and a notice): the window's scale, fonts and GPU make other pixels.
function T:snapshot(name, opts)
    if type(name) ~= "string" or not name:match("^[%w%._%-]+$") then
        fail("t:snapshot: the name is letters, digits, '.', '-' and '_' (it names a file), got " .. show(name))
    end
    if opts ~= nil and type(opts) ~= "table" then fail("t:snapshot: the options must be a table, got " .. show(opts)) end
    opts = opts or {}
    local tolerance, ratio = opts.tolerance or 2, opts.maxDiffRatio or 0.001
    if type(tolerance) ~= "number" or not (tolerance >= 0 and tolerance <= 255) then
        fail("t:snapshot: tolerance is a number in 0..255, got " .. show(tolerance))
    end
    if type(ratio) ~= "number" or not (ratio >= 0 and ratio <= 1) then
        fail("t:snapshot: maxDiffRatio is a number in 0..1, got " .. show(ratio))
    end
    local snapshots = rawget(_G, "__uitest_snapshots")
    if snapshots == nil then
        if rawget(_G, "__uitest_watch") ~= nil then
            native.log("info", "[" .. self.name .. "] t:snapshot \"" .. name .. "\": skipped in watch mode")
            frames("t:snapshot", 1)
            return
        end
        fail("t:snapshot: screenshots are taken only in the UI test runner")
    end
    if opts.target ~= nil then rectOf(self, "t:snapshot", opts.target, opts.timeout) end
    snapshots:capture()
    frames("t:snapshot", 1)
    local x, y, w, h = 0, 0, -1, -1
    if opts.target ~= nil then
        local r = ui.rectOf(opts.target) -- in the frame taken
        if r == nil then fail("t:snapshot: " .. describe(opts.target) .. " is no longer on screen") end
        local s = native.dpiScale()
        x, y, w, h = r.x * s, r.y * s, r.width * s, r.height * s
    end
    local message = snapshots:check(name, x, y, w, h, tolerance, ratio)
    if message ~= "" then fail(message) end
end

--- Logs its arguments (tostring'd, tab-separated) at info level, prefixed with the test's name.
function T:log(...)
    local parts = {}
    for i = 1, select("#", ...) do parts[i] = tostring((select(i, ...))) end
    native.log("info", "[" .. self.name .. "] " .. table.concat(parts, "\t"))
end

--- Fails the test with `message`.
function T:fail(message) fail(message == nil and "t:fail" or tostring(message)) end

-------------------------------------------------------------------------------
-- expect
-------------------------------------------------------------------------------

local Expectation = {}
Expectation.__index = Expectation

local function failExpect(self, message)
    fail(self.label and (self.label .. ": " .. message) or message)
end

local function needNumber(self, what, v)
    if type(v) ~= "number" then failExpect(self, what .. ": expected a number, got " .. show(v)) end
end

--- Equal: `==`, or deeply for tables.
function Expectation:eq(expected)
    if not deepEqual(self.value, expected) then
        failExpect(self, "expected " .. show(expected) .. ", got " .. show(self.value))
    end
    return self
end

--- Not equal (deeply).
function Expectation:ne(other)
    if deepEqual(self.value, other) then failExpect(self, "expected a value other than " .. show(other)) end
    return self
end

function Expectation:truthy()
    if not self.value then failExpect(self, "expected a truthy value, got " .. show(self.value)) end
    return self
end

function Expectation:falsy()
    if self.value then failExpect(self, "expected a falsy value, got " .. show(self.value)) end
    return self
end

--- |value - x| <= eps (default 1e-6).
function Expectation:near(x, eps)
    eps = eps or 1e-6
    needNumber(self, ":near", self.value)
    if not (math.abs(self.value - x) <= eps) then
        failExpect(self, ("expected %s within %s of %s"):format(show(self.value), show(eps), show(x)))
    end
    return self
end

local function compare(self, op, x, ok)
    local a = self.value
    if type(a) ~= type(x) or (type(a) ~= "number" and type(a) ~= "string") then
        failExpect(self, ("expected %s %s %s: not comparable"):format(show(a), op, show(x)))
    end
    if not ok(a, x) then failExpect(self, ("expected %s %s %s"):format(show(a), op, show(x))) end
    return self
end
function Expectation:gt(x) return compare(self, ">", x, function(a, b) return a > b end) end
function Expectation:ge(x) return compare(self, ">=", x, function(a, b) return a >= b end) end
function Expectation:lt(x) return compare(self, "<", x, function(a, b) return a < b end) end
function Expectation:le(x) return compare(self, "<=", x, function(a, b) return a <= b end) end

--- A string contains the substring (plain); a table has a value deeply equal to `item`.
function Expectation:contains(item)
    local v = self.value
    if type(v) == "string" then
        if type(item) ~= "string" then failExpect(self, ":contains on a string expects a string, got " .. show(item)) end
        if not v:find(item, 1, true) then failExpect(self, "expected " .. show(v) .. " to contain " .. show(item)) end
    elseif type(v) == "table" then
        for _, x in pairs(v) do
            if deepEqual(x, item) then return self end
        end
        failExpect(self, "expected " .. show(v) .. " to contain " .. show(item))
    else
        failExpect(self, ":contains expects a string or a table, got " .. show(v))
    end
    return self
end

--- A string matches the Lua pattern.
function Expectation:matches(pattern)
    if type(self.value) ~= "string" then failExpect(self, ":matches expects a string, got " .. show(self.value)) end
    if not self.value:find(pattern) then
        failExpect(self, "expected " .. show(self.value) .. " to match " .. show(pattern))
    end
    return self
end

--- The value is a function that raises when called (with `text` in its message, when given: plain text, not a
--- pattern). For errors the test's own call raises; an error the app reports while it renders or handles input is
--- t:expectError's.
function Expectation:raises(text)
    if type(self.value) ~= "function" then failExpect(self, ":raises expects a function to call, got " .. show(self.value)) end
    if text ~= nil and type(text) ~= "string" then failExpect(self, ":raises: the text must be a string, got " .. show(text)) end
    local ok, err = pcall(self.value)
    if ok then failExpect(self, "expected an error, none was raised") end
    if isFailure(err) then error(err, 0) end -- an expectation inside it failed: that failure stands
    local message = tostring(err)
    if text ~= nil and not message:find(text, 1, true) then
        failExpect(self, "expected an error containing " .. show(text) .. ", got " .. show(message))
    end
    return self
end

-- :visible / :hidden. In a test, renders a frame (the screen catches up with what the test just changed), then
-- waits up to `timeoutMs` (default t.timeout) for it; elsewhere checks the last frame rendered.
local function onScreen(self, what, timeoutMs, want)
    local target = self.value
    if type(target) ~= "string" and type(target) ~= "table" then
        failExpect(self, what .. " expects a target (an element or an app-level id), got " .. show(target))
    end
    local function ok() return (ui.rectOf(target) ~= nil) == want end
    local run = runningTest()
    if run == nil then
        if not ok() then failExpect(self, describe(target) .. (want and " is not on screen" or " is on screen")) end
        return self
    end
    local ms = checkTimeout(what, timeoutMs or run.t.timeout)
    frames(what, 1)
    local passed, _, waited = poll(what, ms, ok)
    if not passed then
        failExpect(self, want and notOnScreen(target, waited) or
            ("%s is still on screen after %d ms"):format(describe(target), math.floor(waited + 0.5)))
    end
    return self
end

--- `target` is on screen: rendered on the last frame (ui.rectOf isn't nil). Waits for it in a test.
function Expectation:visible(timeoutMs) return onScreen(self, ":visible", timeoutMs, true) end

--- `target` is not on screen. Waits for it in a test.
function Expectation:hidden(timeoutMs) return onScreen(self, ":hidden", timeoutMs, false) end

--- expect(value [, label]) -> an expectation with the matchers. `label` names the value in failure messages.
local function expect(value, label)
    return setmetatable({ value = value, label = label }, Expectation)
end

-------------------------------------------------------------------------------
-- Loading and running
-------------------------------------------------------------------------------

-- The globals of a test file, before the UI script's free names.
local testGlobals = { test = test, expect = expect }

-- The environment of a test file or a helper it requires: its own globals, then `test`, `expect` and `require`, then
-- the UI script's free names.
local function testEnv(globals)
    return setmetatable({}, {
        __index = function(_, k)
            local v = globals[k]
            if v ~= nil then return v end
            return ui.env[k]
        end,
    })
end

-- `require` in a test file: a helper module next to the test file (`require "helpers"` is helpers.lua or
-- helpers/init.lua there; `require "lib.steps"` lib/steps.lua), then at the root of the test files' prefix, loaded
-- once per test (every test is a new Lua state) in an environment like the test file's; else Lua's require (the app's
-- modules, imlui's).
local function testRequire(file)
    local folders = { file:match("^(.*/)") or file }
    local root = file:match("^(%a[%w_]*:/)")
    if root ~= nil and root ~= folders[1] then folders[2] = root end
    local loaded = {}
    local function req(modname)
        if type(modname) ~= "string" then return require(modname) end
        for _, folder in ipairs(folders) do
            local full = resource.find(modname, folder)
            if full ~= nil then
                if loaded[full] == nil then
                    local chunk, err = resource.load(full, testEnv(setmetatable({ require = req }, { __index = testGlobals })))
                    if not chunk then error(err, 2) end
                    local result = chunk(modname, full)
                    if result == nil then result = true end
                    loaded[full] = result
                end
                return loaded[full]
            end
        end
        return require(modname)
    end
    return req
end

function uitest.loadFile(name)
    if type(name) ~= "string" then error("uitest.loadFile: a resource name expected, got " .. type(name), 2) end
    tests, byName, current = {}, {}, nil
    local env = testEnv(setmetatable({ require = testRequire(name) }, { __index = testGlobals }))
    local chunk, err = resource.load(name, env)
    if not chunk then error("uitest: can't load test file '" .. name .. "': " .. tostring(err), 0) end
    loading = true
    local ok, runErr = xpcall(chunk, function(e)
        if isFailure(e) then return tostring(e) end
        return traceback(tostring(e), 2)
    end)
    loading = false
    if not ok then error("uitest: test file '" .. name .. "' failed: " .. runErr, 0) end
end

function uitest.start(name)
    local entry = byName[name]
    if entry == nil then error("uitest.start: no test named " .. show(name), 2) end
    if current ~= nil and not current.done then error("uitest.start: test '" .. current.test.name .. "' is running", 2) end
    local t = setmetatable({ name = name, timeout = 1000 }, T)
    current = { t = t, test = entry, done = false }
    current.co = coroutine.create(function() entry.fn(t) end)
end

-- Lets go of what the test held: the mouse button.
local function cleanUp(t)
    if t.mouseDown then
        native.injectMouse(t.mouseX, t.mouseY, false)
        t.mouseDown = false
    end
end

local function finish(run, ...)
    run.done = true
    cleanUp(run.t)
    return ...
end

function uitest.step()
    local run = current
    if run == nil then error("uitest.step: no test started", 2) end
    if run.done then error("uitest.step: test '" .. run.test.name .. "' has finished", 2) end
    local ok, a, b, c = coroutine.resume(run.co)
    if not ok then
        local message
        if isFailure(a) then
            message = tostring(a)
        else
            message = traceback(run.co, tostring(a))
        end
        coroutine.close(run.co)
        return finish(run, "fail", message)
    end
    if coroutine.status(run.co) == "dead" then return finish(run, "pass") end
    if a ~= TOKEN then
        coroutine.close(run.co)
        return finish(run, "fail", "test '" .. run.test.name .. "' yielded by itself (coroutine.yield); " ..
            "wait with t:frames, t:wait or t:waitUntil")
    end
    return b, c
end

return uitest
