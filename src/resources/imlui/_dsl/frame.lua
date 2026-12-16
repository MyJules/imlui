-- imlui._dsl.frame: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- ui.__tick, which the engine calls at the start of every frame (timers, ticking elements, frame callbacks), the
-- snackbar, logging and the native functions ui passes on.
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.frame is a part of the DSL, not a module: require \"imlui\"", 2) end
local native, types = dsl.native, dsl.types
local timers, frameCallbacks = dsl.timers, dsl.frameCallbacks
local listenerOf, dropRecord, liveFns, callReporting = dsl.listenerOf, dsl.dropRecord, dsl.liveFns, dsl.callReporting
local unpinIds, rotatePresenceHold, droppedTicking = dsl.unpinIds, dsl.rotatePresenceHold, dsl.droppedTicking
local reportUnhandled, endLoad, requestFreshReload = dsl.reportUnhandled, dsl.endLoad, dsl.requestFreshReload
local endUiStateLoad = dsl.endUiStateLoad

-- What the features' parts run each frame (src/resources/imlui.lua, "The optional features"): functions called by
-- ui.__tick in the order they were added, after the core's per-frame bookkeeping and before the timers (the
-- notifications: the taps since the last frame). One that raises an error is reported; the others still run.
local tickHooks = {}
dsl.tickHooks = tickHooks

-------------------------------------------------------------------------------
-- The frame
-------------------------------------------------------------------------------

-- Scratch lists of ui.__tick, reused from frame to frame instead of a new table each (a frame with nothing due makes
-- no garbage). Taken while in use (the local is nil then): a callback that runs ui.__tick again (a test, a script
-- driving frames by hand) gets fresh ones and doesn't clobber the outer call's. Emptied after use, so they hold no
-- callback alive and the next use starts at length 0.
local dueScratch, frameScratch = {}, {}

-- The order timers fire in when several come due in one frame: by due time, then by the order they were set.
local function dueFirst(a, b)
    local da, db = timers[a].due, timers[b].due
    if da ~= db then return da < db end
    return a < b
end

--- Called by the engine at the start of every frame. Returns the seconds until
--- the next timer is due (nil when there are no timers), so the engine wakes up for it.
function ui.__tick(now)
    endLoad() -- the states made from now on aren't matched across a hot reload (see the state part)
    endUiStateLoad() -- an element's key no longer counts as a duplicate (see the elements part)
    -- The tree holds what it shows now; ids no longer keep their elements (see `pinned` in the elements part).
    unpinIds()
    rotatePresenceHold()
    reportUnhandled()
    for i = 1, #tickHooks do callReporting(tickHooks[i]) end
    -- Collect first: callbacks may add or clear timers.
    local due = dueScratch or {}
    dueScratch = nil
    local ndue = 0
    for id, t in pairs(timers) do
        if listenerOf(t.rec) == nil then
            timers[id] = nil -- set in a scope that was collected since (clearing a field during pairs is allowed)
        elseif now >= t.due then
            ndue = ndue + 1
            due[ndue] = id
        end
    end
    -- In the order they came due (then the order they were set), not pairs' order: a timeout of 10 ms and one of 20 ms
    -- that both come due in one frame fire in that order.
    if ndue > 1 then table.sort(due, dueFirst) end
    for i = 1, ndue do
        local id = due[i]
        due[i] = nil -- emptied as it goes: the list is empty again however the loop ends
        local t = timers[id]
        local fn = t and listenerOf(t.rec)
        if fn == nil then
            if t then timers[id] = nil end
        else
            if t.rep then
                -- The next period starts where this one ended, not at the frame time (frames come late: the period
                -- would drift). A frame later than a whole period skips the missed ones: one call per frame.
                t.due = t.due + (math.floor((now - t.due) / t.interval) + 1) * t.interval
            else
                timers[id] = nil
                dropRecord(t.rec)
            end
            callReporting(fn)
        end
    end
    dueScratch = due
    -- C++ elements that tick every frame, rendered or not (Timer). Dropped children with a ticking element are
    -- collected first, so a Timer that a container dropped and nothing references stops now (see `dropped` above).
    if types ~= nil and types.tick then
        if ui.__dropped then
            ui.__dropped = false
            if droppedTicking() then collectgarbage() end
        end
        callReporting(types.tick, now)
    end
    -- Iterate a snapshot: a callback may remove itself (or others), or add one, while running; the frame calls the
    -- ones there were when it started (their functions: one removed meanwhile still runs this frame). No limit on how
    -- many there are (a loop, not table.unpack).
    if frameCallbacks[1] ~= nil then
        local snapshot = frameScratch or {}
        frameScratch = nil
        for i = 1, liveFns(frameCallbacks, snapshot) do
            local fn = snapshot[i]
            snapshot[i] = nil
            callReporting(fn, now)
        end
        frameScratch = snapshot
    end
    local nextDue
    for _, t in pairs(timers) do
        -- A NaN due time never comes (and math.max(0, NaN) is 0: a frame every iteration); the checks above keep
        -- it out, this keeps it from spinning the loop if one gets in anyway.
        if t.due == t.due and (not nextDue or t.due < nextDue) then nextDue = t.due end
    end
    return nextDue and math.max(0, nextDue - now) or nil
