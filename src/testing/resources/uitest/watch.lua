--[[
  The UI tests' watch mode (`--watch`): the entry script the Engine runs instead of the app's, once per test. Served
  as imlui:/uitest/watch.lua by imlui_testing (src/testing/resources/), never part of an app.

  The runner (imlui.testing.ui_tests) registers the singleton `__uitest_watch` (imlui.testing.watch_session: which
  test runs now, the options, the console report, the real input) and the element type `UiTestOverlay`
  (imlui.testing.watch_overlay), then runs the Engine with this script. For the current test, the script:

    1. tells the session it begins (the [ RUN ] line, a cleared storage folder, the real input held off);
    2. loads the app's entry script as the Engine would (ui.__load) and returns its root, so the app renders as
       itself; the overlay goes into ui.__overlays, drawn above it;
    3. loads the test file, starts the test and takes its first step at once, before the app's first frame, as the
     headless runner does: what the test's first lines set (an injected permission, a fake service's knob) is in
     place when the app's first frame (its zero-delay timers, its first load) reads it. Then it steps the test
     (uitest.step) from ui.onFrame, on the real clock:
         "frames", n   n frames rendered after the step's input, then the next step
         "idle", s     s seconds of the real clock, a frame, then the next step; a wait longer than --max-wait
                       sleeps that long, then skips the app's clock ahead by the rest (session:skipAhead), so the
                       timers due by then fire at the next frame, as headless; the caption says so
         "sleep", s    s seconds of the real clock (a poll waiting for background work), a frame, the next step
         "quit"        the Engine's own end of the app (session:quit) between this frame and the next, then the next
                       step; an error in it fails the test as any other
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
-- the file dialogs answered by the test, a clipboard of the test's own, sounds unheard, no microphone and no camera but
-- made-up ones, nothing to the user's gallery, and the
-- wall clock pinned, moving with the real clock here (imlui:/uitest/clock.lua).
native.injectOpenAppSettings(true)
if native.injectFileDialogs then native.injectFileDialogs(true) end -- the filedialogs feature, when linked
native.injectClipboard(true)
if native.audioFollowClock then native.audioFollowClock() end -- the audio feature, when linked
if native.microphoneNone then native.microphoneNone() end -- the microphone feature, when linked: none is turned on
if native.cameraNone then native.cameraNone() end -- the camera feature, when linked: no camera is turned on
if native.injectGallery then native.injectGallery(session.gallery) end -- the gallery feature, when linked: a temporary one
require("uitest.clock").install()

-- The platform asked for (--platform), before the app builds its UI, as headless.
if session.platform ~= "" then ui.platform = session.platform end
-- And the language (--language): the choice alone, as one made while the app runs. ui.setLanguage would look for its file
-- next to this script, the one that is loading.
if session.language ~= "" then native.setLanguageChoice(session.language, true) end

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

-- The display size the headless runner uses (--size), as the window's size in dp. (A terminal keeps its own.)
ui.window.width = session.width
ui.window.height = session.height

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
local maxWait = session.maxWait / 1000 -- the longest a t:wait sleeps: the rest of a longer one is skipped
local stepping = session.step
if uitest then uitest.holdActions = slow > 0 or stepping end

local overlay = UiTestOverlay {
    testId = session.testId,
    progress = ("%d/%d"):format(session.index, session.count),
    cellWidth = session.cellWidth, cellHeight = session.cellHeight,
}
table.insert(ui.__overlays, overlay)

-- Where the drawn pointer is (window pixels), and the action held: { action, start, fromX, fromY }.
local pointerX, pointerY = nil, nil
local held = nil
local shownSeq, shownUntil = nil, 0 -- the action whose target is outlined, and until when after it ran

local frames = 0        -- frames rendered for the test (the console's count)
local waitFrames = 0    -- frames to render before the next step
local idleUntil = nil   -- the time of the clock the test idles until
local skipAt = nil      -- a long wait's: the time of the clock it skips ahead at, to idleUntil
---@type { text: string, seq: integer?, label: string, untilTime: number }?
local note = nil        -- a long wait's caption: { text, seq (uitest.lastAction's then), label, untilTime }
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

