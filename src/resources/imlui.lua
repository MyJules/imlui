--[[
  imlui — declarative, QML-like UI description in Lua, rendered by C++ with
  Dear ImGui, in the look of a design: Material 3, Fluent 2, the terminal's
  characters or the app's own.

  A UI script runs in an environment where every element type is a global
  constructor, and returns the root element:

      local s = state { count = 0 }

      return ApplicationWindow {
          title = "Counter",
          Column {
              spacing = 12,
              Text { text = function() return "Clicked " .. s.count .. " times" end,
                     style = "headlineSmall" },
              Button { text = "Click me", onClicked = function() s.count = s.count + 1 end },
          },
      }

  Properties
    plain value      text = "Hello"
    binding          text = function(self) return ... end   -- re-evaluated every frame
    two-way binding  value = bind(s, "volume")              -- widget edits write s.volume

  Signals are on* handlers called as handler(self, ...):
    onClicked(self)  onCheckedChanged(self, checked)  onValueChanged(self, value)
    onTextChanged(self, text)  onAccepted(self, text)  onCurrentIndexChanged(self, index)
  connect(element, "onClicked", fn) adds more listeners (see ui.connect).

  Indices (currentIndex, currentRow, ...) are 1-based, like everything in Lua.
]]

local native = require("imlui.native")

-- Where a walk over an element's positional children ends, the renderer's too: the largest positive integer key, so a
-- nil among them (a variable not set yet, `show and X or nil`) is skipped. Not `#t` nor rawlen, whose border for a
-- table with holes is Lua's choice (5.5: `#{ a, nil, b, c }` is 1), nor ipairs, which stops at the first hole. The
-- fallback serves a stand-in `imlui.native` (tests).
local lastIndex = native.lastIndex or function(t)
    local n = 0
    for k in next, t do
        if math.type(k) == "integer" and k > n then n = k end
    end
    return n
end

-- The whole debug library, for the DSL itself (debug.getinfo, getregistry, setupvalue). Scripts get it too only in a
-- dev build (IMLUI_DEV_PATHS=ON); a shipped one leaves them debug.traceback alone (also as require("debug")), so a
-- script can't reach the registry, upvalues or metatables the DSL and C++ keep from it. This local is out of their
-- reach: only the debug library could read it. `fullDebug` is absent from a stand-in `imlui.native` (tests): full.
-- A shipped build also loads text chunks only: load, loadfile and dofile refuse precompiled (binary) ones, whatever
-- mode they're asked for. Lua doesn't verify bytecode, so a crafted binary chunk could read and write memory past the
-- restriction above (require already loads text only: see imlui.lua.resources).
local debug = debug
if native.fullDebug == false then
    local scriptDebug = { traceback = debug.traceback }
    _G.debug = scriptDebug
    package.loaded.debug = scriptDebug

    local rawLoad, rawLoadfile = load, loadfile
    -- `...` is the environment, passed on only when given: load(chunk, name, mode, nil) sets _ENV to nil.
    _G.load = function(chunk, name, _, ...) return rawLoad(chunk, name, "t", ...) end
    _G.loadfile = function(name, _, ...) return rawLoadfile(name, "t", ...) end
    _G.dofile = function(name)
        local fn, err = rawLoadfile(name, "t")
        if fn == nil then error(err, 0) end -- like dofile: the message as it is
        return fn()
    end
end

-- C++ types registered with Engine::registerType<T>() (absent when the library runs without an engine).
local typesOk, types = pcall(require, "imlui.types")
if not typesOk then types = nil end

-- Two tables. `publicUi` is imlui's namespace, the `ui` scripts see (docs/lua-api.md, "Names"): a plain table, so a
-- script's `ui.Text` is a read of tables only, as is a free name's lookup. `ui` here, which the parts get and
-- require("imlui") returns, holds the DSL's internals (the members named `__...`: ui.__load, ui.__tick, ...) and
-- reads everything else from publicUi (__index, a table). Writing a member that isn't an internal goes to publicUi
-- (__newindex: a function, run for writes only, never for reads); writing an internal stays here, out of scripts'
-- sight. The engine and the testing kit read the internals from require("imlui").
local publicUi = {}
local ui = setmetatable({}, {
    __index = publicUi,
    __newindex = function(t, k, v)
        if type(k) == "string" and k:sub(1, 2) == "__" then rawset(t, k, v) else publicUi[k] = v end
    end,
})
ui.native = native

-------------------------------------------------------------------------------
-- The parts
-------------------------------------------------------------------------------