end

-- Snackbar: one app-wide instance, rendered by the engine above everything.
local snack = ui.element("Snackbar") { shownAt = -1 }
ui.__overlays = { snack }

--- Shows a brief message at the bottom of the window.
---   ui.snackbar("Item removed", { action = "Undo", onAction = fn, duration = 4000, closable = false,
---               body = "More text below the message", intent = "info" })
function ui.snackbar(text, opts)
    opts = opts or {}
    snack.text = text
    snack.body = opts.body or ""
    snack.intent = opts.intent or "info"
    snack.actionText = opts.action or ""
    snack.onAction = opts.onAction and function() opts.onAction() end or nil
    snack.duration = opts.duration or 4000
    snack.closable = opts.closable or false
    snack.shownAt = native.time()
end

-- Logging goes through spdlog on the C++ side. A message at a level that's off isn't built: no string.format, and
-- no __tostring of the arguments (a log.debug in a binding costs a call and a check when debug is off).
local logEnabled = native.logEnabled or function() return true end -- (a stub native without it logs everything)
local function logAt(level)
    return function(fmt, ...)
        if not logEnabled(level) then return end
        local msg = select("#", ...) > 0 and string.format(fmt, ...) or tostring(fmt)
        native.log(level, msg)
    end
end
ui.log = { trace = logAt("trace"), debug = logAt("debug"), info = logAt("info"),
           warn = logAt("warn"), error = logAt("error"),
           --- enabled(level) -> whether log[level] logs, for a message that costs something to gather.
           enabled = logEnabled }

--- print() in UI scripts logs at info level.
function ui.print(...)
    if not logEnabled("info") then return end
    local parts = {}
    for i = 1, select("#", ...) do parts[i] = tostring((select(i, ...))) end
    native.log("info", table.concat(parts, "\t"))
end

ui.time = native.time
ui.deltaTime = native.deltaTime
ui.fps = native.fps
ui.isDark = native.isDark
ui.isHighContrast = native.isHighContrast
ui.isReducedMotion = native.isReducedMotion
ui.skins = native.skins -- skins() -> { "fluent", "material", ... }: the names `theme { design = ... }` accepts
ui.iconPacks = native.iconPacks -- iconPacks() -> { "material", "fluent", ... }: the linked icon packs, in order
ui.hasIcon = native.hasIcon -- hasIcon(name) -> whether a linked pack draws `name` ("home", "fluent:dismiss")
ui.imguiVersion = native.imguiVersion
ui.renderer = native.renderer -- renderer() -> { api, backend, version?, device?, requested, fallback } | nil
ui.quit = native.quit
--- Reloads the script before the next frame. ui.reload{ fresh = true }: its states start from their initial values
--- instead of carrying the current ones over.
function ui.reload(opts)
    if opts ~= nil then
        if type(opts) ~= "table" then error("reload: an options table expected, got " .. type(opts), 2) end
        if opts.fresh then requestFreshReload() end
    end
    native.reload()
end
ui.setTitle = native.setTitle
ui.openUrl = native.openUrl                 -- openUrl(url) -> whether the system took it
ui.textSize = native.textSize

-- Scaling: sizes are in dp; dp -> pixels = monitor content scale * user zoom.
ui.zoom = native.zoom                       -- zoom() -> current (or pending) zoom factor
ui.setZoom = native.setZoom                 -- setZoom(z), clamped to 0.5..3, applied next frame
ui.dpiScale = native.dpiScale               -- dpiScale() -> effective dp -> pixel factor
ui.contentScale = native.contentScale       -- contentScale() -> monitor content scale
ui.zoomBy = native.zoomBy                   -- zoomBy(steps): that many presets up, or down when negative

