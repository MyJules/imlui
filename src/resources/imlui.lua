--[[
  imlui — declarative, QML-like UI description in Lua, rendered by C++ with
  Dear ImGui and a Material 3 theme.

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
    onClicked(self)  onToggled(self, checked)  onMoved(self, value)
    onTextChanged(self, text)  onAccepted(self, text)  onActivated(self, index, text)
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

local ui = {}
ui.native = native

-------------------------------------------------------------------------------
-- Element ids and their scopes
-------------------------------------------------------------------------------

-- Element ids live in scopes. App-level ids (ui.ids) are the ones declared outside every component instance and
-- delegate; they are the free names of UI scripts (see ui.env). A component instance (ui.component) and a Repeater
-- or ListView delegate each get a scope of their own, the `ids` table passed to the function that builds them: ids
-- declared while it runs register there, are private to it and aren't free names. Every ids table is weak-valued,
-- so an id never keeps its element alive: the tree (or whatever else references the element) does.
local function weakIds() return setmetatable({}, { __mode = "v" }) end
ui.ids = weakIds()

-- The scope stack, innermost last: { ids = table, what = function() -> description }, or false for app level
-- (atAppLevel). Empty: app level too. `scopes[#scopes] or nil` is the current scope, nil at app level. Each async
-- function's coroutine has a stack of its own, swapped in while it runs (see step): a coroutine that awaits inside a
-- scope keeps it to itself, and the pops of its to-be-closed POP_SCOPEs (when it resumes, or is closed) apply to it.
-- A plain coroutine a script creates (coroutine.create, coroutine.wrap) has one too (see coResume).
local scopes = {}
-- [1] is the scope stack in use (`scopes`, swapped while an async function runs): C++ pushes an element's scope on it
-- around a call of the element's function, and pops it after, as inScope does (luaui::ElementScope).
local scopeStack = { scopes }

-- Makes `s` the scope stack in use: `scopes`, and C++'s through scopeStack[1].
local function useScopes(s)
    scopes = s
    scopeStack[1] = s
end

-- The elements registered under an id since the last ui.__tick. Ids are weak, so until then, while a script still
-- builds its tree (`Text { id = "title" }` as a statement, used by name in the root later), they're kept here.
local pinned = {}
-- ui.__tick lets them go at the start of every frame: the tree holds what it shows now.
local function unpinIds()
    if pinned[1] ~= nil then pinned = {} end
end
-- The list of them now, for the memory stats (unpinIds replaces it).
local function pinnedIds() return pinned end

-- A to-be-closed value that pops the innermost scope: `local _ <close> = POP_SCOPE` right after pushing one keeps
-- the stack right however the block is left, a component that raises included.
local POP_SCOPE = setmetatable({}, { __close = function() scopes[#scopes] = nil end })

-- Calls fn(...) with `scope` as the innermost scope (false: app level) and returns its results.
local function inScope(scope, fn, ...)
    scopes[#scopes + 1] = scope
    local _ <close> = POP_SCOPE
    return fn(...)
end

-- The scope each element was built in, for the elements built inside one (weak keys). The element's functions run
-- in it: its bindings and on* handlers called from C++ (through native.setScopeHooks: the C++ side passes those calls
-- through inScope), and the functions the Lua-side containers call (`model`, `condition`, a Loader's `item`, a
-- Responsive class: see resolve). Elements built by a handler of a component's element so register in the
-- component instance's `ids`. An element built at app level isn't here: its functions run in whatever scope is
-- active, which is app level whenever the engine calls them.
local scopeOf = setmetatable({}, { __mode = "k" })
if native.setScopeHooks then native.setScopeHooks(scopeOf, inScope, scopeStack) end

-- `fn` as a function that runs in the current scope when called later (a timer, a watcher, a future's handler): at
-- app level too, when set up there, whatever scope is active when it is called (a component's handler that changes a
-- state, or settles a future).
local function inCurrentScope(fn)
    local scope = scopes[#scopes] or false
    return function(...) return inScope(scope, fn, ...) end
end

-- Calls fn(...) at app level and returns its results: a module's top level runs there, whoever requires it first.
local function atAppLevel(fn, ...) return inScope(false, fn, ...) end

-- Callbacks that something long-lived holds (a signal listener, a watcher, a frame callback, a timer) are kept in
-- records. A record is { fn } for a callback set up at app level (fn runs the callback at app level, see appRecord).
-- One set up in a component instance or delegate scope belongs to the scope: its record is weak-valued,
-- { [2] = scope }, and its function (which runs in the scope, so holds it) is ownedFns[scope][record], an ephemeron:
-- once nothing else holds the scope (its elements are gone), the callback goes with it, and it doesn't pin the
-- elements it refers to. A delegate that a Repeater or ListView rebuilds (or trims) so leaves no callback behind.
-- Removing a callback empties its record, so a call that took the record already skips it.
local ownedFns = setmetatable({}, { __mode = "k" })
local WEAK_VALUES = { __mode = "v" }

-- The function of a record; nil once it was removed or its scope was collected.
local function listenerOf(rec)
    local fn = rec[1]
    if fn ~= nil then return fn end
    local scope = rec[2]
    local fns = scope ~= nil and ownedFns[scope] or nil
    return fns and fns[rec]
end

-- A record for callback `fn` that no scope owns: it runs at app level, whichever scope is active when it is called, and
-- stays until it is removed.
local function appRecord(fn) return { function(...) return atAppLevel(fn, ...) end } end

-- A record for callback `fn`, set up now: in the current scope, it runs there and belongs to it. At app level it runs
-- at app level (appRecord), also when it is called while a component's code runs (a handler that writes a state, or
-- that makes an app-level element emit a signal synchronously).
local function newRecord(fn)
    local scope = scopes[#scopes] or nil
    if scope == nil then return appRecord(fn) end
    local rec = setmetatable({ [2] = scope }, WEAK_VALUES)
    local fns = ownedFns[scope]
    if fns == nil then
        fns = {}
        ownedFns[scope] = fns
    end
    fns[rec] = function(...) return inScope(scope, fn, ...) end
    return rec
end

-- Empties `rec`: its callback was removed. (The scope's table would otherwise keep it until the scope goes.)
local function dropRecord(rec)
    rec[1] = nil
    local owner = rec[2]
    if owner ~= nil then
        rec[2] = nil
        local fns = ownedFns[owner]
        if fns ~= nil then fns[rec] = nil end
    end
end

-- Removes the empty records (of collected scopes) from `list`, keeping the order of the others. Returns the length.
local function pruneRecords(list)
    local n, j = #list, 0
    for i = 1, n do
        local rec = list[i]
        if listenerOf(rec) ~= nil then
            j = j + 1
            list[j] = rec
        end
    end
    for i = j + 1, n do list[i] = nil end
    return j
end

-- Appends `rec` to `list`. Each time the list has doubled since it was last pruned, the empty records go first: a
-- list whose callbacks never run (a watched key nobody writes) doesn't grow with the scopes that came and went.
local function addRecord(list, rec)
    local n = #list
    if n >= (list.pruneAt or 8) then
        n = pruneRecords(list)
        list.pruneAt = math.max(8, 2 * n)
    end
    list[n + 1] = rec
end

-- Copies the functions of the records in `list` into `into` (from index 1), in order: the callbacks there are now.
-- Prunes `list` when a record is empty. Returns how many there are.
local function liveFns(list, into)
    local n, m = #list, 0
    for i = 1, n do
        local fn = listenerOf(list[i])
        if fn ~= nil then
            m = m + 1
            into[m] = fn
        end
    end
    if m < n then pruneRecords(list) end
    return m
end

-- A new scope for one instance of `kind` built by `fn`; `what()` names it in duplicate-id reports.
local function newScope(kind, fn)
    return {
        ids = weakIds(),
        what = function()
            local info = type(fn) == "function" and debug.getinfo(fn, "S")
            if info then return ("%s (%s:%d)"):format(kind, info.short_src, info.linedefined) end
            return kind
        end,
    }
end

-- Registers element `el` under `id` in `scope` (nil: app level). The first element registered under an id keeps
-- it; another one is reported as a duplicate. The same element again is fine.
local function registerIn(scope, el, id)
    local ids = scope and scope.ids or ui.ids
    local existing = ids[id]
    if existing == el then return end
    if existing ~= nil then
        ui.reportError(("duplicate element id '%s' in %s; the first element keeps it"):format(
            tostring(id), scope and scope.what() or "the app scope"))
        return
    end
    if scope == nil then ui.checkId(id) end
    ids[id] = el
    pinned[#pinned + 1] = el
end

--- Registers `props.id` (if set) in the current scope: the innermost component instance or delegate being built,
--- or app level (ui.ids, checked with ui.checkId) outside of them. Every element constructor calls it, the Lua-side
--- containers (Repeater, ListView, If, Loader, Responsive) too.
function ui.registerId(props)
    local id = rawget(props, "id")
    if id ~= nil then registerIn(scopes[#scopes] or nil, props, id) end
end

--- Shows a script error in the error overlay (logged once; the script keeps running).
function ui.reportError(msg)
    if native.reportError then native.reportError(msg) else native.log("error", msg) end
end

-- An error value as text, for a report: tostring(err) in protected mode, so an error object whose __tostring raises (or
-- returns a non-string) is still reported, as "(error object)".
local function display(err)
    local ok, s = pcall(tostring, err)
    return ok and type(s) == "string" and s or "(error object)"
end

-- xpcall(fn, debug.traceback, ...), reporting an error (with its traceback) instead of raising it, so one failing
-- callback (a timer, a frame callback, a watcher, a future's handler) doesn't skip the others. Returns whether fn ran
-- without one.
local function callReporting(fn, ...)
    local ok, err = xpcall(fn, debug.traceback, ...)
    if not ok then ui.reportError(display(err)) end
    return ok
end

--- Reports an app-level element id that can't be referenced by name in a UI script: free names are looked up in the
--- globals scripts assigned, `ui` itself, `ui`'s members, then the Lua globals, and only then in the app-level ids
--- (see ui.env and chunkEnv), so an id like `io`, `text` or `ui` would silently resolve to the global or the ui member
--- instead. Returns false for such an id. Ids in a component or delegate scope aren't free names, so registering one
--- doesn't check it.
function ui.checkId(id)
    if type(id) ~= "string" then return true end
    local what
    if id == "ui" then
        what = "the ui table 'ui'"
    elseif ui.env ~= nil and rawget(ui.env, id) ~= nil then
        what = "script global '" .. id .. "'"
    elseif rawget(ui, id) ~= nil then
        what = "ui member 'ui." .. id .. "'"
    elseif _G[id] ~= nil then
        what = "Lua global '" .. id .. "'"
    else
        return true
    end
    ui.reportError(("element id '%s' collides with %s; it can't be referenced by name — rename it"):format(id, what))
    return false
end

-------------------------------------------------------------------------------
-- Parent links
-------------------------------------------------------------------------------

-- `element.parent` is the element that lays the element out: read-only, and weak (it never keeps the parent or the
-- element alive). It lives in one side table, `parents` [element] = parent (weak keys and values), not in the
-- element: the metatable that all elements of a type share reads it (its __index answers `parent` from the table,
-- anything else from the type's methods; see imlui.types `meta` and `parents`). Elements of a type that isn't
-- registered (or without the C++ types) share PLAIN_META. Writes to an element go straight to the table: a script
-- that assigns `parent` stores a raw field, which the C++ sync drops (and debug builds report).
local parents = types ~= nil and types.parents or setmetatable({}, { __mode = "kv" })
-- (__imlui_shared: holds no properties, so C++ property reads skip it, see luaui::Node::pushRaw.)
local PLAIN_META = { __imlui_shared = true, __index = function(t, k) if k == "parent" then return parents[t] end end }

local function isElement(v) return type(v) == "table" and type(rawget(v, "__type")) == "string" end

-- Gives element `el` the metatable its type shares, unless it has one: a registered type's (types.meta, without
-- creating the instance, which the first render or method call does), else PLAIN_META.
local function shareMeta(el)
    if getmetatable(el) ~= nil then return end
    setmetatable(el, types ~= nil and types.meta(rawget(el, "__type")) or PLAIN_META)
end

-- The parent of `el`: nil for the root, or for an element no container took yet.
local function parentOf(el) return parents[el] end

-- The element that lays out the children of `el`: `el` itself, or for an inline container (Repeater, If, Loader,
-- Responsive), which its parent splices its children into, that parent (QML's visual parent). An inline container
-- that is the root (or isn't in a tree yet) holds its children itself.
local function holder(el)
    if rawget(el, "__inline") then return parentOf(el) or el end
    return el
end

-- Element-valued props that are children too (the element renders them). The UI tests' queries walk the same
-- fields (eachChild in src/testing/resources/uitest/init.lua): keep them in step.
local CHILD_KEYS = { "otherwise", "menuBar", "header", "menu" }
local SIZE_CLASS_KEYS = { "compact", "medium", "expanded", "large", "extraLarge" }

-- Calls f(child, arg) for the children `el` holds now: positional, CHILD_KEYS, a Responsive's classes, the delegates a
-- Repeater or ListView built and the item a Loader or Responsive shows. Positional children are walked to lastIndex,
-- as the renderer does (a nil hole is skipped: the children after one would render without a parent otherwise).
local function forEachChild(el, f, arg)
    for i = 1, lastIndex(el) do
        local c = rawget(el, i)
        if isElement(c) then f(c, arg) end
    end
    for _, k in ipairs(CHILD_KEYS) do
        local c = rawget(el, k)
        if isElement(c) then f(c, arg) end
    end
    if rawget(el, "__type") == "Responsive" then
        for _, k in ipairs(SIZE_CLASS_KEYS) do
            local c = rawget(el, k)
            if isElement(c) then f(c, arg) end
        end
    end
    local list = rawget(el, "__list")
    if list then
        for _, c in ipairs(list) do
            if isElement(c) then f(c, arg) end
        end
    end
    local box = rawget(el, "__box")
    if box and isElement(box[1]) then f(box[1], arg) end
end

-- Makes `parent` the parent of element `child`, or of any value (nothing for one that isn't an element) with
-- setParent. The children of an inline container follow it: their parent is its new holder.
local setParent
local function linkChild(child, parent)
    if child == parent then return end
    shareMeta(child)
    if parents[child] == parent then return end
    parents[child] = parent
    if rawget(child, "__inline") then
        forEachChild(child, setParent, holder(child))
    end
end
setParent = function(child, parent)
    if isElement(child) then linkChild(child, parent) end
end

-- The keys that make finishElement do more than link positional children, the scope and the id: a `parent` prop to
-- drop, element-valued children, the children a container built, an inline container's holder. ui.element's
-- constructors take their shortcut only without any of them.
local NOT_PLAIN_KEYS = { "parent", "__list", "__box", "__inline" }
for _, k in ipairs(CHILD_KEYS) do NOT_PLAIN_KEYS[#NOT_PLAIN_KEYS + 1] = k end

-- The end of every constructor, once `__type` is set: the shared metatable (a `parent` prop is reported and
-- dropped), the children's parent links, the scope the element is built in (see scopeOf) and the id.
local function finishElement(props)
    if rawget(props, "parent") ~= nil then
        ui.reportError(("%s: 'parent' is read-only (the element's container sets it); the value is ignored"):format(
            tostring(rawget(props, "__type"))))
        rawset(props, "parent", nil)
    end
    shareMeta(props)
    forEachChild(props, setParent, holder(props))
    local scope = scopes[#scopes] or nil
    if scope ~= nil then scopeOf[props] = scope end
    ui.registerId(props)
    return props
end

-- Building many elements at once (a Repeater's first frame, a model that grew a lot, a script's top level that builds
-- its page) allocates mostly what stays alive: the incremental collector's steps meanwhile would only traverse the new
-- elements again and again (a cycle each time the heap doubles). So once a Repeater's call has built `GC_PAUSE_MIN`
-- delegates, or ui.__load's script `GC_PAUSE_MIN` elements, the collector pauses until the call returns, and then
-- resumes (the cycle it was in goes on as before). Few of those allocations are garbage (the bench's pages peak at the
-- same memory with or without the pause), but a build that makes a lot of it mustn't grow the heap without bound: once
-- it has doubled, and grown by `GC_PAUSE_GROWTH` at least, since the pause began, the collector resumes for the rest of
-- the call. The heap is checked at every `GC_CHECK_EVERY`-th delegate or element only, so a script's top level that
-- makes much garbage with no element built in between grows the heap until the next one (or the load's end). Only the
-- outermost call counts, and a collector a script stopped itself stays stopped.
local GC_PAUSE_MIN = 64
local GC_CHECK_EVERY = 128 -- delegates (elements) between checks of the heap size while paused
local GC_PAUSE_GROWTH = 256 * 1024 -- KiB
local bulk = false         -- a Repeater's call (or ui.__load) is building its delegates (beginBulk)
local bulkElements = false -- it counts the elements built (ui.__load) rather than delegates
local bulkBuilt = 0        -- delegates (elements) built in it
local gcLimit = nil        -- KiB: while paused, the heap size that resumes the collector
local function resumeGc()
    if gcLimit then
        gcLimit = nil
        collectgarbage("restart")
    end
end
-- A to-be-closed value that ends the bulk build and resumes the collector, however the call is left (a delegate that
-- raises included).
local BULK_END = setmetatable({}, { __close = function()
    bulk, bulkElements = false, false
    resumeGc()
end })
-- BULK_END for the outermost call, nil for a nested one. `elements`: count the elements built, not the delegates.
local function beginBulk(elements)
    if bulk then return nil end
    bulk, bulkElements, bulkBuilt = true, elements == true, 0
    return BULK_END
end
-- Counts a delegate (element) built in a bulk build: pauses the collector at the GC_PAUSE_MIN-th, and checks the bound
-- after.
local function noteBuilt()
    bulkBuilt = bulkBuilt + 1
    if gcLimit then
        if bulkBuilt % GC_CHECK_EVERY == 0 and collectgarbage("count") > gcLimit then resumeGc() end
    elseif bulkBuilt == GC_PAUSE_MIN and collectgarbage("isrunning") then
        local kb = collectgarbage("count")
        gcLimit = kb + math.max(kb, GC_PAUSE_GROWTH)
        collectgarbage("stop")
    end
end
-- Counts a delegate a container built (a Repeater's or a ListView's): in a bulk build that counts delegates, the
-- Repeater call's (beginBulk), noteBuilt.
local function noteDelegate()
    if bulk and not bulkElements then noteBuilt() end
end

-------------------------------------------------------------------------------
-- Elements
-------------------------------------------------------------------------------

--- Returns a constructor for element type `name`. Calling it with a table
--- turns that table into the element (no copy), so it keeps its identity
--- for the whole lifetime of the UI — that identity is what ImGui IDs and
--- per-element state hang off.
--- For a type registered from C++ (ui.types()), the constructor also creates
--- the C++ instance (stored as `__native`), and the element's methods become
--- callable as `element:method(...)`.
--- The constructor sets the parent links of the element's children (`child.parent`) and registers its id.
function ui.element(name)
    local typed = types ~= nil and types.isType(name)
    -- Most elements are built from a fresh table: no metatable (so its fields read raw, with no call), at most
    -- positional children, no `parent` prop. For those of a registered type the constructor does what
    -- finishElement does with less work: attach sets `__type` (the table resized once for it and `__native`) and the
    -- type's metatable, and only the positional children are walked. Same result.
    local plainPath = typed and name ~= "Responsive"
    return function(props)
        if bulkElements then noteBuilt() end
        if type(props) ~= "table" then props = { props } end
        if plainPath and getmetatable(props) == nil then
            local plain = true
            for i = 1, #NOT_PLAIN_KEYS do
                if props[NOT_PLAIN_KEYS[i]] ~= nil then
                    plain = false
                    break
                end
            end
            if plain then
                local n, id = lastIndex(props), props.id
                types.attach(props, name)
                for i = 1, n do
                    local c = props[i] -- raw: a hole reads the type's methods, which have no integer keys
                    if isElement(c) then linkChild(c, props) end
                end
                local scope = scopes[#scopes] or nil
                if scope ~= nil then scopeOf[props] = scope end
                if id ~= nil then registerIn(scope, props, id) end
                return props
            end
        end
        props.__type = name
        if typed then types.attach(props) end
        return finishElement(props)
    end
end

--- Names of the element types registered from C++ with Engine::registerType<T>(), sorted.
function ui.types()
    if types == nil then return {} end
    return types.names()
end

local BUILTIN = {
    -- windows
    "ApplicationWindow", "Window", "Dialog",
    -- layout
    "Column", "Item", "Row", "Box", "Grid", "ScrollView", "Card", "TabBar", "Tab", "Section", "Expander", "TreeNode",
    -- app bars, navigation & menus
    "TopAppBar", "NavigationItem", "NavigationBar", "NavigationRail", "ModalNavigationDrawer",
    "MenuBar", "Menu", "MenuItem",
    -- text & decoration
    "Text", "Label", "Icon", "Image", "Link", "Separator", "Divider", "Spacer",
    -- controls
    "Button", "IconButton", "Checkbox", "Switch", "RadioButton", "RadioGroup", "Chip", "SegmentedButton", "ListItem",
    "Slider", "SpinBox", "TextField", "TextArea", "ComboBox", "ColorPicker",
    -- data & feedback
    "ProgressBar", "CircularProgress", "BusyIndicator", "Plot", "Table", "Canvas",
    -- non-visual / debugging
    "Timer", "ImGuiDemo",
}
for _, name in ipairs(BUILTIN) do ui[name] = ui.element(name) end

--- RadioButtons sharing a `group` value act as one group: the C++ handler
--- unchecks the other members (through their bindings) when one is clicked.
--- ui.__radioGroups[group] is a weak-keyed set of the group's elements. Each member holds its set (props.__radioGroup)
--- and the table is weak-valued, so a group goes once its last member is collected.
ui.__radioGroups = setmetatable({}, { __mode = "v" })
local radioButton = ui.RadioButton
function ui.RadioButton(props)
    props = radioButton(props)
    local group = props.group
    if group ~= nil then
        local members = ui.__radioGroups[group]
        if not members then
            members = setmetatable({}, { __mode = "k" })
            ui.__radioGroups[group] = members
        end
        members[props] = true
        props.__radioGroup = members
    end
    return props
end


--- Reusable component: `fn(props, ids)` builds one instance's element tree. Locals created inside are per instance
--- (like a QML component's own properties), and so is `ids`: the ids declared while fn runs (nested elements
--- included, but not those of a nested component instance, which has its own) register there instead of at app
--- level, so two instances don't clash and the ids aren't free names. `MyComp { id = "x" }` registers the instance's
--- root element as `x` in the scope that creates the instance. The functions of the instance's elements (bindings,
--- handlers) and the timers and watchers it sets up run in its scope later too (see scopeOf), so the elements they
--- build register in `ids` as well.
function ui.component(fn)
    return function(props)
        props = props or {}
        local scope = newScope("component", fn)
        local root = inScope(scope, fn, props, scope.ids)
        local id = type(props) == "table" and rawget(props, "id") or nil
        if id ~= nil and type(root) == "table" then registerIn(scopes[#scopes] or nil, root, id) end
        return root
    end
end

-------------------------------------------------------------------------------
-- State & bindings
-------------------------------------------------------------------------------

local watchers = setmetatable({}, { __mode = "k" }) -- proxy -> { key -> {record...} } (see newRecord)
local stores = setmetatable({}, { __mode = "k" })   -- proxy -> raw data

-- The number of keys of each watchers table (a state's: { key -> {record...} }) and the number at which addWatcher
-- sweeps it next: { n, sweepAt }. Weak keys, like `watchers`.
local watchedKeys = setmetatable({}, { __mode = "k" })

-- Forgets `key` of the watchers `w`, whose list is `list`, if it is still that list and has no watcher left.
local function forgetKey(w, key, list)
    if list[1] == nil and w[key] == list then
        w[key] = nil
        local count = watchedKeys[w]
        if count then count[1] = count[1] - 1 end
    end
end

-- Drops the keys of the watchers `w` whose watchers are all gone (removed, or of collected scopes). Returns how many
-- keys are left.
local function sweepKeys(w)
    local n = 0
    for key, list in pairs(w) do
        if pruneRecords(list) == 0 then
            w[key] = nil -- clearing a field during pairs is allowed
        else
            n = n + 1
        end
    end
    return n
end

-- Calls each watcher of `list` with (v, old, k), iterating a snapshot of their functions: a watcher may remove itself
-- (or others) or add one while it runs, and the call goes to the watchers there were when the write happened. The
-- copy is a fresh table, not a reused one: a watcher that writes another state (or this one) runs this again before
-- it returns. Most writes have no watcher for the key, or none for "*", so nothing is copied for those.
-- Each call is protected, like a signal listener's: a watcher's error is reported, the other watchers still run, and
-- the write doesn't raise. `writes[k] == n` while this write (the n-th of key k) is the latest: once a watcher writes
-- the key again, the nested write has notified every watcher of its newer value, so this one stops (returns false)
-- rather than hand the rest a value the key no longer has. (A write clears `writes[k]` when its notifications end, so a
-- nested write leaves it nil: never the outer write's `n` again.)
local function notify(list, v, old, k, writes, n)
    if list == nil or list[1] == nil then return true end
    local copy = {}
    for i = 1, liveFns(list, copy) do
        callReporting(copy[i], v, old, k)
        if writes[k] ~= n then return false end
    end
    return true
end

--- Observable state table. Reads/writes look like a plain table; writes
--- notify watchers registered with ui.watch().
function ui.state(init)
    local data = {}
    for k, v in pairs(init or {}) do data[k] = v end
    local proxy = {}
    stores[proxy] = data
    watchers[proxy] = {}
    -- [key] = the number of the write of the key whose watchers are being notified (see notify). Only while they are:
    -- a write with no watcher to call records nothing (unless one of the key is being notified), so keys that come and
    -- go (`sel[row] = true`, then `nil`) leave nothing behind.
    local writes = {}
    return setmetatable(proxy, {
        __index = data,
        __newindex = function(_, k, v)
            local old = data[k]
            if old == v then return end
            data[k] = v
            local w = watchers[proxy]
            local list = w[k]
            local prev = writes[k]
            if list == nil and prev == nil and w["*"] == nil then return end
            local n = (prev or 0) + 1
            writes[k] = n
            if notify(list, v, old, k, writes, n) then notify(w["*"], v, old, k, writes, n) end
            if writes[k] == n then writes[k] = nil end
            -- The watchers of collected scopes were pruned: a key left with none is forgotten.
            if list ~= nil then forgetKey(w, k, list) end
        end,
        __pairs = function() return next, data, nil end,
        __len = function() return #data end,
    })
end

-- Removes fn from list (by identity) if it is still there.
local function removeFrom(list, fn)
    for i = #list, 1, -1 do
        if list[i] == fn then
            table.remove(list, i)
            return
        end
    end
end

-- Adds the watcher record `rec` to the watchers `w` of a state, for `key`. Returns the function that removes it. A key
-- left with no watcher is forgotten: watchers of keys that come and go (an item's id) leave nothing behind. The keys
-- whose watchers belonged to scopes that were collected since (a delegate's) are dropped each time the number of keys
-- has doubled since the last sweep.
local function addWatcher(w, key, rec)
    local list = w[key]
    if list == nil then
        local count = watchedKeys[w]
        if count == nil then
            count = { 0, 16 }
            watchedKeys[w] = count
        end
        if count[1] >= count[2] then
            count[1] = sweepKeys(w)
            count[2] = math.max(16, 2 * count[1])
        end
        list = {}
        w[key] = list
        count[1] = count[1] + 1
    end
    addRecord(list, rec)
    return function()
        dropRecord(rec)
        removeFrom(list, rec)
        forgetKey(w, key, list)
    end
end

--- Calls fn(new, old, key) whenever state[key] changes ("*" = any key).
--- Returns a function that removes the watcher: local stop = ui.watch(...); stop()
--- A watcher added inside a component instance or delegate runs in its id scope and is dropped with it (when its
--- elements are collected).
function ui.watch(state, key, fn)
    local w = watchers[state]
    if w == nil then error("watch: not a ui.state table, got " .. type(state), 2) end
    if key == nil or key ~= key then error("watch: a key expected, got " .. tostring(key), 2) end
    if type(fn) ~= "function" then error("watch: a function expected, got " .. type(fn), 2) end
    return addWatcher(w, key, newRecord(fn))
end

--- Raw (non-proxy) contents of a state table, e.g. for serialization.
function ui.raw(state) return stores[state] or state end

--- Two-way binding to t[k]. Also: ui.bind(getter, setter).
function ui.bind(t, k)
    if type(t) == "function" then return { __bind = true, get = t, set = k } end
    return { __bind = true, t = t, k = k }
end


-------------------------------------------------------------------------------
-- Signals: several listeners
-------------------------------------------------------------------------------

-- connections[target] = { [signal] = { record... } }, in connect order. Weak keys: a connection never keeps its
-- target (an element table, a singleton global) alive, also when its function refers to the target. Each connection
-- is a record (see newRecord): one made in a component instance or delegate scope goes with the scope.
-- Disconnecting empties the record, so a dispatch that took it already skips it.
local connections = setmetatable({}, { __mode = "k" })
-- The same for C++ list models (imlui.types.list_model). A model's Lua value is found again by the model only while Lua
-- holds it, so each connection holds it (modelHolds) while the connection lasts: one made at app level until it is
-- disconnected, one made in a component instance or delegate scope while the scope lives. Once none holds it (and
-- nothing else does), the value goes, with its entry here, and a shared model it owned (ModelRef.owner) is destroyed:
-- a page rebuilt again and again leaves no model behind.
local modelConnections = setmetatable({}, { __mode = "k" })
-- What holds a model's value for its connections: [record] = model for an app-level record, and [scope] = { [record]
-- = model } for a scope's (weak keys: an ephemeron, it holds the model while the scope lives, like ownedFns).
local appModelHolds = {}
local scopeModelHolds = setmetatable({}, { __mode = "k" })

-- Has connection record `rec` (see newRecord) hold `model` while it lasts.
local function holdModel(rec, model)
    local scope = rec[2]
    if scope == nil then
        appModelHolds[rec] = model
        return
    end
    local holds = scopeModelHolds[scope]
    if holds == nil then
        holds = {}
        scopeModelHolds[scope] = holds
    end
    holds[rec] = model
end

-- Record `rec` was disconnected: it no longer holds its model. (Before dropRecord, which forgets its scope.)
local function releaseModel(rec)
    appModelHolds[rec] = nil
    local scope = rec[2]
    local holds = scope ~= nil and scopeModelHolds[scope] or nil
    if holds ~= nil then holds[rec] = nil end
end

-- The functions of a C++ list model's value (see resolveModel below), or nil.
local function modelFnsOf(v)
    if type(v) ~= "userdata" then return nil end
    local mt = getmetatable(v)
    return type(mt) == "table" and rawget(mt, "__imlui_model") or nil
end

--- Calls fn with the arguments of `signal` whenever `target` emits it: a C++ element (typed or built-in) as
--- fn(self, ...), a singleton as fn(...), like its `on*` handler. The signal is one the type declares or a property's
--- `on<Name>Changed`; for a C++ list model, one of its notifications as fn(...) (onRowsInserted(first, count), ...).
--- After the handler, in connect order; each listener's error is reported, and the others still
--- run. A listener connected during a dispatch runs from the next one on; one disconnected during it doesn't run.
--- Returns a function that disconnects it (calling it again does nothing). Made inside a component instance or
--- delegate, the listener runs in its scope and is dropped with it (when its elements are collected).
function ui.connect(target, signal, fn)
    if type(signal) ~= "string" then error("connect: signal name expected, got " .. type(signal), 2) end
    if type(fn) ~= "function" then error("connect: function expected, got " .. type(fn), 2) end
    local mfns = modelFnsOf(target)
    local ok, why
    if mfns ~= nil then
        ok, why = mfns.listen(target, signal)
    else
        if types == nil then error("connect: no C++ types (the library runs without an engine)", 2) end
        ok, why = types.listen(target, signal)
    end
    if not ok then error("connect: " .. why, 2) end
    local rec = newRecord(fn)
    local all = mfns ~= nil and modelConnections or connections
    local signals = all[target]
    if signals == nil then
        signals = {}
        all[target] = signals
    end
    local list = signals[signal]
    if list == nil then
        list = {}
        signals[signal] = list
    end
    addRecord(list, rec)
    if mfns ~= nil then holdModel(rec, target) end
    return function()
        if mfns ~= nil then releaseModel(rec) end
        dropRecord(rec)
        removeFrom(list, rec)
        if #list == 0 and signals[signal] == list then
            signals[signal] = nil
            if next(signals) == nil and all[target] == signals then all[target] = nil end
        end
    end
end

-- dispatch(target, signal, ...): ScriptObject::emit and notify call it after the handler, once the object has had a
-- listener (imlui.lua.listeners), and a list model after each notification. Calls the listeners connected when it
-- starts. Returns whether one ran without an error. The records of collected scopes it meets are pruned after, and
-- a signal left with none is forgotten.
local function dispatch(target, signal, ...)
    local signals = connections[target] or modelConnections[target]
    local list = signals and signals[signal]
    local n = list and #list or 0
    if n == 0 then return false end
    local taken = n == 1 and list or table.move(list, 1, n, 1, {}) -- one listener: its record is read before it runs
    local ran, dead = false, false
    for i = 1, n do
        local fn = listenerOf(taken[i])
        if fn ~= nil then
            if callReporting(fn, ...) then ran = true end
        else
            dead = true
        end
    end
    if dead and pruneRecords(list) == 0 and signals[signal] == list then signals[signal] = nil end
    return ran
end
if types ~= nil then types.setDispatch(dispatch) end

-------------------------------------------------------------------------------
-- Timers & misc
-------------------------------------------------------------------------------

local timers, nextTimer = {}, 0

-- A timer set inside a component instance or delegate runs in its id scope, and stops when the scope is collected
-- (its function is a record of the scope, see newRecord). Frames are on demand: it asks for the frame it's due in
-- (ui.__tick asks for the following ones), also when it was set while the app sleeps (a posted function) or during a
-- frame, whose own request for the next due time was already made.
-- `owned` false: a timer of the async machinery (sleep, timeout), which belongs to its future, not to the scope: a
-- task awaiting a sleep in a component instance that goes away still resumes (and finishes, or is cancelled).
local function addTimer(fn, ms, rep, owned)
    nextTimer = nextTimer + 1
    local rec = owned and newRecord(fn) or appRecord(fn)
    timers[nextTimer] = { rec = rec, interval = ms / 1000, due = native.time() + ms / 1000, rep = rep }
    native.requestFrame(ms / 1000)
    return nextTimer
end
local function describe(ms) return type(ms) == "number" and tostring(ms) or type(ms) end
-- Raises at the caller of `fn` (setTimeout, sleep, timeout) unless `ms` is a finite number >= 0.
local function checkDelay(fn, ms)
    if type(ms) ~= "number" or not (ms >= 0 and ms < math.huge) then
        error(fn .. ": the delay must be a finite number of milliseconds >= 0, got " .. describe(ms), 3)
    end
end
--- `ms` must be a finite number >= 0 (nil is 0): a NaN or infinite delay would never fire, and a NaN due time would
--- keep the app rendering continuously.
function ui.setTimeout(fn, ms)
    if type(fn) ~= "function" then error("setTimeout: a function expected, got " .. type(fn), 2) end
    if ms == nil then ms = 0 end
    checkDelay("setTimeout", ms)
    return addTimer(fn, ms, false, true)
end
--- `ms` must be a positive, finite number: an interval of 0 (or nil) would run every frame and keep the app
--- rendering continuously.
function ui.setInterval(fn, ms)
    if type(fn) ~= "function" then error("setInterval: a function expected, got " .. type(fn), 2) end
    if type(ms) ~= "number" or not (ms > 0 and ms < math.huge) then
        error("setInterval: the interval must be a positive, finite number of milliseconds, got " .. describe(ms), 2)
    end
    return addTimer(fn, ms, true, true)
end
--- Stops a timer. An id that isn't one (nil, from a timer that was never set) is ignored.
function ui.clearTimer(id)
    if id == nil or id ~= id then return end -- nil or NaN can't index a table
    local t = timers[id]
    if t ~= nil then
        timers[id] = nil
        dropRecord(t.rec)
    end
end

local frameCallbacks = {} -- records (see newRecord)
--- Calls fn(time) at the start of every rendered frame. Frames are rendered on
--- demand: call ui.requestFrame() from fn to keep them coming while animating.
--- Returns a function that removes the callback.
--- Inside a component instance or delegate, fn runs in its id scope (like the timers and watchers) and is dropped
--- with it (when its elements are collected).
function ui.onFrame(fn)
    if type(fn) ~= "function" then error("onFrame: a function expected, got " .. type(fn), 2) end
    local rec = newRecord(fn)
    addRecord(frameCallbacks, rec)
    return function()
        dropRecord(rec)
        removeFrom(frameCallbacks, rec)
    end
end

--- Asks for a frame to be rendered (after `ms` milliseconds if given). The engine
--- only renders on input, animations, timers and these requests.
function ui.requestFrame(ms) native.requestFrame((ms or 0) / 1000) end

--- Where an element was laid out on the last frame rendered: { x, y, width, height } in dp from the window's top-left
--- (the layout's rect: `offsetX` / `scale` and the like move the drawing, not this), or nil when it wasn't rendered on
--- that frame (culled out of view, a hidden page, not in the tree) or isn't a visual element. `target` is an element or
--- the id of one in the app scope (ui.ids). For UI tests and tools: it walks the layout cache, so not per frame.
function ui.rectOf(target)
    local el = target
    if type(target) == "string" then el = ui.ids[target] end
    if type(el) ~= "table" then return nil end
    local x, y, width, height = native.elementRect(el)
    if x == nil then return nil end
    return { x = x, y = y, width = width, height = height }
end

-------------------------------------------------------------------------------
-- The parts
-------------------------------------------------------------------------------

-- The DSL is being split into parts, imlui:/imlui/_dsl/<name>.lua (src/resources/imlui/_dsl/), each a chunk run
-- once with (ui, dsl) after the code above. `dsl` holds what they share: native, the whole debug library, types,
-- lastIndex, what the code above makes for them and what each part adds for the ones after it. A part copies what it
-- uses into locals when it runs. The parts are found as require finds a module, but not loaded through require:
-- package.loaded holds none of them, so a script can't reach the DSL's internals with require.
local dsl = { native = native, debug = debug, types = types, lastIndex = lastIndex }
dsl.isElement, dsl.parents, dsl.WEAK_VALUES, dsl.scopeOf = isElement, parents, WEAK_VALUES, scopeOf
dsl.inScope, dsl.newScope, dsl.setParent, dsl.holder = inScope, newScope, setParent, holder
dsl.finishElement, dsl.beginBulk, dsl.noteDelegate, dsl.modelFnsOf = finishElement, beginBulk, noteDelegate, modelFnsOf
dsl.scopeStack, dsl.useScopes, dsl.inCurrentScope = scopeStack, useScopes, inCurrentScope
dsl.callReporting, dsl.display, dsl.addTimer, dsl.checkDelay = callReporting, display, addTimer, checkDelay
dsl.timers, dsl.frameCallbacks, dsl.listenerOf, dsl.dropRecord = timers, frameCallbacks, listenerOf, dropRecord
dsl.liveFns, dsl.unpinIds, dsl.weakIds, dsl.atAppLevel = liveFns, unpinIds, weakIds, atAppLevel
dsl.appRecord, dsl.watchers, dsl.addWatcher, dsl.pinnedIds = appRecord, watchers, addWatcher, pinnedIds
dsl.ownedFns, dsl.stores, dsl.watchedKeys, dsl.connections = ownedFns, stores, watchedKeys, connections
dsl.modelConnections, dsl.appModelHolds, dsl.scopeModelHolds = modelConnections, appModelHolds, scopeModelHolds

local function runPart(name)
    local module = "imlui._dsl." .. name
    local tried = {}
    for _, searcher in ipairs(package.searchers) do
        local loader, data = searcher(module)
        if type(loader) == "function" then return loader(ui, dsl, data) end
        if type(loader) == "string" then tried[#tried + 1] = loader end
    end
    error(("module '%s' not found:%s"):format(module, table.concat(tried)), 2)
end

runPart("presence")
runPart("containers")
runPart("async")
runPart("frame")
runPart("scripts")

return ui
