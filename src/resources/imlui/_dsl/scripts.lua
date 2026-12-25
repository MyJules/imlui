-- imlui._dsl.scripts: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- The theme, the environment UI scripts run in, ui.resource, ui.storage, script loading (require of components,
-- ui.__load) and the memory stats of the DSL's tables (ui.__memory).
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.scripts is a part of the DSL, not a module: require \"imlui\"", 2) end
local native, debug = dsl.native, dsl.debug
local weakIds, atAppLevel, appRecord, beginBulk = dsl.weakIds, dsl.atAppLevel, dsl.appRecord, dsl.beginBulk
local watchers, addWatcher, newState, stateArgs = dsl.watchers, dsl.addWatcher, dsl.newState, dsl.stateArgs
-- The tables ui.__memory counts.
local scopeStack, pinnedIds, scopeOf, ownedFns = dsl.scopeStack, dsl.pinnedIds, dsl.scopeOf, dsl.ownedFns
local stores, watchedKeys, connections = dsl.stores, dsl.watchedKeys, dsl.connections
local modelConnections, appModelHolds, scopeModelHolds = dsl.modelConnections, dsl.appModelHolds, dsl.scopeModelHolds
local timers, frameCallbacks, inherited = dsl.timers, dsl.frameCallbacks, dsl.inherited
local lifecycleCallbacks, callbackLists = dsl.lifecycleCallbacks, dsl.callbackLists
local unhandledList, tasks, coScopes = dsl.unhandledList, dsl.tasks, dsl.coScopes
local loadStateCount, uiStateOwners, reportedProps = dsl.loadStateCount, dsl.uiStateOwners, dsl.reportedProps
-- imlui's namespace, what scripts see as `ui` and their free names read: `ui` without the DSL's internals, a plain
-- table (imlui.lua).
local publicUi = dsl.publicUi

-------------------------------------------------------------------------------
-- Theme (decided entirely on the Lua side)
-------------------------------------------------------------------------------

--[[
  ui.theme {
      design    = "material",   -- the skin that draws the controls: one the build chose (SKINS) or the app registered; default: the first SKINS names
      tokens    = { controlHeight = 32, controlRadius = 4 },  -- override the design's metrics (Fluent draws with them)
      preset    = "design",     -- or "imgui-dark" | "imgui-light" | "imgui-classic"
      seed      = "#6750A4",    -- Material 3 scheme is generated from this color
      dark      = true,         -- or "system": the OS's light or dark mode, followed when it changes
      highContrast = "system",  -- the default: high contrast when the OS has it on; or true, false
      reducedMotion = "system", -- the default: no animations when the OS has them off; or true, false
      dynamicColor = true,      -- Android 12+: the scheme from the system's (wallpaper) colors; elsewhere the seed's
      spacing   = 8,            -- base spacing unit (dp)
      fontScale = 1.0,
      shape     = { extraSmall = 4, small = 8, medium = 12, large = 16, extraLarge = 28 },
      colors    = { primary = "#FF5722", surface = "#101010" },   -- override any role
      imgui     = { WindowBg = "#000000" },                      -- override raw ImGuiCol_*
      style     = { FrameRounding = 6, ItemSpacing = { 10, 6 } }, -- override raw ImGuiStyle fields
      fonts     = {                     -- resource names, full or relative to this script's folder; unset: the design's
          regular  = "app:/fonts/Inter-Regular.ttf",   -- type-scale faces
          medium   = "fonts/Inter-Medium.ttf",
          fallback = { "app:/fonts/NotoSansJP.otf" },  -- merged into every text font for missing glyphs
          mono     = "app:/fonts/JetBrainsMono.ttf",   -- any other key: a named font, Text { font = "mono" }
      },
  }
  Returns the resulting color scheme { primary = "#...", ... }.
  Color props everywhere accept a role name ("primary"), role with alpha
  ("onSurface/0.6"), a hex string, or {r, g, b, a} in 0..1.
]]

-- The full name of the resource script holding the code that called the function at stack level `level` (1: the
-- caller of callingScript), or nil when that code isn't a resource script (code loaded from a string) or Lua
-- dropped its frame (the function was tail-called; then the second result is true). Scripts loaded as resources
-- don't need this: their `ui` and free names carry their own script (see chunkEnv below); it serves code that uses
-- the plain `ui` table.
local function callingScript(level)
    local fn = debug.getinfo(level + 1, "t")
    if fn and fn.istailcall then return nil, true end
    local caller = debug.getinfo(level + 2, "S")
    local source = caller and caller.source
    if source and source:match("^@%l[%w_%-]+:/") then return source:sub(2) end
    return nil
end

-- Applies theme `t`. Relative font names resolve against the folder of `script` (a full resource name).
local function applyTheme(t, script)
    ui.__theme, ui.__themeScript = t, script
    return native.setTheme(t, script)
end