-- Culling: containers skip the children out of view (only their cached size is laid out). On by default.
ui.setCulling = native.setCulling           -- setCulling(false) renders every child, for debugging and comparison
ui.culling = native.culling                 -- culling() -> whether it's on

-- Window size (dp) and Material 3 window size classes.
ui.windowSize = native.windowSize           -- windowSize() -> w, h of the window in dp (pixels / dpiScale())
ui.safeArea = native.safeArea               -- safeArea() -> {top, right, bottom, left}: the system bars' insets in dp
ui.keyboardInset = native.keyboardInset     -- keyboardInset() -> dp the on-screen keyboard reaches over the bottom edge
ui.sizeClass = native.sizeClass             -- sizeClass() -> "compact" | "medium" | "expanded" | "large" | "extraLarge"
ui.sizeClassFor = native.sizeClassFor       -- sizeClassFor(widthDp) -> name
ui.setWindowSize = native.setWindowSize     -- setWindowSize(w, h) in dp (times the content scale), after this frame

-- Runtime permissions (camera, microphone, location, notifications, photos, contacts, bluetooth, internet, or a full
-- "android.permission.X"): a name native doesn't know, or one the app didn't declare (imlui_add_app's PERMISSIONS),
-- raises at the caller's line.
--- permission(name) -> "granted" | "prompt" | "denied" | "blocked" | "limited". Cached: a binding may read it.
function ui.permission(name)
    local status, err = native.permission(name)
    if status == nil then error(err, 2) end
    return status
end
--- requestPermission(name) -> future of the new status, after the system's dialog (one at a time).
function ui.requestPermission(name)
    local f, err = native.requestPermission(name)
    if f == nil then error(err, 2) end
    return f
end
--- openAppSettings(name?) -> bool: the system settings page where the user grants a permission.
function ui.openAppSettings(name)
    local opened, err = native.openAppSettings(name)
    if opened == nil then error(err, 2) end
    return opened
end

-- Key chords as the user presses them where the app runs, for hint lines and help screens. Raise at the caller's line
-- for a chord they can't read.
--- keyLabel(keys) -> string: "Ctrl+S", "?" for "Shift+Slash"; "r" for "R" in a terminal, "⌘S" for "Cmd+S" on a Mac.
function ui.keyLabel(keys)
    local ok, label = pcall(native.keyLabel, keys)
    if not ok then error(label, 2) end
    return label
end
--- keyParts(keys) -> { "Ctrl", "S" }: keyLabel()'s keys apart, one keycap each.
function ui.keyParts(keys)
    local ok, parts = pcall(native.keyParts, keys)
    if not ok then error(parts, 2) end
    return parts
end

-- The clipboard, text only.
ui.clipboardText = native.clipboardText       -- clipboardText() -> its text, "" when it has none
ui.hasClipboardText = native.hasClipboardText -- hasClipboardText() -> bool, without reading it: a binding may ask
--- setClipboardText(text) -> bool: false when the system refuses. Raises for something else than a string.
function ui.setClipboardText(text)
    local ok, err = native.setClipboardText(text)
    if ok == nil then error(err, 2) end
    return ok
end

-- The platform: the OS this build runs on, fixed for the life of the process, so a script reads it while it builds
-- its UI (a plain `if`, nothing re-checked each frame). A plain field: a test sets it to build another platform's UI.
-- isPlatform and byPlatform read it when called.
ui.PLATFORMS = { windows = "desktop", macos = "desktop", linux = "desktop", android = "mobile", ios = "mobile",
                 web = native.mobileBrowser and native.mobileBrowser() and "mobile" or "web" }
-- "windows" | "macos" | "linux" | "android" | "ios" | "web" | "unknown" (also for a stub native without it: tests' own)
ui.platform = native.platform and native.platform() or "unknown"

-- Whether the app runs in a terminal, not in a window: one made for both lays itself out for the one it is in. A plain
-- field, like ui.platform. It starts as what the host's renderer says (native.inTerminal()), which keyLabel() and the
-- key hints follow too (false for a stub native without it: tests' own).
ui.inTerminal = native.inTerminal ~= nil and native.inTerminal() or false

-- The program's arguments, as strings (UTF-8), but imlui's own (the script's path, --lua-defs, --screenshot...); each
-- one after `--` is the script's. Empty for a shipped app started without any, on a phone and in a browser. A plain
-- field, like ui.platform: a test sets it.
ui.args = native.args or {}

--- option(name, default) -> the value of option `name` in ui.args: "--name=value", or "--name value" when the next
--- argument doesn't start with "-"; true for "--name" alone; `default` (nil) when it isn't there. `name` without the
--- dashes. The first one given wins.
function ui.option(name, default)
    if type(name) ~= "string" or name == "" then error("option: the option's name expected", 2) end
    local flag = "--" .. name
    local args = ui.args
    for i = 1, #args do
        local a = args[i]
        if a == flag then
            local nextArg = args[i + 1]
            if nextArg ~= nil and nextArg:sub(1, 1) ~= "-" then return nextArg end
            return true
        end
        if a:sub(1, #flag + 1) == flag .. "=" then return a:sub(#flag + 2) end
    end
    return default
end

--- screenshot(path) -> future: saves the window's next presented frame as a PNG at `path`, in physical pixels. The
--- future is done once the file is written, and fails with why it couldn't be. Like onFrame, inside a component
--- instance it waits only as long as the instance lives.
function ui.screenshot(path)
    if type(path) ~= "string" or path == "" then error("screenshot: a file path expected", 2) end
    if not native.screenshot then error("screenshot: this host has no window", 2) end
    local id = native.screenshot(path)
    local f = ui.future()
    local stop
    stop = ui.onFrame(function()
        local ok, err = native.screenshotResult(id)
        if ok == nil then return end
        stop()
        if ok then f:resolve(path) else f:reject(err) end
    end)
    return f
end

-- The names isPlatform and byPlatform take: the platforms and their groups (and for byPlatform, `default`).
local PLATFORM_NAMES = { desktop = true, mobile = true }
for name in pairs(ui.PLATFORMS) do PLATFORM_NAMES[name] = true end

local function checkPlatformName(fn, name)
    if not PLATFORM_NAMES[name] then
        error(fn .. ": unknown platform " .. string.format("%q", tostring(name))
              .. " (windows, macos, linux, android, ios, web, desktop or mobile)", 3)
    end
end

--- isPlatform(...) -> whether ui.platform is one of the names given, or in one of the groups (desktop, mobile).
function ui.isPlatform(...)
    local n = select("#", ...)
    if n == 0 then error("isPlatform: at least one platform name expected", 2) end
    local p = ui.platform
    local group = ui.PLATFORMS[p]
    for i = 1, n do
        local name = select(i, ...)
        checkPlatformName("isPlatform", name)
        if name == p or name == group then return true end
    end
    return false
end

--- byPlatform { windows = A, macos = B, desktop = C, default = D } -> the value for ui.platform: its own key, else
--- its group's (desktop, mobile), else `default`, else nil. `false` counts as a value (nothing, for a child). The
--- value is returned as it is: a function stays a function (a binding, for a prop).
function ui.byPlatform(t)
    if type(t) ~= "table" then error("byPlatform: a table of values by platform expected, got " .. type(t), 2) end
    for k in pairs(t) do
        if k ~= "default" and not PLATFORM_NAMES[k] then
            error("byPlatform: unknown key " .. string.format("%q", tostring(k))
                  .. " (windows, macos, linux, android, ios, web, desktop, mobile or default)", 2)
        end
    end
    local p = ui.platform
    local v = t[p]
    if v ~= nil then return v end
    local group = ui.PLATFORMS[p]
    if group then
        v = t[group]
        if v ~= nil then return v end
    end
    return t.default
end

-- The window's caption actions and state, for an app that draws its own title bar (ApplicationWindow { titleBar = false },
-- TitleBar): minimize, maximize and restore apply after this frame; close quits as the OS's close button does.
ui.minimizeWindow = native.minimizeWindow
ui.maximizeWindow = native.maximizeWindow
ui.restoreWindow = native.restoreWindow
ui.toggleMaximizeWindow = native.toggleMaximizeWindow -- maximize, or restore when maximized
ui.closeWindow = native.closeWindow
ui.windowMaximized = native.windowMaximized -- windowMaximized() -> bool, as the frame began
ui.windowFocused = native.windowFocused     -- windowFocused() -> bool: the window is the active one
-- Fullscreen fills the monitor without a mode change (after this frame); exiting puts the window back as it was.
ui.setFullscreen = native.setFullscreen       -- setFullscreen(on)
ui.toggleFullscreen = native.toggleFullscreen -- enter, or exit when fullscreen
ui.windowFullscreen = native.windowFullscreen -- windowFullscreen() -> bool, as the frame began
ui.windowNormalSize = native.windowNormalSize -- windowNormalSize() -> w, h: what a restore returns to (dp at 100 %)
