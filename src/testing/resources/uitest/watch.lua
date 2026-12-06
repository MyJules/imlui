--[[
  The UI tests' watch mode (`--watch`): the entry script the Engine runs instead of the app's, once per test. Served
  as imlui:/uitest/watch.lua by imlui_testing (src/testing/resources/), never part of an app.

  The runner (imlui.testing.ui_tests) registers the singleton `__uitest_watch` (imlui.testing.watch_session: which
  test runs now, the options, the console report, the real input) and the element type `UiTestOverlay`
  (imlui.testing.watch_overlay), then runs the Engine with this script. For the current test, the script:

    1. tells the session it begins (the [ RUN ] line, a cleared storage folder, the real input held off);
    2. loads the app's entry script as the Engine would (ui.__load) and returns its root, so the app renders as
       itself; the overlay goes into ui.__overlays, drawn above it;
    3. loads the test file, starts the test and steps it (uitest.step) from ui.onFrame, on the real clock:
         "frames", n   n frames rendered after the step's input, then the next step
         "idle", s     s seconds of the real clock, a frame, then the next step
         "action"      (uitest.holdActions) the pointer glides to the action's point with its target outlined, for
                       the --slow time or until the step key; then the action runs
         "pass"/"fail" reported to the session; a failure pauses (unless --no-pause) until the user continues;
                       then ui.native.reload() runs this script again for the next test, in a new Lua state, or
                       ui.native.quit() ends the run after the last one.

  The time an action is held is never inside a wait: uitest polls for its target before it announces the action, and
  t.timeout and t:waitUntil count only the polls' own time.
]]

local ui = require("imlui")
local native = ui.native

local session = __uitest_watch
local entry = session.entry

session:begin()