-- The rest of the DSL is in parts, imlui:/imlui/_dsl/<name>.lua (src/resources/imlui/_dsl/), run in this order, each
-- one once, using what the parts before it made:
--   elements    element ids and their scopes, the records that hold callbacks, error reports, parent links, bulk
--               builds, the element constructors (ui.element, the built-in types, ui.component)
--   state       ui.state, watch, bind, the states carried over a hot reload; connect and the dispatch of signals;
--               timers, onFrame, requestFrame, rectOf
--   presence    the children containers drop (collected at the next tick), enter and exit of their children
--   containers  Repeater, ListView, If, Loader, Responsive
--   async       futures, async/await, all/race/timeout/sleep, the coroutine library's scope-keeping functions
--   frame       ui.__tick, the snackbar, logging, the native functions ui passes on
--   scripts     the theme, the environment of UI scripts, ui.resource, ui.storage, ui.__load, ui.__memory
--   language    tr, language, setLanguage, languages: the app's translations
-- Then each linked feature's part (below).
-- A part is a chunk run with (ui, dsl). `dsl` is what the parts share: native, the whole debug library (`debug`
-- above), types, lastIndex, and what each part adds for the ones after it (its functions and tables). A part takes
-- what it uses from `dsl` into locals when it runs, so its functions reach them as upvalues, as in one file: nothing
-- reads `dsl` later. A local that a part rebinds (the scope stack in use, the pinned ids, the unhandled rejections)
-- is read by the others through the part's functions or a table that holds it (scopeStack[1]).
-- The parts are found as require finds a module (package.searchers: `imlui._dsl.elements` is
-- imlui:/imlui/_dsl/elements.lua, and loading one marks it for hot reload like this file), but not loaded through
-- require: package.loaded holds none of them, so a script can't reach the DSL's internals with require, and each Lua
-- state (a hot reload makes a new one) runs them anew.
local dsl = { native = native, debug = debug, types = types, lastIndex = lastIndex, publicUi = publicUi }

local function runModule(module)
    local tried = {}
    for _, searcher in ipairs(package.searchers) do
        local loader, data = searcher(module)
        if type(loader) == "function" then return loader(ui, dsl, data) end
        if type(loader) == "string" then tried[#tried + 1] = loader end
    end
    error(("module '%s' not found:%s"):format(module, table.concat(tried)), 2)
end

dsl.runModule = runModule -- for a feature whose part is in several files

local function runPart(name) return runModule("imlui._dsl." .. name) end

runPart("elements")
runPart("state")
runPart("presence")
runPart("containers")
runPart("async")
runPart("frame")
runPart("scripts")
runPart("language")

-------------------------------------------------------------------------------
-- The optional features
-------------------------------------------------------------------------------
--  The features the program links (imlui_add_app's FEATURES; native.features(), absent from a stand-in `imlui.native`:
-- none), each with files with its part, imlui:/imlui/_features/<name>.lua, run like the core's parts (with ui and dsl,
-- after them, in the build's order) to add its functions to ui; a feature without files (C++ alone), or whose files
-- hold no part (LinkedFeature::luaPart: twemoji's are a font and its license), has none; a missing part is an error.
-- What the parts share for them: dsl.tickHooks (run by ui.__tick each frame), dsl.callbackLists (counted by
-- ui.__memory), the record functions, and for what one of them has only with another feature, which it doesn't depend on
-- (a Camera's record()): dsl.isLinked(feature) and dsl.notLinked(name, feature, level), the error of its use.
local linkedFeatures, featureParts = {}, {}
if native.features then linkedFeatures, featureParts = native.features() end
function dsl.isLinked(feature)
    for _, name in ipairs(linkedFeatures) do
        if name == feature then return true end
    end
    return false
end
local function notLinked(name, feature, level)
    error(("%s: the %s feature isn't linked in this program: add it to the program's FEATURES "
        .. "(imlui_add_app(<target> ... FEATURES %s))"):format(name, feature, feature), level + 1)
end
dsl.notLinked = notLinked
for _, name in ipairs(linkedFeatures) do
    if featureParts[name] then runModule("imlui._features." .. name) end
end

--- features() -> { name, ... }: the optional features this program links, in its build's order (a new table each call).
function ui.features() return table.move(linkedFeatures, 1, #linkedFeatures, 1, {}) end

-- The Lua names of every feature the build declared (imlui_feature's NAMES, imlui's and the app's: native.featureNames(),
-- absent from a stand-in `imlui.native`: none), so a script that uses one its program doesn't link gets an error
-- naming the feature, rather than "attempt to call a nil value". A linked feature's part has set its own names already.
local featureOf = native.featureNames and native.featureNames() or {}
-- A stub stands for a function (`notify`) or a table (`audio`): calling it, or reading or setting a field of it, raises.
-- Every unlinked name has one in ui, imlui's namespace, so `ui.DatePicker` says what to add. A name the app has made its
-- own still reaches the app's, by the scripts' lookup order (the app's names before ui: dsl.appTypes' comment): a
-- global (its C++ singletons, by registerSingleton) by itself, an element type it registered (registerType), which
-- isn't a global, through dsl.appTypes. A linked feature's element type names can't be the app's: the registry refuses
-- them; a linked feature's other names can, and the app's then hides it for the bare name (said once in a dev build).
local appTypes, stubs, featureOfName = dsl.appTypes, dsl.stubs, dsl.featureOfName
for name, feature in pairs(featureOf) do
    featureOfName[name] = feature
    if ui[name] == nil then
        stubs[name] = true
        ui[name] = setmetatable({}, {
            __call = function() notLinked(name, feature, 2) end,
            __index = function(_, k) notLinked(name .. "." .. tostring(k), feature, 2) end,
            __newindex = function(_, k) notLinked(name .. "." .. tostring(k), feature, 2) end,
        })
        if types ~= nil and types.isType(name) then appTypes[name] = true end
    end
end

return ui