--- Called by the engine when the system colors changed (the OS's light or dark mode or high contrast, Android's dynamic
--- colors): the theme in effect is made again from its table when it follows them (dark = "system", dynamicColor = true,
--- highContrast = "system" or not given).
function ui.__systemColors()
    -- High contrast now, at the last change (a theme made for it may not be in effect yet) or in the theme in effect.
    local contrast = native.systemColors().highContrast
    local contrasted = contrast or ui.__systemContrast or native.isHighContrast()
    ui.__systemContrast = contrast
    local t = ui.__theme
    if type(t) ~= "table" then return native.refreshDefaultTheme() end
    -- No `dark` of its own: the design's default mode, which may be the OS's (a Lua design's dark = "system").
    local follows = t.dark == "system" or t.dynamicColor == true
        or (t.dark == nil and native.designFollowsSystem(type(t.design) == "string" and t.design or nil))
        or (contrasted and (t.highContrast == nil or t.highContrast == "system"))
    if follows then applyTheme(t, ui.__themeScript) end
end

--- What the OS says about the app's look: { dark = bool or nil, palettes = { accent1 = { [0] = "#RRGGBB", [10] =
--- ..., [1000] = ... }, accent2, accent3, neutral1, neutral2 } or nil (Android 12 and later), highContrast = bool or nil,
--- contrast = { window = "#RRGGBB", text, highlight, highlightText, link, disabledText } or nil (a Windows contrast
--- theme's), reducedMotion = bool or nil }.
function ui.systemColors() return native.systemColors() end

function ui.theme(t)
    return applyTheme(t, callingScript(1) or ui.__script or "app:/")
end

--- Current color scheme as { role = "#RRGGBB" }.
function ui.scheme() return native.scheme() end

--- Scheme a theme table *would* produce, without applying it.
function ui.schemeFor(t) return native.schemeFor(t) end

--[[
  ui.registerDesign("ocean", {
      base = "material",                 -- required: a registered design (a skin, or a Lua design registered before)
      label = "Ocean",                   -- what designs() lists; default: the name
      seed = "#006874", colors = { tertiary = "#7A5BA6" }, imgui = { TextSelectedBg = "primary/0.3" },
      dark = "system",                   -- the mode of a theme with no `dark`: true, false or "system"
      modes = {                          -- per mode: seed, colors, imgui, over the ones for both
          light = { colors = { surface = "#F5FAFB" } },
          dark = { seed = "#4FD8EB", colors = { surface = "#0B1416" }, imgui = { WindowBg = "surface" } },
      },
      tokens = { controlRadius = 8 }, shape = { medium = 16 }, spacing = 8,
      type = { bodyMedium = { size = 15, lineHeight = 22 }, labelLarge = { weight = "regular" } },
      fonts = { regular = "fonts/Inter-Regular.ttf" }, icons = { close = "material:close_fullscreen" },
      style = { ScrollbarRounding = 0 },
  })
  A design built on `base`, a snapshot of it (re-registering the base later changes nothing here), drawn by its
  base's skin; `theme { design = "ocean" }` picks it, the theme's own values over the design's. Registering the
  design of the theme in effect again applies the theme again. The script's designs go with it on a reload.
]]

-- Registers design `name` from table `t`. Relative font names resolve against the folder of `script`; `source` is the
-- script that registers it, nil when that isn't known (designs()' `source`). An error of the call itself (registers
-- nothing) is raised at stack level `level` of the caller.
local function registerDesign(name, t, script, level, source)
    local ok, err = native.registerDesign(name, t, script, source)
    if not ok then error(err, level + 1) end
    -- The theme in effect names it: its seed and roles were made from the design it replaces.
    local current = ui.__theme
    if type(current) == "table" and current.design == name then applyTheme(current, ui.__themeScript) end
end

function ui.registerDesign(name, t)
    local source = callingScript(1)
    registerDesign(name, t, source or ui.__script or "app:/", 2, source)
end

--- Every name `theme { design = ... }` accepts: { { name = "fluent", label = "Fluent", skin = "fluent" }, { name =
--- "ocean", label = "Ocean", base = "material", skin = "material", dark = "system", source = "app:/main.lua" }, ... },
--- sorted by name (a skin has no `base`). `dark`: the default mode, nil when none; `source`: a Lua design's script.
ui.designs = native.designs