-- As headless, before the app loads (imlui.testing.ui_tests' testDefaults): openAppSettings() recorded, not opened,
-- and the wall clock pinned, moving with the real clock here (imlui:/uitest/clock.lua).
native.injectOpenAppSettings(true)
require("uitest.clock").install()

-- The platform asked for (--platform), before the app builds its UI, as headless.
if session.platform ~= "" then ui.platform = session.platform end

--- The app, loaded as the Engine loads it. A failure fails the test (as headless) and leaves an empty window.
local failure = nil
local ok, root = xpcall(ui.__load, function(e) return debug.traceback(tostring(e), 2) end, entry)
if not ok then
    failure = "loading " .. entry .. ": " .. tostring(root)
    root = nil
elseif type(root) ~= "table" then
    failure = entry .. ": the script must return a root element, e.g. `return ApplicationWindow { ... }`"
    root = nil
end
local appDir = ui.__dir

-- The Engine resolves a relative `icon` against its entry script, which is this one: the app's means its own folder.
if root ~= nil then
    local icon = rawget(root, "icon")
    if type(icon) == "string" and not icon:find(":/", 1, true) then rawset(root, "icon", appDir .. icon) end
end

-- The display size the headless runner uses (--size), as the window's size in dp.
ui.setWindowSize(session.width, session.height)

local uitest
if failure == nil then
    local loaded
    loaded, uitest = pcall(require, "uitest")
    if not loaded then failure = "loading uitest: " .. tostring(uitest) end
end
if failure == nil then uitest.root = root end -- where the tests' queries (t:find) start their walk
if failure == nil then
    local loaded, err = pcall(uitest.loadFile, session.testFile)
    if not loaded then failure = "loading " .. session.testFile .. ": " .. tostring(err) end
end
if failure == nil and session:errors() ~= "" then failure = session:errors() end
if failure == nil then
    local started, err = pcall(uitest.start, session.testName)
    if not started then failure = tostring(err) end
end

-------------------------------------------------------------------------------
-- The overlay and the driver
-------------------------------------------------------------------------------

local slow = session.slow / 1000 -- seconds an action is held
local stepping = session.step
if uitest then uitest.holdActions = slow > 0 or stepping end

local overlay = UiTestOverlay {
    testId = session.testId,
    progress = ("%d/%d"):format(session.index, session.count),
}
table.insert(ui.__overlays, overlay)

-- Where the drawn pointer is (window pixels), and the action held: { action, start, fromX, fromY }.
local pointerX, pointerY = nil, nil
local held = nil
local shownSeq, shownUntil = nil, 0 -- the action whose target is outlined, and until when after it ran

local frames = 0        -- frames rendered for the test (the console's count)
local waitFrames = 0    -- frames to render before the next step
local idleUntil = nil   -- the time of the clock the test idles until
local state = "running" -- running, paused (a failure shown), linger (a pass shown), leaving, done
local lingerUntil = 0
local continued = false -- the overlay's Continue button

overlay.onContinue = function() continued = true end

local function hintFor()
    if state == "paused" then return "Enter: continue   Esc: stop" end
    if stepping then return "Space: next action   Esc: stop" end
    return "Esc: stop"
end

-- Leaves the test: on the next frame (drive, "leaving"), once the frames it stayed on screen are over, so script
-- errors they reported still fail it (the reload clears them).
local function nextTest()
    state = "leaving"
    ui.requestFrame()
end

local function finish(passed, message)
    session:finish(passed, message or "", frames)
    session:releaseCursor()
    held = nil
    overlay.status = passed and "passed" or "failed"
    if passed then
        if slow > 0 then
            state, lingerUntil = "linger", ui.time() + slow
        else
            nextTest()
        end
    elseif session.pause then
        state = "paused"
        overlay.failure = message
        session:setInputMode("pass")
    else
        nextTest()
    end
end

if failure ~= nil then finish(false, failure) end

-- Eases a glide: slow at both ends.
local function ease(t) return t * t * (3 - 2 * t) end

local function show(now)
    local action = uitest and uitest.lastAction
    if action and held == nil and action.seq ~= shownSeq then
        shownSeq, shownUntil = action.seq, now + math.max(slow, 0.25)
    end
    if action then overlay.caption = action.label end
    local p = uitest and uitest.pointer
    local x, y = p and p.x, p and p.y
    if held then
        local a = held.action
        if a.x then
            local t = slow > 0 and math.min(1, (now - held.start) / (slow * 0.6)) or 1
            local fx, fy = held.fromX or a.x, held.fromY or a.y
            x, y = fx + (a.x - fx) * ease(t), fy + (a.y - fy) * ease(t)
        end
    end
    pointerX, pointerY = x, y
    overlay.pointerVisible = x ~= nil
    if x then overlay.pointerX, overlay.pointerY = x, y end
    overlay.pressed = (p and p.down and held == nil) or false
    local outline = action and action.rect and (held ~= nil or now < shownUntil or state == "paused")
    overlay.targetVisible = outline or false
    if outline then
        local s = native.dpiScale()
        local r = action.rect
        overlay.targetX, overlay.targetY = r.x * s, r.y * s
        overlay.targetWidth, overlay.targetHeight = r.width * s, r.height * s
    end
    overlay.hint = hintFor()
    if state == "running" and x then session:placeCursor(x, y) end
end

local function step(now)
    local okStep, what, arg = pcall(uitest.step)
    if not okStep then return finish(false, "uitest.step: " .. tostring(what)) end
    if what == "pass" then return finish(true) end
    if what == "fail" then return finish(false, arg == nil and "failed" or tostring(arg)) end
    if what == "frames" then
        if type(arg) ~= "number" or not (arg >= 1) or arg ~= math.floor(arg) then
            return finish(false, "uitest.step: \"frames\" needs a whole number of frames >= 1, got '" ..
                tostring(arg) .. "'")
        end
        waitFrames = math.floor(arg)
    elseif what == "idle" or what == "sleep" then -- on the real clock both are time passing, then a frame
        if type(arg) ~= "number" or not (arg >= 0) then
            return finish(false, "uitest.step: \"" .. what .. "\" needs a number of seconds >= 0, got '" ..
                tostring(arg) .. "'")
        end
        idleUntil = now + arg
    elseif what == "action" then
        local p = uitest.pointer
        held = { action = uitest.lastAction, start = now, fromX = pointerX or (p and p.x), fromY = pointerY or (p and p.y) }
    else
        return finish(false, "uitest.step: unknown step '" .. tostring(what) .. "'")
    end
end

local function drive(now)
    if state == "done" then return end
    frames = frames + 1
    local key = session:takeHotkey()
    if key == "stop" then
        state = "done"
        session:stop()
        native.quit()
        return
    end
    if state == "leaving" then
        local late = session:errors()
        if late ~= "" then session:lateFailure(late) end
        state = "done"
        if session:advance() then native.reload() else native.quit() end
        return
    end
    if state == "paused" then
        show(now)
        if key == "next" or continued then nextTest() else ui.requestFrame(50) end
        return
    end
    if state == "linger" then
        show(now)
        if now >= lingerUntil then nextTest() else ui.requestFrame() end
        return
    end
    -- running
    local errors = session:errors()
    if errors ~= "" then return finish(false, errors) end
    if frames > session.maxFrames then
        return finish(false, ("the test rendered more than %d frames (a wait that never ends?)"):format(
            session.maxFrames))
    end
    ui.requestFrame()
    if waitFrames > 0 then
        waitFrames = waitFrames - 1
        return show(now)
    end
    if idleUntil ~= nil then
        if now < idleUntil then
            ui.requestFrame((idleUntil - now) * 1000)
            return show(now)
        end
        idleUntil = nil
        waitFrames = 0 -- the frame at the due time renders, the step comes at the next
        return show(now)
    end
    if held then
        show(now)
        local ready
        if stepping then
            if key == "next" then held.go = true end
            ready = held.go and now - held.start >= math.min(slow, 0.15)
        else
            ready = now - held.start >= slow
        end
        if not ready then
            if stepping then ui.requestFrame(30) end
            return
        end
        held = nil
    end
    step(now)
    if state == "running" then show(now) end
end

if state ~= "done" then ui.onFrame(function() drive(ui.time()) end) end

return root or ApplicationWindow { title = "UI tests", Column {} }
