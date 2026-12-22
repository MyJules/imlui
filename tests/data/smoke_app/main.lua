-- The smoke app: run by imlui_smoke_host (tests/smoke_host/main.cpp) from its embedded data alone (the smoke CTest,
-- tests/smoke_run.cmake), and from its source folders, its embedded data and a .pak by smoke.modes
-- (tests/smoke_modes.cmake), which compares what each run prints. It touches what a shipped app needs: the
-- library's Lua and fonts, an icon, components (Tile.lua, widgets/Label.lua in a nested folder), resource reads, an
-- image from a second manifest group, and a C++ type the host registers (Probe).
local Tile = require "Tile"
local Label = require "widgets.Label"

local s = state { clicks = 0 }

theme { seed = "#006A6A", dark = true }

local source = ui.resource.read("Tile.lua")
assert(source and source:find("component", 1, true), "app:/Tile.lua isn't readable")

-- What the app sees of its resources, as `summary:` lines that smoke.modes compares across the runs: each name with
-- the size read (or "missing"), whether it exists, and whether it must. A file the manifest selects is served in
-- every mode, one it doesn't select in none, whatever lies on disk; names are case-sensitive in every mode.
local expected = {
    { "resources.lua", true },              -- the manifest, listed in its own `files`
    { "data/notes.txt", true },             -- listed in `files`, in a folder
    { "widgets/Label.lua", true },          -- matched by `include` in a nested folder
    { "images/rgba_4x2.png", true },        -- the second group, from another folder
    { "hidden.txt", false },                -- on disk, not selected
    { "data/unlisted.txt", false },         -- on disk next to a listed file, not selected
    { "scratch/draft.lua", false },         -- matched by `include`, removed by `exclude`
    { "scratch", false },                   -- a folder holding no selected file
    { "data/Notes.txt", false },            -- a listed file, spelled with another case
    { "images/smoke_app/main.lua", false }, -- the image group's folder holds the app, but selects only the image
}
for _, e in ipairs(expected) do
    local name, shipped = e[1], e[2]
    local text = ui.resource.read(name)
    local exists = ui.resource.exists(name)
    print(("summary: lua %s read=%s exists=%s"):format(name, text and #text or "missing", tostring(exists)))
    assert(exists == shipped, ("app:/%s: exists() is %s, expected %s"):format(name, tostring(exists), tostring(shipped)))
end
local manifest = ui.resource.read("resources.lua")
assert(manifest and manifest:find("prefix = \"app\"", 1, true), "app:/resources.lua isn't the manifest")

-- IMLUI_SMOKE_TITLE_BAR=0 (smoke.no_title_bar.*, and by hand): the window without the system title bar, the app's own
-- TitleBar at the top instead. Otherwise the layout stays as smoke.modes compares it.
local ownTitleBar = os.getenv("IMLUI_SMOKE_TITLE_BAR") == "0"

-- IMLUI_SMOKE_NO_TICK=1 (smoke.no_tick): the script clears ui.__tick, which the engine reads once the script has run:
-- the engine then calls no tick, instead of calling nil and reporting an error on every frame.
if os.getenv("IMLUI_SMOKE_NO_TICK") == "1" then ui.__tick = nil end

-- When the loop ends (IMLUI_EXIT_AFTER_FRAMES): the size a restore returns to, the root's 480 x 360 (with
-- IMLUI_SMOKE_PERSIST, the saved one), and the renderer
-- the window runs on (smoke_run.cmake checks these lines).
onQuit(function()
    log.info("smoke: quit at %dx%d", window.normalWidth, window.normalHeight)
    local r = renderer()
    if r == nil then return log.error("smoke: renderer() is nil at quit (no window?)") end
    log.info("smoke: renderer %s %s, requested %s%s (%s, %s)", r.api, r.backend, r.requested,
             r.fallback and ", fallback" or "", r.device or "no device", r.version or "no version")
end)

-- The program's arguments (smoke.screenshot, tests/screenshot_run.cmake): logged, and `--lua-screenshot <png>` saves the
-- first frame from the script while the command line's --screenshot waits for the UI to settle.
if #args > 0 then
    log.info("smoke: args [%s]", table.concat(args, "|"))
    local shot = option("lua-screenshot")
    if type(shot) == "string" then
        screenshot(shot):next(function(path) log.info("smoke: lua screenshot saved to %s", path) end,
                              function(err) log.error("smoke: lua screenshot failed: %s", err) end)
    end
end

-- IMLUI_SMOKE_LIFECYCLE=1 (smoke.lifecycle): a phone's lifecycle, simulated through SDL's event watch as the OS would
-- send it (native.injectLifecycle). The app goes to the background on its second frame while it asks for a frame on
-- every one (as an animation does), gets a low-memory warning there and comes back 300 ms later: no frame may be
-- rendered in between, and one must follow (smoke_run.cmake checks the lines).
if os.getenv("IMLUI_SMOKE_LIFECYCLE") == "1" then
    local frames, atBackground = 0, nil
    onFrame(function()
        frames = frames + 1
        ui.requestFrame()
        if frames == 2 then native.injectLifecycle("background") end
        if atBackground and frames == atBackground + 1 then log.info("smoke: rendered again after the foreground") end
    end)
    onBackground(function()
        atBackground = frames
        native.injectLifecycle("lowMemory", 100)
        native.injectLifecycle("foreground", 300)
    end)
    onLowMemory(function() log.info("smoke: low memory, %d frames in the background", frames - atBackground) end)
    onForeground(function() log.info("smoke: foreground, %d frames in the background", frames - atBackground) end)
end

-- IMLUI_SMOKE_MINIMIZED=1 (smoke.minimized): the app minimizes its window on its third frame while it asks for a frame
-- on every one (as an animation does). Once the window is minimized, no frame may be laid out (`renders` counts the
-- readings of the root's `title`, a binding every frame reads, whatever is in view) while timers and onFrame still run; then it restores the window, must be
-- rendered again, and closes (smoke_run.cmake checks the lines; the run has no frame limit).
local minimizedTitle
if os.getenv("IMLUI_SMOKE_MINIMIZED") == "1" then
    local frames, renders, restored = 0, 0, nil
    minimizedTitle = function() renders = renders + 1; return "imlui smoke test" end
    onFrame(function()
        frames = frames + 1
        ui.requestFrame()
        if frames == 3 then
            window:minimize()
            -- The OS minimizes it a moment later: counted from 500 ms on, for a second.
            setTimeout(function()
                local renderedAt, tickedAt, fired = renders, frames, 0
                local timer = setInterval(function() fired = fired + 1 end, 100)
                setTimeout(function()
                    clearTimer(timer)
                    log.info("smoke: minimized, %d frames rendered, timers %s, onFrame %s", renders - renderedAt,
                        fired >= 5 and "ran" or ("ran " .. fired .. " times"), frames > tickedAt and "ran" or "didn't run")
                    restored = renders
                    window:restore()
                end, 1000)
            end, 500)
        end
        if restored and renders > restored + 2 then
            restored = nil
            log.info("smoke: rendered again after the restore")
            window:close()
        end
    end)
end

-- IMLUI_SMOKE_DEVICE_LOSS (smoke.device_*): the graphics device goes after a few frames, while the app draws one frame
-- after another. `removed`: for real, by the host (smoke_host/main.cpp). `simulated`: the window starts its renderer
-- again as after a real loss; `retry`: twice without success first; `gone`: never with success, and the app must quit.
-- A floating window dragged out of the app's is there too (a secondary viewport). The last line says what is drawn at
-- the end: an image decoded again, as its pixels went with the device.
local deviceLoss = os.getenv("IMLUI_SMOKE_DEVICE_LOSS")
local picture = Image { source = "images/rgba_4x2.png", width = 64, height = 32 }
if deviceLoss then
    local frames = 0
    local failures = ({ simulated = 0, retry = 2, gone = 1000 })[deviceLoss]
    onFrame(function()
        frames = frames + 1
        ui.requestFrame()
        if frames == 10 then
            log.info("smoke: image %s before the loss", picture.status)
            if failures then native.injectDeviceLoss(failures) end
        end
    end)
    onQuit(function()
        log.info("smoke: image %s at the end, %s frames", picture.status, frames > 10 and "more" or "no more")
    end)
end

---@type ApplicationWindowProps
local root = {
    title = "imlui smoke test", width = 480, height = 360,
    titleBar = not ownTitleBar,
    maximized = os.getenv("IMLUI_SMOKE_MAXIMIZED") == "1", -- smoke.maximized: onQuit still logs 480x360
    Column {
        padding = ownTitleBar and 24 or nil,
        spacing = 12,
        Text { text = "Smoke test", style = "headlineSmall" },
        Row {
            spacing = 8,
            Tile("Clicks", function() return tostring(s.clicks) end),
            Tile("Frame rate", function() return ("%.0f fps"):format(fps()) end),
        },
        Label(ui.resource.read("data/notes.txt")),
        Button { text = "Click", icon = "check", onClicked = function() s.clicks = s.clicks + 1 end },
        picture,
        Probe {},
    },
}
if minimizedTitle then root.title = minimizedTitle end
if deviceLoss then
    root.viewports = true
    table.insert(root, Window { title = "Outside", x = 520, y = 40, width = 200, height = 160,
                                Image { source = "images/rgba_4x2.png", width = 64, height = 32 } })
end
-- IMLUI_SMOKE_PERSIST=1 (smoke.persist): the window as the last run left it, from the file smoke_run.cmake wrote into
-- IMLUI_STORAGE_DIR: onQuit logs that size.
if os.getenv("IMLUI_SMOKE_PERSIST") == "1" then
    ui.app { app = "imlui smoke" }
    root.persist = true
end
if ownTitleBar then
    root.padding = 0
    table.insert(root, 1, TitleBar {
        Icon { "science", size = 18 },
        Text { text = "imlui smoke test", style = "bodyMedium" },
        Spacer { width = "fill" },
        IconButton { icon = "brightness_6", tooltip = "Not a drag area: a button" },
    })
end
return ApplicationWindow(root)