--- The tokens a design takes (default: the theme's): the shared ones, then its skin's, each { name, kind, skin, min,
--- max, choices, doc, default = { light, dark }, value }.
function ui.tokensOf(design) return native.tokensOf(design) end

-- The theme is the app's: a themeState made in a component instance re-applies on every change also once the instance
-- is gone, so its watcher is an app record (appRecord), not one of the instance (as ui.watch's would be).
local function themeStateFor(name, init, script)
    local s = newState(init, name, "@" .. script)
    local function apply() applyTheme(ui.raw(s), script) end
    addWatcher(watchers[s], "*", appRecord(apply))
    apply()
    return s
end

--- A ui.state whose every change re-applies it as the theme. Bind switches,
--- color pickers, sliders... directly to it.
--- ui.themeState(init) or ui.themeState(name, init): carried over a hot reload like ui.state.
function ui.themeState(a, b)
    local name, init = stateArgs("themeState", a, b)
    return themeStateFor(name, init, callingScript(1) or ui.__script or "app:/")
end

--- How the app writes dates and times (the DatePicker, the Calendar, the TimePicker): dateLocale { firstDayOfWeek =
--- "monday", dateFormat = "dd.MM.yyyy", hour24 = true, months = { ... }, ... }. What the table leaves out is the OS's
--- preference, else English. dateLocale() returns the locale in effect, every field set.
ui.dateLocale = native.dateLocale

ui.color = {
    mix = native.mix,        -- mix(a, b, t)
    tone = native.tone,      -- tone(color, 0..100)  (Material tone of the color's hue)
    alpha = native.alpha,    -- alpha(color, a)
    resolve = native.color,  -- resolve("primary") -> "#RRGGBB"
}

-------------------------------------------------------------------------------
-- Script environment & loading
-------------------------------------------------------------------------------

-- Lookup order for free names inside UI scripts (docs/lua-api.md, "Names"): the globals scripts assigned, the app's
-- names (appName below: its C++ singletons and other globals, its element types named like an unlinked feature's
-- name), ui.* (everything imlui ships: the core, the linked features, the "isn't linked" stubs), Lua's own globals,
-- app-level element ids (QML style: `nameField.text`; ids in a component or delegate scope are in its `ids` table
-- instead), then any Capitalized name becomes an element constructor (so elements registered from C++ just work;
-- registered types get typed constructors). `ui` stays imlui's whatever the app names: `ui.audio` is the feature's
-- when the app has an `audio` of its own.
--
-- Those constructors are cached in a table of their own, read after the ids, never in `ui`: `ui` is read first, so a
-- constructor cached there would shadow an app id of the same name for good. An id read before its element registers
-- (a binding `Details ~= nil` that runs before a Loader builds `Card { id = "Details" }`), or after a weak id was
-- collected, would stay a constructor (`Details.text` then fails), and ui.checkId would report the id as colliding
-- with "ui member 'ui.Details'". Cached here, the id wins as soon as it exists.
local implicitCtors = {}

-- The implicit constructor for free name `k`, past the ids: one for any Capitalized name, else nil.
local function implicitCtor(k)
    local v = implicitCtors[k]
    if v ~= nil then return v end
    if type(k) == "string" and k:match("^%u") then
        v = ui.element(k)
        implicitCtors[k] = v
        return v
    end
    return nil
end

-- Lua's own globals (5.5's base library and its libraries): in _G, but not the app's, so they come after ui (whose
-- `print` is the log's). Every other global is the app's: the engine sets none but the app's singletons
-- (registerSingleton), so a singleton registered in a running state is the app's too, with no list to keep.
local LUA_GLOBALS = {}
for name in ([[_G _VERSION assert collectgarbage dofile error getmetatable ipairs load loadfile next pairs pcall print
    rawequal rawget rawlen rawset require select setmetatable tonumber tostring type warn xpcall coroutine debug io
    math os package string table utf8]]):gmatch("%S+") do
    LUA_GLOBALS[name] = true
end

-- The app's element types that imlui.lua found under an unlinked feature's name (DatePicker without the calendar):
-- types aren't globals, so their names are listed here to come before the feature's stub in ui. imlui.lua fills it,
-- with `stubs` (the names whose ui member is an "isn't linked" stub) and `featureOfName` (name -> its feature, for
-- the warning below).
local appTypes, stubs, featureOfName = {}, {}, {}
dsl.appTypes, dsl.stubs, dsl.featureOfName = appTypes, stubs, featureOfName

-- Whether the app hiding an imlui name is reported (a dev build: the whole debug library) and the names it was, once.
local reportShadows = native.fullDebug ~= false
local shadowChecked = {}

-- An app's name hides imlui's of the same name for the bare name, not for `ui.<name>`: said once, in a dev build.
local function noteShadow(k)
    shadowChecked[k] = true
    if not reportShadows or stubs[k] or rawget(publicUi, k) == nil then return end
    local feature = featureOfName[k]
    local whose = feature and ("imlui's %s (the %s feature)"):format(k, feature) or ("imlui's ui.%s"):format(k)
    native.log("warn", ("%s (the app's) hides %s: scripts reach imlui's as ui.%s"):format(k, whose, k))
end

-- The app's value for free name `k`, or nil: a global that isn't Lua's own, or the constructor of an app type that
-- an unlinked feature's stub would hide.
local function appName(k)
    local v = rawget(_G, k)
    if v ~= nil then
        if LUA_GLOBALS[k] then return nil end
        if not shadowChecked[k] then noteShadow(k) end
        return v
    end
    if appTypes[k] then return implicitCtor(k) end
    return nil
end

-- The caches of the chunk environments (see chunkEnv), weak: a global a script assigns (a new key of ui.env) is
-- removed from them, so it takes precedence there as it does in ui.env.
local envCaches = setmetatable({}, { __mode = "k" })

-- Its own fields are the globals UI scripts assigned (`ui` is served by __index, so assigning it is a new key too).
ui.env = setmetatable({}, {
    __index = function(_, k)
        if k == "ui" then return ui end
        local v = appName(k)
        if v ~= nil then return v end
        v = rawget(publicUi, k)
        if v ~= nil then return v end
        v = _G[k]
        if v ~= nil then return v end
        v = ui.ids[k]
        if v ~= nil then return v end
        return implicitCtor(k)
    end,
    __newindex = function(env, k, v)
        rawset(env, k, v)
        for cache in pairs(envCaches) do rawset(cache, k, nil) end
    end,
})

-------------------------------------------------------------------------------
-- Resources
-------------------------------------------------------------------------------

-- Scripts and data are resources named `prefix:/path` (`app:/main.lua`, `imlui:/imlui.lua`), served by the
-- engine's mounts. The native library is absent when the library runs without an engine.
local resourceOk, resource = pcall(require, "imlui.resource")
if not resourceOk then resource = nil end

local function needResources()
    if resource == nil then error("ui.resource: no resource system (the library runs without an engine)", 3) end
end

-- `name` resolved against the folder of resource `script`. Errors at the caller of the ui.resource function calling
-- this. Stack: 1 = resolveIn, 2 = the ui.resource function, 3 = its caller.
local function resolveIn(script, name)
    if type(name) ~= "string" then error("resource name must be a string, got " .. type(name), 3) end
    local full, err = resource.resolve(script, name)
    if not full then error(err, 3) end
    return full
end

-- The script the plain ui.resource functions resolve `name` against: the one holding the code that called them, or
-- the main script when that code isn't a resource script (code loaded from a string). Stack: 1 = this, 2 = the
-- ui.resource function, 3 = its caller.
local function callerScript(name)
    local script, tail = callingScript(2)
    if tail and type(name) == "string" and not name:match("^%a[%w_%-]*:") then
        -- `return ui.resource.read("x")` in code that uses the plain `ui` (require("imlui")): Lua dropped the
        -- caller's frame, so its script is unknown. A resource script's own `ui` doesn't have this problem.
        error("ui.resource: a relative name in a tail call (`return ui.resource.f(name)`) can't be resolved in " ..
              "code that isn't a resource script; use a full name or wrap the call in parentheses", 3)
    end
    return script or ui.__script or "app:/"
end
-- For the optional features' parts, whose functions take resource names like ui.resource's (the audio feature's
-- playSound): called directly by such a function, the script its caller is in.
dsl.callerScript = callerScript

-- The ui.resource functions, resolving relative names against scriptFor(name). They call it directly, so its stack
-- level 2 is the function and 3 its caller, and keep their results in locals: a tail call would hide the caller.
local function resourceApi(scriptFor)
    local api = {}

    --- The full, normalized name of `name`.
    function api.url(name)
        needResources()
        local full = resolveIn(scriptFor(name), name)
        return full
    end

    --- The contents of resource `name` as a string, or nil and a message when there is no such file.
    function api.read(name)
        needResources()
        local full = resolveIn(scriptFor(name), name)
        local text, err = resource.read(full)
        return text, err
    end

    --- True when resource `name` is a file or a folder; for a system font (`system:/fonts/<file>`), when a theme that
    --- names it loads it in this run.
    function api.exists(name)
        needResources()
        local full = resolveIn(scriptFor(name), name)
        local found = resource.exists(full)
        return found
    end

    return api
end

--- ui.resource: files from the app's resources. Names are full (`app:/data/items.json`, `imlui:/...`) or
--- relative to the folder of the calling script (`data/items.json`, `../shared/x.lua`).
ui.resource = resourceApi(callerScript)

--- Image { source = "logo.png" }: `source` is a resource name; a relative one is resolved (in C++, at every render,
--- so bindings work too) against the folder of the script that created the Image, stored as `__base`.
local image = ui.Image
-- What the element writes back when it changes: these until then, so a script reads them at once.
local imageDefaults = { status = "loading", implicitWidth = 0, implicitHeight = 0 }
local function imageIn(props, script)
    if type(props) ~= "table" then props = { props } end
    props.__base = script
    for k, v in pairs(imageDefaults) do
        if rawget(props, k) == nil then rawset(props, k, v) end
    end
    return (image(props)) -- (not tail calls: a dev build's check of the props looks for the caller's frame)
end
function ui.Image(props)
    return (imageIn(props, callingScript(1) or ui.__script or "app:/"))
end

-------------------------------------------------------------------------------
-- Storage
-------------------------------------------------------------------------------

-- The app's own files that persist between runs (settings, layouts, recent files), in the per-user folder the OS gives
-- the app that `ApplicationWindow { org, app }` names (imlui.lua.storage). The native library is absent when the
-- library runs without an engine.
local storageOk, storage = pcall(require, "imlui.storage")
if not storageOk then storage = nil end

-- Raises, at the caller of the ui.storage function `fn` calling this, why it can't run: no storage, no app named, or
-- (when `hasName`) a bad `name`. Stack: 1 = checkStorage, 2 = the ui.storage function, 3 = its caller.
local function checkStorage(fn, hasName, name)
    if storage == nil then error("ui.storage." .. fn .. ": no storage (the library runs without an engine)", 3) end
    local problem
    if hasName then problem = storage.problem(name) else problem = storage.problem() end
    if problem then error("ui.storage." .. fn .. ": " .. problem, 3) end
end

--- ui.storage: the app's own files, kept between runs in its per-user folder (`ApplicationWindow { org, app }`).
--- Names are plain file names (`"settings.lua"`): no folders. Writes replace a file atomically. Bytes in, bytes out.
ui.storage = {}

--- The contents of `name`; nil when there is no such file; nil and a message when it can't be read.
function ui.storage.read(name)
    checkStorage("read", true, name)
    local bytes, err = storage.read(name)
    return bytes, err
end

--- Replaces the contents of `name` with `bytes` (a string), atomically. true, or false and a message.
function ui.storage.write(name, bytes)
    checkStorage("write", true, name)
    if type(bytes) ~= "string" then
        error("ui.storage.write: the contents must be a string, got " .. type(bytes), 2)
    end
    local ok, err = storage.write(name, bytes)
    return ok, err
end

--- Deletes `name`. true (also when there was none), or false and a message.
function ui.storage.remove(name)
    checkStorage("remove", true, name)
    local ok, err = storage.remove(name)
    return ok, err
end

--- Whether `name` is a file in the app's storage.
function ui.storage.exists(name)
    checkStorage("exists", true, name)
    local found = storage.exists(name)
    return found
end

--- The names of the app's stored files, sorted; nil and a message when the folder can't be read.
function ui.storage.list()
    checkStorage("list", false)
    local names, err = storage.list()
    return names, err
end

--- The storage folder as an OS path (to show the user), or nil and a message.
function ui.storage.folder()
    checkStorage("folder", false)
    local dir, err = storage.folder()
    return dir, err
end

-- The app this load named (ui.app or ApplicationWindow { org, app }): { org = string|nil, app = string }, nil until
-- then. Each load is a new Lua state, so a hot reload names its app anew.
local namedApp = nil

-- Names the app's storage: `who` ("ui.app", "ApplicationWindow") for messages, `level` the stack level of the script
-- line to blame (from this function). A second naming in one load must agree with the first.
local function nameApp(who, org, app, level)
    level = level + 1
    if app == nil then error(who .. ": `org` needs `app` (the app's name) too", level) end
    if type(app) ~= "string" then error(who .. ": `app` must be a string, got " .. type(app), level) end
    if org ~= nil and type(org) ~= "string" then error(who .. ": `org` must be a string, got " .. type(org), level) end
    if org == "" then org = nil end
    if namedApp ~= nil then
        if namedApp.org ~= org or namedApp.app ~= app then
            local function show(o, a) return o and (("org = %q, app = %q"):format(o, a)) or ("app = %q"):format(a) end
            error(("%s { %s } doesn't match the app already named { %s } (by %s): name it once, or the same"):format(
                who, show(org, app), show(namedApp.org, namedApp.app), namedApp.by), level)
        end
        return
    end
    if storage ~= nil then
        local err = storage.setApp(org, app)
        if err then error(who .. ": " .. err, level) end
    end
    namedApp = { org = org, app = app, by = who }
end

--- Names the app whose files ui.storage keeps: `ui.app { org = "MyCompany", app = "MyApp" }` (`org` optional). Call it
--- first in the entry script, before any require: ui.storage works from then on. `ApplicationWindow { org, app }` is
--- a shorthand for it; naming the app again in one load must give the same names.
function ui.app(t)
    if type(t) ~= "table" then error("ui.app: expected a table { org = ..., app = ... }, got " .. type(t), 2) end
    nameApp("ui.app", t.org, t.app, 2)
end

-- ApplicationWindow { org, app }: the shorthand for ui.app, taking effect when the window is made (code that runs
-- before it, a script's top level above `return ApplicationWindow`, can't use ui.storage unless ui.app named the app).
local applicationWindow = ui.ApplicationWindow
function ui.ApplicationWindow(props)
    props = applicationWindow(props)
    local org, app = rawget(props, "org"), rawget(props, "app")
    if org ~= nil or app ~= nil then nameApp("ApplicationWindow", org, app, 2) end
    return props
end

-------------------------------------------------------------------------------
-- Saved states
-------------------------------------------------------------------------------

-- ui.savedState(file, defaults): a ui.state whose values are kept in a storage file, as a Lua table constructor of
-- literals (`{ dark = false, size = 14 }`), the form apps write by hand: storage.decode reads it without running code.
-- A change is saved SAVE_DELAY_MS after the last one (a slider being dragged is saved once it stops), and at most
-- SAVE_MAX_DELAY_MS after the first one not saved yet (a value that never stops changing is still saved). Only
-- top-level writes are seen (as by watch); quit, the background and a reload save whatever the text says changed.
local SAVE_DELAY_MS, SAVE_MAX_DELAY_MS = 1000, 5000
-- [file] = { proxy, data, file, saved = the text the file holds (as this state writes it), timer, dirtySince,
-- writable = false when the file couldn't be read: it isn't replaced, warned = { [key] = true } }. One per file this
-- Lua state uses, for its whole life.
local savedStates = {}
local addTimer = dsl.addTimer

local LUA_KEYWORDS = {}
for word in ([[and break do else elseif end false for function global goto if in local nil not or repeat return then
    true until while]]):gmatch("%a+") do LUA_KEYWORDS[word] = true end

local function encodeString(s)
    return '"' .. s:gsub('[%c"\\]', function(c)
        if c == "\n" then return "\\n" end
        if c == '"' or c == "\\" then return "\\" .. c end
        return ("\\%03d"):format(c:byte())
    end) .. '"'
end

-- A float that reads back as the same float, and as a float (`14.0`, not `14`); nil for one that isn't finite.
local function encodeNumber(n)
    if math.type(n) == "integer" then return ("%d"):format(n) end
    if n ~= n or n == math.huge or n == -math.huge then return nil end
    local s = ("%.15g"):format(n)
    if tonumber(s) ~= n then s = ("%.17g"):format(n) end
    if not s:find("[.e]") then s = s .. ".0" end
    return s
end

-- Booleans, then numbers, then strings, each in their order: the same file for the same values.
local function keyOrder(a, b)
    local ta, tb = type(a), type(b)
    if ta ~= tb then return ta < tb end
    if ta == "boolean" then return b and not a end
    return a < b
end

local encodeValue
local function encodeKey(k, depth, path)
    if type(k) == "string" and k:match("^[%a_][%w_]*$") and not LUA_KEYWORDS[k] then return k end
    local s, why = encodeValue(k, depth, path)
    if s == nil then return nil, why end
    return "[" .. s .. "]"
end

-- The parts of table `t`: its list (1..n) by position, then its other keys, sorted. nil and why when a key or value
-- isn't plain data (see encodeValue).
local function encodeParts(t, depth, path)
    local parts, n = {}, 0
    while rawget(t, n + 1) ~= nil do
        n = n + 1
        local s, why = encodeValue(t[n], depth + 1, path)
        if s == nil then return nil, why end
        parts[n] = s
    end
    local keys = {}
    for k in next, t do
        if not (math.type(k) == "integer" and k >= 1 and k <= n) then keys[#keys + 1] = k end
    end
    table.sort(keys, keyOrder)
    for _, k in ipairs(keys) do
        local key, why = encodeKey(k, depth + 1, path)
        if key == nil then return nil, why end
        local s
        s, why = encodeValue(t[k], depth + 1, path)
        if s == nil then return nil, why end
        parts[#parts + 1] = key .. " = " .. s
    end
    return parts
end

-- `v` as a literal: a boolean, a finite number, a string, or a table of those without a metatable or a cycle, nested
-- at most storage.maxDepth deep (as deep as storage.decode reads). nil and why for anything else.
function encodeValue(v, depth, path)
    local tv = type(v)
    if tv == "boolean" then return tostring(v) end
    if tv == "string" then return encodeString(v) end
    if tv == "number" then
        local s = encodeNumber(v)
        if s == nil then return nil, "a number that isn't finite" end
        return s
    end
    if tv ~= "table" then return nil, "a " .. tv end
    if getmetatable(v) ~= nil then return nil, "a table with a metatable" end
    if path[v] then return nil, "a table that contains itself" end
    if depth >= storage.maxDepth then return nil, ("tables nested deeper than %d"):format(storage.maxDepth) end
    path[v] = true
    local parts, why = encodeParts(v, depth, path)
    path[v] = nil
    if parts == nil then return nil, why end
    if parts[1] == nil then return "{}" end
    return "{ " .. table.concat(parts, ", ") .. " }"
end

-- The file's text for the state's values now: one key a line. A value that isn't plain data is left out (warned once
-- per key).
local function encodeState(entry)
    local lines, keys = {}, {}
    for k in next, entry.data do keys[#keys + 1] = k end
    table.sort(keys, function(a, b)
        local ia, ib = math.type(a) == "integer", math.type(b) == "integer"
        if ia ~= ib then return ia end
        return keyOrder(a, b)
    end)
    for _, k in ipairs(keys) do
        local key, why = encodeKey(k, 1, {})
        local s
        if key ~= nil then s, why = encodeValue(entry.data[k], 1, {}) end
        if s ~= nil then
            lines[#lines + 1] = ("    %s = %s,\n"):format(key, s)
        elseif not entry.warned[k] then
            entry.warned[k] = true
            native.log("warn", ("savedState %q: %s isn't saved: it holds %s"):format(entry.file, tostring(k), why))
        end
    end
    return "{\n" .. table.concat(lines) .. "}\n"
end

-- Writes the state when its text differs from the file's. A write that fails is logged and tried again at the next
-- change (and at quit).
local function saveEntry(entry)
    if entry.timer ~= nil then ui.clearTimer(entry.timer) end
    entry.timer, entry.dirtySince = nil, nil
    if not entry.writable then return end
    local text = encodeState(entry)
    if text == entry.saved then return end
    local ok, err = storage.write(entry.file, text)
    if ok then
        entry.saved = text
    else
        native.log("warn", ("savedState %q: can't save it: %s"):format(entry.file, tostring(err)))
    end
end

local function saveAll()
    for _, entry in next, savedStates do saveEntry(entry) end
end

-- A change: the save waits for SAVE_DELAY_MS without one, SAVE_MAX_DELAY_MS since the first at most. An app-level
-- timer, whoever made the state.
local function scheduleSave(entry)
    local now = native.time()
    if entry.dirtySince == nil then entry.dirtySince = now end
    if entry.timer ~= nil then ui.clearTimer(entry.timer) end
    local wait = math.max(0, math.min(SAVE_DELAY_MS, SAVE_MAX_DELAY_MS - (now - entry.dirtySince) * 1000))
    entry.timer = addTimer(function()
        entry.timer = nil
        saveEntry(entry)
    end, wait, false, false)
end

-- The values `file` holds, checked against `defaults`: a key of `defaults` keeps its default when the file has none
-- or one of another type (warned); a key the file has that `defaults` doesn't is kept (a newer version of the app
-- wrote it). Returns them and whether the file may be replaced. A file that isn't a table of literals is set aside
-- as `<file>.broken` first; one that can't be read isn't replaced this run.
local function readSaved(file, defaults)
    local values = {}
    for k, v in next, defaults do values[k] = v end
    local text, readError = storage.read(file)
    if text == nil then
        if readError == nil then return values, true end
        native.log("warn", ("savedState %q: can't read it (%s): the defaults are used, and it isn't saved this run")
            :format(file, readError))
        return values, false
    end
    local saved, why = storage.decode(text)
    if type(saved) ~= "table" then
        why = why or ("it holds a %s, not a table"):format(type(saved))
        local copy = file .. ".broken"
        local kept = storage.problem(copy) == nil and storage.write(copy, text)
        native.log("warn", ("savedState %q is malformed (%s): the defaults are used, %s"):format(file, why,
            kept and ("the file was kept as %q"):format(copy) or "and it isn't saved this run (no copy could be kept)"))
        return values, kept == true
    end
    for k, v in next, saved do
        local default = defaults[k]
        if default == nil or type(v) == type(default) then
            values[k] = v
        else
            native.log("warn", ("savedState %q: %s is a %s, not a %s like its default: the default is used")
                :format(file, tostring(k), type(v), type(default)))
        end
    end
    return values, true
end

--- savedState(file, defaults) -> proxy: a ui.state whose values are kept in the app's storage file `file`
--- (ui.storage's names) between runs, starting from `defaults` the first time. Saved shortly after a change, at
--- quit, when the app goes to the background and before a hot reload. The same file again gives the same state.
function ui.savedState(file, defaults)
    if storage == nil then error("savedState: no storage (the library runs without an engine)", 2) end
    if type(file) ~= "string" then error("savedState: the file must be a storage name, got " .. type(file), 2) end
    local problem = storage.problem(file)
    if problem then error("savedState: " .. problem, 2) end
    if type(defaults) ~= "table" or stores[defaults] ~= nil then
        error("savedState: the defaults must be a plain table, got " .. type(defaults), 2)
    end
    local entry = savedStates[file]
    if entry ~= nil then return entry.proxy end
    local values, writable = readSaved(file, defaults)
    local info = debug.getinfo(2, "S")
    local proxy = newState(values, "savedState " .. file, info and info.source or "?")
    entry = { proxy = proxy, data = stores[proxy], file = file, writable = writable, warned = {} }
    entry.saved = encodeState({ data = values, file = file, warned = entry.warned })
    savedStates[file] = entry
    addWatcher(watchers[proxy], "*", appRecord(function() scheduleSave(entry) end))
    -- A hot reload carried values the file doesn't have yet.
    if encodeState(entry) ~= entry.saved then scheduleSave(entry) end
    return proxy
end

-- Quit and the background save the saved states after the app's own callbacks, which may change them.
local runQuit, runLifecycle = ui.__quit, ui.__lifecycle
function ui.__quit()
    runQuit()
    saveAll()
end
function ui.__lifecycle(event)
    runLifecycle(event)
    if event == "background" then saveAll() end
end
-- Before a hot reload (imlui.lua.carried_states' saveStates): the new state reads the files.
debug.getregistry()["imlui.saveStates"] = saveAll

-------------------------------------------------------------------------------
-- Script loading
-------------------------------------------------------------------------------

-- The optional features' functions that resolve relative names like Image (the audio feature's AudioPlayer): name ->
-- function(script) returning the function bound to `script`, which scriptUi adds to a script's `ui` with the core's.
local scriptBound = {}
dsl.scriptBound = scriptBound

-- What a script loaded as a resource sees as `ui`: publicUi (imlui's namespace: no `__...` internals), with the
-- functions that resolve relative names (ui.resource.*, Image, theme, themeState, and dsl.scriptBound's) bound to
-- `script`, so they work wherever its code runs, tail calls included. Everything else reads publicUi and writes ui
-- (which puts an internal's name aside, anything else in publicUi). Reads are a chain of tables (the empty proxy,
-- then `own`, then publicUi): no function runs for them. Returns the proxy and `own` (read it raw: its __index is
-- publicUi).
local function scriptUi(script)
    local own = setmetatable({
        resource = resourceApi(function() return script end),
        Image = function(props) return (imageIn(props, script)) end,
        theme = function(t) return applyTheme(t, script) end,
        registerDesign = function(name, t) registerDesign(name, t, script, 2, script) end,
        themeState = function(a, b)
            local name, init = stateArgs("themeState", a, b)
            return themeStateFor(name, init, script)
        end,
    }, { __index = publicUi })
    for name, bind in pairs(scriptBound) do rawset(own, name, bind(script)) end
    return setmetatable({}, { __index = own, __newindex = ui }), own
end

-- The environment of a UI script loaded as resource `script` (the entry script, components): ui.env, except that
-- `ui` and the free names of the bound functions (Image, theme, ...) come from scriptUi(script). Globals it assigns
-- go to ui.env, so they're shared between scripts as before.
--
-- Free names are looked up every frame (bindings), so the lookup is short: the environment stays empty (every
-- assignment reaches ui.env) and reads go to a cache table, then to one function that does the whole lookup in
-- order: a global a script assigned (raw in ui.env), `ui`, the app's names (appName), the bound functions (scriptUi),
-- ui, the Lua globals, the app-level ids, an implicit constructor. The cache holds only what can't change behind it:
-- `ui` and the bound functions, which only a global of the same name could shadow, and assigning one removes them
-- from every cache (ui.env's __newindex). A bound function is cached only once no app name hid it; an app that
-- registers a singleton named like one later (in a running state) is seen by the scripts loaded after. Everything
-- else is looked up again each time, so ids, ui members and globals that change are seen as before. The app's names
-- cost a lookup one raw read of _G (a miss for ui's names), the only step the order added.
local function chunkEnv(script)
    local scoped, own = scriptUi(script)
    local env = ui.env
    local cache = setmetatable({}, {
        __index = function(cache, k)
            local v = rawget(env, k) -- a global a script assigned wins, as in ui.env
            if v ~= nil then
                if k == "ui" and v == ui then return scoped end
                return v
            end
            if k == "ui" then
                rawset(cache, k, scoped)
                return scoped
            end
            v = appName(k) -- before the bound functions, which are ui's
            if v ~= nil then return v end
            v = rawget(own, k)
            if v ~= nil then
                rawset(cache, k, v)
                return v
            end
            v = rawget(publicUi, k)
            if v ~= nil then return v end
            v = _G[k]
            if v ~= nil then return v end
            v = ui.ids[k]
            if v ~= nil then return v end
            return implicitCtor(k)
        end,
    })
    envCaches[cache] = true
    return setmetatable({}, { __index = cache, __newindex = env })
end

-- `require "MyComponent"` inside a UI script loads MyComponent.lua from the entry script's folder (a resource
-- folder such as `app:/`) in its own environment (chunkEnv), like QML files as components. Modules not found there
-- are looked up in `imlui:/` by the engine's searcher, and nowhere else: registerResources removed Lua's file and C
-- searchers (no package.path, no DLLs). loadModule finds and loads it with one read (a folder named
-- `MyComponent.lua` doesn't count: `MyComponent/init.lua` is next); the environment, which depends on the name it
-- found, is set after.
table.insert(package.searchers, 2, function(name)
    if not ui.__dir or resource == nil then return nil end
    local chunk, full = resource.loadModule(name, ui.__dir)
    if chunk == nil then return full end -- the names it tried
    if chunk == false then error(full, 0) end -- the load error
    debug.setupvalue(chunk, 1, chunkEnv(full)) -- a main chunk's only upvalue is _ENV
    -- A module's top level is app level, even when a component instance requires it first.
    return function(...) return atAppLevel(chunk, ...) end, full
end)

--- Runs the UI script `name` (a full resource name such as `app:/main.lua`) in its environment (chunkEnv) and
--- returns its result. Its folder is where `require` finds components.
function ui.__load(name)
    if resource == nil then error("ui.__load: no resource system", 0) end
    ui.__script = name
    ui.ids = weakIds() -- a load starts with no ids (a hot reload makes a new Lua state anyway)
    ui.__dir = name:match("^(.*/)") or name
    local chunk, err = resource.load(name, chunkEnv(name))
    if not chunk then error(err, 0) end
    -- The page a script builds at its top level is a bulk build (see beginBulk).
    local _ <close> = beginBulk(true)
    ui.__loading = true -- a load that fails ends this Lua state
    local root = chunk()
    ui.__loading = false
    ui.__translate()
    return root
end

-- The DSL's own tables, for the memory stats (native.memoryStats, the cache registry's `lua.dsl.*` stores): the
-- entries of each, by name (`watchKeys`: the keys watched over all states). Internal: it walks every table, so the
-- stats call it once per snapshot.
function ui.__memory()
    local function count(t)
        local n = 0
        for _ in next, t do n = n + 1 end
        return n
    end
    local keys = 0
    for _, k in next, watchedKeys do keys = keys + k[1] end
    local featureCallbacks = 0 -- the features' callback lists (onNotification's, ...)
    for i = 1, #callbackLists do featureCallbacks = featureCallbacks + #callbackLists[i] end
    -- frameCallbacks is a list (addRecord's `pruneAt` is a field of it, not a callback).
    return {
        timers = count(timers), frameCallbacks = #frameCallbacks, watchers = count(watchers),
        lifecycleCallbacks = #lifecycleCallbacks.background + #lifecycleCallbacks.foreground
            + #lifecycleCallbacks.lowMemory + featureCallbacks,
        watchKeys = keys, stores = count(stores), connections = count(connections),
        modelConnections = count(modelConnections), appModelHolds = count(appModelHolds),
        scopeModelHolds = count(scopeModelHolds), inherited = count(inherited), scopeOf = count(scopeOf),
        ownedFns = count(ownedFns), unhandled = count(unhandledList()), tasks = count(tasks),
        coScopes = count(coScopes), envCaches = count(envCaches), pinned = count(pinnedIds()),
        scopes = count(scopeStack[1]), reloadStates = loadStateCount(), uiStateKeys = count(uiStateOwners),
        reportedProps = count(reportedProps),
    }
end