-- A wait's length as a caption shows it: "14 min", "1 min 0.5 s", "2.5 s", "1 h 30 min".
local function duration(seconds)
    local parts = {}
    local h = math.floor(seconds / 3600)
    local m = math.floor((seconds - h * 3600) / 60)
    local s = seconds - h * 3600 - m * 60
    s = math.floor(s * 1000 + 0.5) / 1000
    if h > 0 then parts[#parts + 1] = h .. " h" end
    if m > 0 then parts[#parts + 1] = m .. " min" end
    if s > 0 or #parts == 0 then parts[#parts + 1] = ("%g s"):format(s) end
    return table.concat(parts, " ")
end

-- Eases a glide: slow at both ends.
local function ease(t) return t * t * (3 - 2 * t) end

local function show(now)
    local action = uitest and uitest.lastAction
    if action and held == nil and action.seq ~= shownSeq then
        shownSeq, shownUntil = action.seq, now + math.max(slow, 0.25)
    end
    if action then overlay.caption = action.label end
    -- A long wait's caption, until the next action or its time is up.
    if note and now < note.untilTime and (action and action.seq) == note.seq then overlay.caption = note.text end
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
    overlay.shownWidth, overlay.shownHeight = session.shownWidth, session.shownHeight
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
        -- A t:wait longer than --max-wait: that long for real, then a skip ahead by the rest (drive).
        if what == "idle" and arg > maxWait then
            skipAt = now + maxWait
            local action = uitest.lastAction
            note = { text = ("wait %s (skipping ahead)"):format(duration(arg)), seq = action and action.seq,
                     label = ("wait %s (skipped ahead)"):format(duration(arg)), untilTime = math.huge }
        end
    elseif what == "quit" then
        session:quit()
    elseif what == "action" then
        local p = uitest.pointer
        held = { action = uitest.lastAction, start = now, fromX = pointerX or (p and p.x), fromY = pointerY or (p and p.y) }
    else
        return finish(false, "uitest.step: unknown step '" .. tostring(what) .. "'")
    end
end

-- The milliseconds until the next frame the running test needs. In a window, 0: each one, as the monitor refreshes. In
-- a terminal only those that show or do something new: nothing pulses there, and every frame is drawn and compared.
local inCells = session.cellWidth > 0
local function untilNextFrame(now)
    if not inCells or waitFrames > 0 then return 0 end
    -- At most 100: a key pressed or a script error isn't left waiting.
    if idleUntil then return math.max(0, math.min(100, (math.min(idleUntil, skipAt or idleUntil) - now) * 1000)) end
    if not held or (stepping and held.go) then return 0 end
    local gliding = held.action.x and now - held.start < slow * 0.6
    if gliding then return 33 end
    return stepping and 30 or math.max(0, math.min(100, (held.start + slow - now) * 1000))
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
        if key == "next" or continued then nextTest() else ui.requestFrame(inCells and 100 or 50) end
        return
    end
    if state == "linger" then
        show(now)
        if now >= lingerUntil then nextTest() else ui.requestFrame(inCells and math.min(100, (lingerUntil - now) * 1000) or 0) end
        return
    end
    -- running
    local errors = session:errors()
    if errors ~= "" then return finish(false, errors) end
    if frames > session.maxFrames then
        return finish(false, ("the test rendered more than %d frames (a wait that never ends?)"):format(
            session.maxFrames))
    end
    ui.requestFrame(untilNextFrame(now))
    if waitFrames > 0 then
        waitFrames = waitFrames - 1
        return show(now)
    end
    if idleUntil ~= nil then
        if skipAt ~= nil and now >= skipAt then
            -- The rest of the wait at once: the app's clock (ui.time(), the wall clock, timers, frame requests) jumps
            -- to its end, and the next frame is the one at the due time. The caption says so for a moment.
            skipAt = nil
            if idleUntil > now then session:skipAhead(idleUntil - now) end
            ---@cast note -nil (set with skipAt, in step)
            note.text, note.untilTime = note.label, idleUntil + 1.5
            return show(now)
        end
        if now < idleUntil then
            ui.requestFrame((math.min(idleUntil, skipAt or idleUntil) - now) * 1000)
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

-- The first step now, before the app's first frame (as headless: the test's code up to its first wait runs before
-- any frame); the next ones from the frames.
if failure == nil and state == "running" then step(ui.time()) end

if state ~= "done" then ui.onFrame(function() drive(ui.time()) end) end

return root or ApplicationWindow { title = "UI tests", Column {} }
