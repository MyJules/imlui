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
-- Dynamic children: Repeater, ListView, If, Loader
-------------------------------------------------------------------------------

local EMPTY = {}

-- The Lua-side containers take a table of props (their model, delegate, condition, item or classes are named), raising
-- at the caller's line for anything else: `Repeater "x"` would fail later on a field of a string, far from the cause.
local function checkProps(name, p)
    if type(p) ~= "table" then error(("%s: a table of props expected, got %s"):format(name, type(p)), 3) end
end

-- The value of a container's prop `v`: v(self) for a function (in the scope `self` was built in, see scopeOf),
-- the bound value for a bind, else v. A bind reads like the C++ side's (luaui::Node::resolveBind): its fields raw, t[k]
-- for a truthy `t`, else get() when `get` is a function, else nil (bind(nil, k) reads nil, as on a C++ property).
local function resolve(self, v)
    if type(v) == "function" then
        local scope = scopeOf[self]
        if scope ~= nil then return inScope(scope, v, self) end
        return v(self)
    end
    if type(v) == "table" and rawget(v, "__bind") then -- raw, like the C++ side: an __index doesn't run
        local t = rawget(v, "t")
        if t then return t[rawget(v, "k")] end
        local get = rawget(v, "get")
        if type(get) == "function" then return get() end
        return nil
    end
    return v
end
-- Internal, for the UI tests (uitest: t:prop, text queries): a prop's value as the element shows it, read as here.
ui.__resolve = resolve

-- Ticking C++ elements (Timer) tick until Lua collects their table. When a container drops children (a rebuilt
-- delegate, a Loader item that changed), it passes each to dropped(), and the next ui.__tick runs a full garbage
-- collection when a ticking element is one of them or inside one (droppedTicking), so a dropped Timer that nothing
-- else references stops right away instead of firing until the next GC cycle. (One still referenced, e.g. a page
-- kept in a table or by an id, is not collected and keeps ticking.) Content without a ticking element costs no
-- collection: a full one is proportional to the whole heap, and a Loader whose item function builds a new Text on
-- every call drops one every frame.
-- What was dropped since the last tick, weak (a dropped element may be collected before it), and whether something
-- was dropped that isn't known (droppedAll: everything a failed rebuild built).
local droppedNodes = setmetatable({}, { __mode = "k" })
local droppedAll = false
local function dropped(node)
    ui.__dropped = true
    if type(node) == "table" then droppedNodes[node] = true end
end

-- Whether a ticking element was dropped since the last call: it is one of the dropped elements, or inside one (its
-- parents lead to one; a container's parent links outlive the drop). A Timer only a dropped element's function
-- refers to (not in its tree) isn't looked for: it stops at the next collection cycle. Forgets what was dropped.
local tickingScratch = {}
local function droppedTicking()
    local all, nodes = droppedAll, droppedNodes
    droppedAll = false
    if not all and next(nodes) == nil then return false end
    local n = types.ticking(tickingScratch)
    local hit = all and n > 0
    for i = 1, n do
        local el = tickingScratch[i]
        tickingScratch[i] = nil -- not kept: a dropped one must be collectable
        local depth = 0
        while not hit and el ~= nil do
            depth = depth + 1
            -- More ancestors than any tree has: parent links in a cycle. Collect, as before.
            hit = nodes[el] ~= nil or depth > 10000
            el = parents[el]
        end
    end
    for k in pairs(nodes) do nodes[k] = nil end
    return hit
end

-- A to-be-closed value that marks everything dropped when its block is left by an error: what was built in the block
-- (the delegates of a rebuild a delegate's error cut short) is let go, so the next tick collects it.
local DROP_ON_ERROR = setmetatable({}, {
    __close = function(_, err)
        if err ~= nil then
            ui.__dropped = true
            droppedAll = true
        end
    end,
})

-- Enter and exit of the containers' children (the C++ side: imlui.ui.presence). A container's `enter`, `exit`,
-- `transition` and `enterOnStart` apply to its content: each child that doesn't set one gets the container's while the
-- container shows it (inheritPresence, releasePresence). A container with an `enter` or `exit`, or a child with one,
-- keeps track of what it shows (`__animates`): a child that leaves its children list goes on rendering where it was
-- while it exits, and a child that comes back plays its enter (presenceList). Without either, a container pays one
-- field read per call.
local WEAK_KEYS = { __mode = "k" }
local VISUAL_PROPS = { "opacity", "offsetX", "offsetY", "scale", "scaleX", "scaleY" }

-- What a container wrote into a child's table, to take back when it stops showing the child: [child] = { by =
-- container, [prop] = value } (and `__animates` for an inline child, see INHERITED). The child's own fields are never
-- touched, so a page kept in a table and shown by two
-- Loaders in turn plays each one's enter and exit, not the first one's forever.
local inherited = setmetatable({}, WEAK_KEYS)

-- The exiting children that containers rendered on this frame (holdNow) and on the last one (holdLast). A container's
-- list of what it shows (`__presence.prev`) holds its children weakly: the children of its model, branch or item are
-- held by those, and an exiting one only by this. So one whose container stops rendering (a tab switched away from)
-- is collectable two frames later, with whatever it holds (a Timer), even if the container never renders again.
local holdNow, holdLast = {}, {}

-- Called by ui.__tick at the start of every frame: lets go of the exiting children not rendered on the last frame (it
-- ended their exits: imlui.ui.presence ends an exit that isn't rendered), and has the tick collect them.
local function rotatePresenceHold()
    if next(holdLast) == nil and next(holdNow) == nil then return end
    for el in pairs(holdLast) do
        if not holdNow[el] then dropped(el) end
        holdLast[el] = nil
    end
    holdLast, holdNow = holdNow, holdLast
end

-- Whether element `el` has an enter or an exit.
local function hasPresence(el) return rawget(el, "enter") ~= nil or rawget(el, "exit") ~= nil end

-- Whether `spec` (an `enter` or `exit` value) names visual prop `name`.
local function specNames(spec, name) return type(spec) == "table" and rawget(spec, name) ~= nil end

-- The `transition` a child gets from its container's `tr`: the entries `tr` has for the visual props, and its `default`
-- for the visual props the child's `enter` or `exit` names but `tr` doesn't. A container's transition is for its
-- content's enter and exit, so its `default` doesn't ease a child's other props (`width`, a color). A binding is passed
-- as it is. Cached in the container's presence state `st` by `tr` and the props named.
local function childTransition(st, tr, enter, exit)
    if type(tr) ~= "table" or rawget(tr, "__bind") then return tr end
    local mask = 0
    for i = 1, #VISUAL_PROPS do
        local name = VISUAL_PROPS[i]
        if specNames(enter, name) or specNames(exit, name) then mask = mask | (1 << (i - 1)) end
    end
    local memo = st.transitions
    if memo == nil or memo.src ~= tr then
        memo = { src = tr }
        st.transitions = memo
    end
    local t = memo[mask]
    if t == nil then
        t = {}
        local d = rawget(tr, "default")
        for i = 1, #VISUAL_PROPS do
            local name = VISUAL_PROPS[i]
            local v = rawget(tr, name)
            if v == nil and mask & (1 << (i - 1)) ~= 0 then v = d end
            if v ~= nil then t[name] = v end
        end
        memo[mask] = t
    end
    return t
end

-- The `__animates` of an inline child that a container gave it (inheritPresence), taken back with the rest. One the
-- child sets for itself (its own `enter` or `exit`, or a child of its own with one) is `true`, and stays.
local INHERITED = "inherited"

local releasePresence, returnTree

-- Takes back what a container wrote into `child` (its record `rec`): each field it set that still holds its value. An
-- inline child passed them on to what it shows (with records of its own, by = child): those are taken back too, and
-- its presence state goes (an exit still running in it is ended), so the container that shows it next passes on its
-- own, or none, and one that leaves it no `__animates` leaves it untracked.
local function takeBack(child, rec)
    inherited[child] = nil
    for k, v in pairs(rec) do
        if k ~= "by" and rawget(child, k) == v then rawset(child, k, nil) end
    end
    local st = rawget(child, "__presence")
    if st ~= nil and rawget(child, "__inline") then
        rawset(child, "__presence", nil)
        if st.exiting > 0 then
            for c in pairs(st.away) do
                returnTree(c)
                dropped(c)
            end
        end
        local prev = st.prev
        for i = 1, st.prevN do
            local c = rawget(prev, i)
            if isElement(c) then releasePresence(child, c) end
        end
    end
end

-- The record of what container `self` writes into a child. Weak values: it doesn't keep the container alive (a child
-- kept elsewhere, whose container was dropped while it showed it, keeps the fields until another container shows it).
local function inheritRecord(self) return setmetatable({ by = self }, WEAK_VALUES) end

-- Takes back what container `self` wrote into `child` (inheritPresence).
function releasePresence(self, child)
    local rec = inherited[child]
    if rec ~= nil and rec.by == self then takeBack(child, rec) end
end

-- Gives element `child`, which container `self` (presence state `st`) shows from now on, the container's `enter`,
-- `exit`, `enterOnStart` and `transition` it doesn't set itself (not `enter` with `noEnter`: a delegate that replaces
-- one in its place). `enterOnStart` and `transition` only when the child then has an `enter` or `exit`, and the
-- transition by childTransition. An inline child (an If, Loader or Repeater row) gets them as its own, so they apply
-- to its content, and tracks it. What another container wrote into it is taken back first.
local function inheritPresence(self, st, child, noEnter)
    if not isElement(child) then return end
    local rec = inherited[child]
    if rec ~= nil then
        if rec.by == self then return end
        takeBack(child, rec)
        rec = nil
    end
    local enter, exit = rawget(child, "enter"), rawget(child, "exit")
    local v = rawget(self, "enter")
    if v ~= nil and enter == nil and not noEnter then
        enter = v
        rec = inheritRecord(self)
        rec.enter = v
        rawset(child, "enter", v)
    end
    v = rawget(self, "exit")
    if v ~= nil and exit == nil then
        exit = v
        rec = rec or inheritRecord(self)
        rec.exit = v
        rawset(child, "exit", v)
    end
    if enter == nil and exit == nil then return end
    local inline = rawget(child, "__inline")
    if inline and not rawget(child, "__animates") then
        rec = rec or inheritRecord(self)
        rec.__animates = INHERITED
        rawset(child, "__animates", INHERITED)
    end
    v = rawget(self, "enterOnStart")
    if v ~= nil and rawget(child, "enterOnStart") == nil then
        rec = rec or inheritRecord(self)
        rec.enterOnStart = v
        rawset(child, "enterOnStart", v)
    end
    v = rawget(self, "transition")
    if v ~= nil and rawget(child, "transition") == nil then
        if not inline then v = childTransition(st, v, enter, exit) end
        rec = rec or inheritRecord(self)
        rec.transition = v
        rawset(child, "transition", v)
    end
    if rec ~= nil then inherited[child] = rec end
end

-- What an inline container showed last (its presenceList), and how many: its children, for those of an inline child
-- that leaves (an If, Loader or Repeater row of another container is never rendered itself: its children are).
local function innerShown(c)
    local st = rawget(c, "__presence")
    if st == nil then return EMPTY, 0 end
    return st.prev, st.prevN
end

-- Element `c` left its container's children: whether it exits (for an inline one, whether any of its children does).
local function leaveTree(c)
    if rawget(c, "__inline") then
        local list, n = innerShown(c)
        local any = false
        for i = 1, n do
            local x = rawget(list, i)
            if isElement(x) and leaveTree(x) then any = true end
        end
        return any
    end
    return hasPresence(c) and native.presenceLeave(c) or false
end

-- Whether the exit of element `c` (that leaveTree said exits) ended.
local function goneTree(c)
    if rawget(c, "__inline") then
        local list, n = innerShown(c)
        for i = 1, n do
            local x = rawget(list, i)
            if isElement(x) and not goneTree(x) then return false end
        end
        return true
    end
    return native.presenceGone(c)
end

-- Element `c` is back in its container's children (its exit turns around), or its exit ended or never began (its next
-- appearance, anywhere, plays its enter).
function returnTree(c)
    if rawget(c, "__inline") then
        local list, n = innerShown(c)
        for i = 1, n do
            local x = rawget(list, i)
            if isElement(x) then returnTree(x) end
        end
    elseif hasPresence(c) then
        native.presenceReturn(c)
    end
end

-- The presence state of a container (`__presence`):
--   prev, prevN  what the last call returned (weak values, see holdNow), and how many
--   buf, bufN    the table the next call fills (then they swap: no table a call)
--   at           [child] = its index in prev (stale for one not there: prev[at[c]] == c tells)
--   pos          [child] = its index in the list of this call (the same way)
--   away         [child] = true while it exits
--   exiting      how many exit (counted by each call: one collected meanwhile isn't)
--   swap         filled by the container before the call: [old] = new for a delegate (or Loader item) that replaced
--                another in its place, and [new] = false. The old one is dropped without an exit, the new one gets no
--                enter: a model that returns new item tables on every call, or a Loader item function that builds a
--                new element, doesn't make every call an exit and an enter.
--   stamp        the container's stamp of its list at the last call (a Repeater's: the list changed when it moves)
--   transitions  childTransition's cache
local function newPresence()
    return {
        prev = setmetatable({}, WEAK_VALUES), prevN = 0, buf = setmetatable({}, WEAK_VALUES), bufN = 0,
        at = setmetatable({}, WEAK_KEYS), pos = setmetatable({}, WEAK_KEYS), away = setmetatable({}, WEAK_KEYS),
        exiting = 0, swap = {},
    }
end

-- Element `p` left container `self` for good (its exit ended, or it had none): its C++ state forgets it was taken out,
-- and what the container wrote into it is taken back.
local function finishLeave(self, p)
    returnTree(p)
    releasePresence(self, p)
end

-- The children list a container returns, from `list`, what it shows now. `stamp`: the container's mark of `list`'s
-- contents (nil: compare them with the last call's). A child that left is told to native.presenceLeave: if it exits,
-- it stays in the list, in its old place among the others (after what preceded it there), until native.presenceGone
-- says its exit ended. A child back in `list` mid-exit is told to native.presenceReturn: its exit turns around. A child
-- new in `list` gets the container's presence props. While nothing exits and `list` holds what the last call returned,
-- `list` itself is returned, and nothing is allocated (nor while something exits).
local function presenceList(self, list, stamp)
    local st = rawget(self, "__presence")
    if st == nil then
        if not rawget(self, "__animates") or native.presenceLeave == nil then return list end
        st = newPresence()
        rawset(self, "__presence", st)
    end
    local prev, prevN = st.prev, st.prevN
    local n = lastIndex(list) -- a nil among the children stays a hole in place (`out` mirrors `list`)
    if st.exiting == 0 then
        if stamp ~= nil then
            if stamp == st.stamp then return list end
        elseif prevN == n then
            local same = true
            for i = 1, n do
                if rawget(prev, i) ~= rawget(list, i) then
                    same = false
                    break
                end
            end
            if same then return list end
        end
    elseif stamp ~= nil and stamp == st.stamp then
        -- The same list while children exit: the last call's result holds until one of them is gone.
        local ended = false
        for p in pairs(st.away) do
            if goneTree(p) then ended = true else holdNow[p] = true end
        end
        if not ended then return prev end
    end
    local at, pos, away, swap = st.at, st.pos, st.away, st.swap
    for i = 1, n do
        local c = rawget(list, i)
        if type(c) == "table" then
            pos[c] = i
            local p = at[c]
            if p == nil or rawget(prev, p) ~= c then
                inheritPresence(self, st, c, swap[c] == false)
            elseif away[c] then
                away[c] = nil
                returnTree(c)
            end
        end
    end
    local out, k, j, exiting = st.buf, 0, 1, 0
    for i = 1, prevN do
        local p = rawget(prev, i)
        if type(p) == "table" then
            local q = pos[p]
            if q ~= nil and rawget(list, q) == p then
                -- The children of `list` up to `p`: the new ones before it come before it.
                while j <= q do
                    local c = rawget(list, j)
                    k = k + 1
                    out[k] = c
                    if type(c) == "table" then at[c] = k end
                    j = j + 1
                end
            elseif isElement(p) then
                local keep = false
                if away[p] then
                    if goneTree(p) then
                        away[p] = nil
                        finishLeave(self, p)
                        dropped(p)
                    else
                        keep = true
                    end
                elseif swap[p] then
                    releasePresence(self, p) -- replaced in its place: no exit
                elseif leaveTree(p) then
                    away[p] = true
                    keep = true
                else
                    finishLeave(self, p)
                end
                if keep then
                    exiting = exiting + 1
                    k = k + 1
                    out[k] = p
                    at[p] = k
                    holdNow[p] = true
                end
            end
        end
    end
    while j <= n do
        local c = rawget(list, j)
        k = k + 1
        out[k] = c
        if type(c) == "table" then at[c] = k end
        j = j + 1
    end
    for i = k + 1, st.bufN do out[i] = nil end
    st.buf, st.bufN = prev, prevN
    st.prev, st.prevN, st.exiting = out, k, exiting
    -- Only now: a call that raised on the way (a child's presence call) leaves the last stamp, so the next call with
    -- this one walks the list again instead of taking it as handled.
    st.stamp = stamp
    if next(swap) ~= nil then
        for x in pairs(swap) do swap[x] = nil end
    end
    if exiting == 0 then return list end
    return out
end

-- Builds the delegate for `item` at index `i` in its own id scope, parented to the container's holder. A delegate
-- that returns nil shows nothing for the item: its node is `false`, so the child list has no hole (`#list`, which the
-- containers use on their own lists, would stop there) and a keyed entry isn't rebuilt every call.
local function buildDelegate(self, item, i, key)
    if bulk and not bulkElements then noteBuilt() end
    local scope = newScope(rawget(self, "__type") .. " delegate", self.delegate)
    local node = inScope(scope, self.delegate, item, i, scope.ids)
    if node == nil then node = false end
    local c = { item = item, key = key, node = node }
    setParent(node, holder(self))
    -- A row with an enter or exit of its own makes a Repeater track its rows (presenceList gives them its own), also
    -- once a container that gave it `__animates` takes it back.
    if node and rawget(self, "__animates") ~= true and rawget(self, "__type") == "Repeater" and isElement(node) and
        hasPresence(node) then
        rawset(self, "__animates", true)
    end
    return c
end

-- With container `self` tracking its children (presenceList): `new`, built in the place of `old` (the same index
-- without a key, the same key), replaces it without an exit and without an enter (see `swap` there).
local function noteReplaced(self, old, new)
    local st = rawget(self, "__presence")
    if st ~= nil and type(old) == "table" and type(new) == "table" and old ~= new then
        st.swap[old] = new
        st.swap[new] = false
    end
end

-- Item `i` of a model table (or a C++ list model), and of a numeric model (no table: the item is the index).
local function rawItem(model, i) return model[i] end
local function numberItem(_, i) return i end

-- A C++ list model (imlui.types.list_model) is a userdata whose metatable's `__imlui_model` holds its functions:
-- count(m), revision(m), hasKeys(m), key(m, i). `#m` and `m[i]` work as on a list; m[i] converts row i once and
-- caches the item by the row's identity, so an unchanged row reads as the same item table wherever it moved (and a
-- changed one as a new table). The containers use that: with a model, a delegate is kept only while its item is the
-- same, the model's keys keep delegates without a `key` function, and nothing is compared while the model's revision
-- stands still. modelFnsOf(v) returns those functions, or nil for any other model.

-- The model of container `self` (a Repeater or ListView) for this call, its `model` resolved: the items (a list or a
-- C++ list model; nil for a number n, whose items are 1..n, without a table of them), their count, and a list model's
-- functions (modelFnsOf; nil for any other model). A count that is NaN or negative raises, like a model that has no
-- length; so does an infinite one in a Repeater, which would build delegates forever (a ListView builds only those in
-- view: its C++ element caps the count at ListView::maxItems and reports it).
local function resolveModel(self)
    local model = resolve(self, self.model)
    if type(model) == "number" then
        local kind = rawget(self, "__type")
        if not (model >= 0) or (model == math.huge and kind == "Repeater") then
            error(("%s: a model count must be a number >= 0 (finite in a Repeater), got %s"):format(kind,
                tostring(model)), 0)
        end
        return nil, math.floor(math.min(model, math.maxinteger)), nil
    end
    model = model or EMPTY
    return model, #model, modelFnsOf(model)
end

-- The key function of a container: its `key` (a function) or, without one, the keys of a list model that has them
-- (`fns` its modelFnsOf; the second result is true then). nil: delegates are kept by index. `memo` (the container's
-- state) keeps the model's key function, made once per model, while the model is the container's and keyed: it holds
-- the model, so it goes once another model, or none with keys, replaces it.
local function keyFunction(self, model, fns, memo)
    local keyFn = rawget(self, "key")
    if type(keyFn) ~= "function" then
        keyFn = nil
        if fns ~= nil and fns.hasKeys(model) then
            if memo.__keysOf ~= model then
                local key = fns.key
                memo.__keysOf, memo.__modelKey = model, function(_, i) return key(model, i) end
            end
            return memo.__modelKey, true
        end
    end
    if memo.__keysOf ~= nil then memo.__keysOf, memo.__modelKey = nil, nil end
    return keyFn
end

-- The key a container caches the delegate of an item without a key under: a nil or NaN key can't index a table.
local NO_KEY = {}

-- The key of `item` at index `i` (the container's `key` function, in the scope the container was built in). A nil
-- or NaN key can't index a table: the item itself is the key then, or NO_KEY when the item can't either (NaN, or nil
-- in a model with holes).
local function keyOf(self, keyFn, item, i)
    local scope = scopeOf[self]
    local k
    if scope ~= nil then k = inScope(scope, keyFn, item, i) else k = keyFn(item, i) end
    if k == nil or k ~= k then k = item end
    if k == nil or k ~= k then return NO_KEY end
    return k
end

-- Delegates by key: one is reused (also at another index) while an item with its key is in the model, so a model
-- that returns fresh item tables every call doesn't rebuild them. In model order, `cache[i]` is the entry shown at
-- index i; entries whose key went away are dropped.
-- `fresh`: the model is a C++ list model, whose items are new tables exactly when their rows changed, so an entry is
-- kept only while its item is the same too. Returns whether `list` changed.
local function keyedChildren(self, model, n, keyFn, cache, list, fresh)
    local at = model and rawItem or numberItem
    local oldN = #list
    local i = 1
    -- The common case first: the same keys at the same indices, no table to build.
    while i <= n do
        local c = cache[i]
        local item = at(model, i)
        if c == nil or c.key ~= keyOf(self, keyFn, item, i) or (fresh and c.item ~= item) then break end
        c.item = item
        i = i + 1
    end
    if i <= n then
        -- Index the entries not reused yet by key (a repeated key chains its entries in order), then take them.
        -- New delegates are built after the matching: `cache` still holds the entries being moved until then.
        local byKey = {}
        for j = oldN, i, -1 do
            local c = cache[j]
            if c.key ~= nil then
                c.nextSame = byKey[c.key]
                byKey[c.key] = c
            end
        end
        local reused = i - 1
        local taken, items, took = {}, {}, {}
        for j = i, n do
            local item = at(model, j)
            local k = keyOf(self, keyFn, item, j)
            local c = byKey[k]
            local old
            if c ~= nil then
                byKey[k] = c.nextSame
                if fresh and c.item ~= item then old, c = c.node, nil end -- its row changed: a new delegate
            end
            if c ~= nil then
                reused = reused + 1
                took[c] = true
            else
                c = { item = item, key = k, old = old } -- no node yet
            end
            taken[j - i + 1], items[j - i + 1] = c, item
        end
        -- The chains are only for the matching: none is left behind, also when a delegate below raises.
        for j = i, oldN do cache[j].nextSame = nil end
        -- Build every new delegate before changing anything: one that raises leaves `cache` and `list` as they were
        -- (an entry moved to an earlier index would otherwise be at both, and the next call would chain it to itself
        -- and hand one delegate to two items), and the next call starts over from them. The delegates built before
        -- it are let go then (DROP_ON_ERROR).
        do
            local _ <close> = DROP_ON_ERROR
            for idx = 1, n - i + 1 do
                local c = taken[idx]
                if c.node == nil then c.built = buildDelegate(self, c.item, i + idx - 1, c.key) end
            end
        end
        -- What isn't reused is dropped: an entry whose key went away, or whose row changed.
        if reused < oldN then
            for j = i, oldN do
                local c = cache[j]
                if not took[c] then dropped(c.node) end
            end
        end
        for j = i, n do
            local c = taken[j - i + 1]
            local built = c.built
            if built ~= nil then
                if c.old ~= nil then noteReplaced(self, c.old, built.node) end
                c = built
            else
                c.item = items[j - i + 1]
            end
            cache[j] = c
            list[j] = c.node
        end
    elseif n < oldN then
        for j = n + 1, oldN do dropped(cache[j].node) end
    else
        return false
    end
    for j = n + 1, oldN do list[j] = nil; cache[j] = nil end
    return true
end

--- Builds (and caches) delegate instances for a model. Without a `key`, delegates are re-created only when the
--- item at an index changes (`~=`), so per-delegate state survives; with one, a delegate is kept while an item with
--- its key is in the model (see keyedChildren).
local function repeaterChildren(self)
    local model, n, fns = resolveModel(self)
    local cache = self.__cache
    if not cache then cache = {}; self.__cache = cache end
    local list = self.__list
    if not list then list = {}; self.__list = list end
    local rawKey = rawget(self, "key")
    if type(rawKey) ~= "function" then rawKey = false end
    -- A list model at the revision, length and `key` of the last call: every delegate is what it was. (The revision
    -- is read before any delegate is built: one that changes the model is seen on the next call.)
    local rev = fns and fns.revision(model)
    if fns ~= nil and self.__model == model and self.__revision == rev and self.__n == n and self.__key == rawKey then
        return list
    end
    -- Remembered once the list is complete: after a delegate that raised, the next call finishes it.
    self.__model = nil
    local _ <close> = beginBulk()
    local keyFn = keyFunction(self, model, fns, self)
    if keyFn ~= nil then
        self.__counted = nil
        -- Marked before the change: after a delegate that raised, the next call may find the rest in place.
        self.__stamp = (self.__stamp or 0) + 1
        if not keyedChildren(self, model, n, keyFn, cache, list, fns ~= nil) then self.__stamp = self.__stamp - 1 end
    else
        -- A count that didn't change: the items are 1..n again, and every cached delegate was built for its index.
        if model == nil and self.__counted == n then return list end
        self.__counted = nil
        local changed = false
        for i = 1, n do
            local item
            if model then item = model[i] else item = i end
            local c = cache[i]
            if not c or c.item ~= item or c.key ~= nil then
                local old = c and c.node
                if c then dropped(old) end
                c = buildDelegate(self, item, i, nil)
                cache[i] = c
                if old then noteReplaced(self, old, c.node) end
            end
            if list[i] ~= c.node then
                if not changed then self.__stamp = (self.__stamp or 0) + 1 end
                changed = true
                list[i] = c.node
            end
        end
        if #list > n then
            for j = n + 1, #list do dropped(list[j]) end
            if not changed then self.__stamp = (self.__stamp or 0) + 1 end
        end
        for i = n + 1, #list do list[i] = nil; cache[i] = nil end
        if model == nil then self.__counted = n end
    end
    if fns ~= nil then self.__model, self.__revision, self.__n, self.__key = model, rev, n, rawKey end
    return list
end

--- Repeater { model = list | count | function, delegate = function(item, index, ids) ... end,
---            key = function(item, index) ... end,    -- optional: delegates are kept by key (see keyedChildren)
---            enter = {...}, exit = {...}, transition = {...} }  -- optional: each row's (see presenceList)
--- Its delegates are laid out by the parent (inside a Row they flow horizontally), which is also their `parent`.
--- Each delegate instance has an id scope of its own, `ids` (see ui.component).
function ui.Repeater(p)
    checkProps("Repeater", p)
    p.__type = "Repeater"
    p.__inline = true
    if hasPresence(p) then p.__animates = true end
    p.__children = function(self)
        local list = repeaterChildren(self)
        return presenceList(self, list, self.__stamp)
    end
    return finishElement(p)
end

-- A ListView with a delegate is virtualized: its C++ element (imlui.ui.elements.list_view) asks for the delegates of
-- the indices it shows, and only those are built. Each render calls __count(self, cacheSize), which resolves the
-- model, then __range(self, first, last) for the delegates of indices first..last. Built delegates are cached in
-- self.__view:
--   model, n      the model the last __count resolved (nil for a numeric model: the items are the indices), its length
--   fns, revision a list model's functions (modelFnsOf) and its revision at that __count; nil for any other model
--   keyFn, rawKey the key function __range uses (keyFunction: `key`, or a list model's keys), and `key` itself
--   pass          counts the __count calls; an entry's `pass` is the last one that showed it
--   cache         [index] = entry, without a `key` function
--   keyed         [key] = entry, with one; more entries with the same key are chained through `nextSame`
--   built, shown  how many entries there are; how many indices the current pass showed
--   seen, seenN   with a key and a Lua model: the items whose keys the last pass counted (seen[i]) and how many (nil:
--                 none to compare with); seenKeyFn is the key function they were counted with, seenNumeric whether
--                 the model was a number
--   atIndex       with a list model: [index] = the keyed entry shown at the index (see listRange)
--   counts, out   scratch tables of listCount and listRange
-- An entry is { item, key, node, pass } (see buildDelegate). An entry the model no longer has is dropped as soon as
-- that is known cheaply: an index past the end or whose item changed, and with a key, a key gone from a model of at
-- most LIST_KEEP items (counted again only when an item changed: a key is a function of its item and index). Beyond
-- that the cache keeps at most max(cacheSize, 4 x shown) entries (the C++ element's `cacheSize`, LIST_KEEP by
-- default), dropping the ones shown longest ago. With a list model, an entry is also dropped when its item isn't the
-- row's any more (the row changed), and a pass at an unchanged revision drops nothing.
local LIST_KEEP = 256

-- Entry `c` of a ListView's cache is gone (the caller unlinked it).
local function dropEntry(st, c)
    st.built = st.built - 1
    st.atIndex = nil
    dropped(c.node)
end

-- Drops the keyed entries that `keep(entry, arg)` rejects, keeping the order of each key's chain.
local function filterKeyed(st, keep, arg)
    for k, head in pairs(st.keyed) do
        local newHead, tail = nil, nil
        local c = head
        while c ~= nil do
            local nextC = c.nextSame
            c.nextSame = nil
            if keep(c, arg) then
                if tail then tail.nextSame = c else newHead = c end
                tail = c
            else
                dropEntry(st, c)
            end
            c = nextC
        end
        st.keyed[k] = newHead -- a key being traversed: assigning it (nil included) is allowed
    end
end

-- Keeps about the `keep` entries shown most recently.
local function trimView(st, keep)
    local all = {}
    for _, c in pairs(st.cache) do all[#all + 1] = c end
    for _, head in pairs(st.keyed) do
        local c = head
        while c ~= nil do all[#all + 1] = c; c = c.nextSame end
    end
    if #all <= keep then return end
    table.sort(all, function(a, b) return a.pass > b.pass end)
    local cut = all[keep + 1].pass -- what was shown no later than this goes (ties too)
    for i, c in pairs(st.cache) do
        if c.pass <= cut then st.cache[i] = nil; dropEntry(st, c) end
    end
    filterKeyed(st, function(c, last) return c.pass > last end, cut)
end

-- filterKeyed's `keep` for a count of the model's keys (counts[key] = how many items have it): keeps that many entries
-- of each key.
local function keepCounted(c, counts)
    local left = counts[c.key]
    if not left or left == 0 then return false end
    counts[c.key] = left - 1
    return true
end
local function keepNone() return false end

-- Whether the model has the items the last count saw (st.seen), counted with the same key function: then every item
-- has the key it had, and counting would drop nothing. Records the items for the next call otherwise. A numeric
-- model's items are its indices.
local function sameItems(st, model, n, keyFn)
    local same = st.seenN == n and st.seenKeyFn == keyFn and st.seenNumeric == (model == nil)
    if model ~= nil then
        local seen = st.seen
        if seen == nil then
            seen = {}
            st.seen = seen
        end
        for i = 1, n do
            local item = model[i]
            if seen[i] ~= item then -- a NaN item never matches: counted every call (right, if slow)
                same = false
                seen[i] = item
            end
        end
        for i = n + 1, st.seenN or 0 do seen[i] = nil end
    end
    st.seenN, st.seenKeyFn, st.seenNumeric = n, keyFn, model == nil
    return same
end

-- __count(self, cacheSize): resolves the model for this render's __range calls, drops the entries it no longer has
-- (keeping at most max(cacheSize, 4 x shown)), and returns its length and, for a C++ list model, the model (the C++
-- element follows its rows' heights through it).
local function listCount(self, cacheSize)
    local model, n, fns = resolveModel(self)
    local st = rawget(self, "__view")
    if not st then
        st = { cache = {}, keyed = {}, built = 0, pass = 0, shown = 0, n = 0 }
        rawset(self, "__view", st)
    end
    local rawKey = rawget(self, "key")
    if type(rawKey) ~= "function" then rawKey = false end
    local keyFn, modelKeys = keyFunction(self, model, fns, st)
    local rev = fns and fns.revision(model)
    local stable = fns ~= nil and st.model == model and st.revision == rev and st.n == n and st.rawKey == rawKey
    local counted = false
    if stable then
        -- A list model that didn't change since the last pass: every entry still is what it was, and at its index.
    elseif keyFn ~= nil then
        for i, c in pairs(st.cache) do st.cache[i] = nil; dropEntry(st, c) end -- `key` was set since
        -- A small model: count its keys, and drop the entries past each key's count. A Lua model with the items it
        -- had at the last count needs no count (a plain table model's keys would be asked for every frame). A list
        -- model changed (it isn't stable), and its own keys need no item: its rows aren't converted for this.
        if n <= LIST_KEEP and st.built > 0 then
            counted = fns == nil
            if not counted or not sameItems(st, model, n, keyFn) then
                local counts = st.counts or {}
                st.counts = nil -- taken while in use: a key function that renders this list again gets its own
                for i = 1, n do
                    local k = modelKeys and fns.key(model, i) or nil
                    if k == nil then
                        local item
                        if model then item = model[i] else item = i end
                        k = keyOf(self, keyFn, item, i)
                    end
                    counts[k] = (counts[k] or 0) + 1
                end
                filterKeyed(st, keepCounted, counts)
                for k in pairs(counts) do counts[k] = nil end
                st.counts = counts
            end
        end
    else
        if next(st.keyed) ~= nil then filterKeyed(st, keepNone) end -- `key` was removed
        if model ~= nil then
            for i, c in pairs(st.cache) do
                if i > n or c.item ~= model[i] then st.cache[i] = nil; dropEntry(st, c) end
            end
        elseif n < st.n then
            for i, c in pairs(st.cache) do
                if i > n then st.cache[i] = nil; dropEntry(st, c) end
            end
        end
    end
    if math.type(cacheSize) ~= "integer" or cacheSize < 0 then cacheSize = LIST_KEEP end
    local limit = math.max(cacheSize, 4 * st.shown)
    if st.built > limit then trimView(st, limit * 3 // 4) end
    -- The items seen are what the next sameItems compares with only when this pass counted them: a pass without a
    -- count (a bigger model, no entries, another kind of model) may build entries for other keys.
    if not counted then st.seenN = nil end
    st.model, st.n, st.fns, st.keyFn, st.revision, st.rawKey = model, n, fns, keyFn, rev, rawKey
    st.stable = stable
    local atIndex = st.atIndex
    if not stable and atIndex ~= nil then
        for i in pairs(atIndex) do atIndex[i] = nil end
    end
    st.pass = st.pass + 1
    st.shown = 0
    if fns ~= nil then return n, model end
    return n
end

-- __range(self, first, last): the delegates for model indices first..last (1-based), built when they aren't cached;
-- false for a delegate that returned nil. Called after __count, in the same render. The list is the view's, reused by
-- its next __range call (the C++ element reads it before that).
local function listRange(self, first, last)
    local st = rawget(self, "__view")
    if not st then return {} end
    local out = st.out or {}
    st.out = nil -- taken while in use: a delegate whose builder runs __range of this list again gets its own
    local model, pass, keyFn = st.model, st.pass, st.keyFn
    if last > st.n then last = st.n end
    -- A list model may have changed since __count (a delegate that edits it): its rows past the end are gone, and an
    -- entry whose row changed (another item) is rebuilt.
    local fresh = st.fns ~= nil
    -- A stable pass (see listCount) whose model is still at that revision: the entry shown at an index last time is
    -- the one for it now, found without reading the row or its key (atIndex: [index] = entry, keyed entries only;
    -- emptied by any change).
    local stable = false
    if fresh then
        local now = #model
        if last > now then last = now end
        stable = st.stable and st.fns.revision(model) == st.revision
    end
    -- (Only a list model's pass can be stable: atIndex is kept for those only.)
    local atIndex = st.atIndex
    if atIndex == nil and keyFn ~= nil and fresh then
        atIndex = {}
        st.atIndex = atIndex
    end
    for i = first, last do
        local c
        if stable then
            if keyFn ~= nil then c = atIndex[i] else c = st.cache[i] end
            if c ~= nil and c.pass == pass then c = nil end
        end
        if c ~= nil then
            -- kept as it is
        elseif keyFn ~= nil then
            local item
            if model then item = model[i] else item = i end
            -- The first entry with the item's key that this pass hasn't shown yet (repeated keys get one each).
            local k = keyOf(self, keyFn, item, i)
            local tail
            c = st.keyed[k]
            while c ~= nil and c.pass == pass do tail = c; c = c.nextSame end
            if c == nil then
                c = buildDelegate(self, item, i, k)
                st.built = st.built + 1
                if tail then tail.nextSame = c else st.keyed[k] = c end
            elseif fresh and c.item ~= item then
                -- Its row changed: a new delegate takes the entry's place in the key's chain.
                local nc = buildDelegate(self, item, i, k)
                nc.nextSame, c.nextSame = c.nextSame, nil
                if tail then tail.nextSame = nc else st.keyed[k] = nc end
                dropped(c.node)
                c = nc
            else
                c.item = item
            end
            if atIndex ~= nil then atIndex[i] = c end
        else
            local item
            if model then item = model[i] else item = i end
            c = st.cache[i]
            if c ~= nil and fresh and c.item ~= item then
                st.cache[i] = nil
                dropEntry(st, c)
                c = nil
            end
            if c == nil then
                c = buildDelegate(self, item, i, nil)
                st.built = st.built + 1
                st.cache[i] = c
            end
        end
        c.pass = pass
        out[i - first + 1] = c.node
    end
    local count = last >= first and last - first + 1 or 0
    for j = #out, count + 1, -1 do out[j] = nil end -- what the last call returned past this one's
    st.shown = st.shown + count
    st.out = out
    return out
end

--- ListView { model = ..., delegate = ..., height = 300, spacing = 4 } — a scrolling Repeater that builds only the
--- delegates in view (see listCount). Without a delegate it shows its own children.
function ui.ListView(p)
    checkProps("ListView", p)
    p.__type = "ListView"
    -- Read-only, written back by the C++ element when it changes: 0 until then.
    if rawget(p, "firstVisibleIndex") == nil then rawset(p, "firstVisibleIndex", 0) end
    -- The C++ instance now, like ui.element's: its methods (positionViewAtIndex) work before the first render.
    if types ~= nil then types.attach(p) end
    if p.delegate then
        p.__count = listCount
        p.__range = listRange
    end
    return finishElement(p)
end

--- If { condition = function() ... end, ElementA, ElementB, otherwise = ElementC }
function ui.If(p)
    checkProps("If", p)
    p.__type = "If"
    p.__inline = true
    local others = p.otherwise and { p.otherwise } or EMPTY
    local animates = hasPresence(p) or (isElement(p.otherwise) and hasPresence(p.otherwise))
    for i = 1, lastIndex(p) do
        local c = rawget(p, i)
        if isElement(c) and hasPresence(c) then animates = true end
    end
    if animates then p.__animates = true end
    p.__children = function(self)
        return presenceList(self, resolve(self, self.condition) and self or others)
    end
    return finishElement(p)
end

-- Shows `item` in `box` (the one-element child list of a Loader or Responsive `self`): parents it, and marks the
-- one it replaces as dropped.
local function show(self, box, item)
    if box[1] == item then return end
    if box[1] ~= nil then dropped(box[1]) end
    box[1] = item
    setParent(item, holder(self))
end

--- Loader { item = function() return pages[s.page] end } — shows one element.
function ui.Loader(p)
    checkProps("Loader", p)
    p.__type = "Loader"
    p.__inline = true
    local box = {}
    p.__box = box
    if hasPresence(p) then p.__animates = true end
    -- Its calls, and the one that showed the current item: an item replaced on the call after the one that showed it
    -- (an item function that builds a new element on every call) is dropped without an exit, and the new one doesn't
    -- enter (see presenceList's `swap`).
    local calls, shownAt = 0, 0
    p.__children = function(self)
        local item = resolve(self, self.item)
        calls = calls + 1
        local old = box[1]
        if item ~= old then
            if isElement(item) and rawget(self, "__animates") ~= true and hasPresence(item) then
                rawset(self, "__animates", true)
            end
            if shownAt == calls - 1 then noteReplaced(self, old, item) end
            shownAt = calls
        end
        show(self, box, item)
        return presenceList(self, box)
    end
    return finishElement(p)
end

--- Material 3 window size classes, smallest first.
ui.SIZE_CLASSES = { "compact", "medium", "expanded", "large", "extraLarge" }
local SIZE_INDEX = {}
for i, name in ipairs(ui.SIZE_CLASSES) do SIZE_INDEX[name] = i end

--- The value `p` defines for size class `class`: p[class] if set, else the nearest
--- smaller class that is set, else the smallest one that is set. `false` counts as
--- set (it means "nothing" for that class). Returns nil when no class is set.
function ui.pickSizeClass(p, class)
    local i = SIZE_INDEX[class] or 1
    for j = i, 1, -1 do
        local v = p[ui.SIZE_CLASSES[j]]
        if v ~= nil then return v end
    end
    for j = i + 1, #ui.SIZE_CLASSES do
        local v = p[ui.SIZE_CLASSES[j]]
        if v ~= nil then return v end
    end
    return nil
end

--- Responsive { compact = A, medium = B, expanded = C, large = D, extraLarge = E }
--- shows the element for the current window size class (see ui.sizeClass), falling
--- back to the nearest smaller class that is given. Inline, like Loader. The
--- elements are built once, so their state survives switching between classes.
function ui.Responsive(p)
    checkProps("Responsive", p)
    p.__type = "Responsive"
    p.__inline = true
    local box = {}
    p.__box = box
    p.__children = function(self)
        local v = ui.pickSizeClass(self, ui.sizeClass())
        if type(v) == "function" then v = resolve(self, v) end
        if type(v) == "table" and rawget(v, "__bind") then
            -- Not an element: a class takes an element, false or a function (which may read the state itself).
            ui.reportError("Responsive: a size class takes an element, false or a function, not a bind")
            v = nil
        end
        show(self, box, type(v) == "table" and v or nil)
        return box
    end
    return finishElement(p)
end

-------------------------------------------------------------------------------
-- Theme (decided entirely on the Lua side)
-------------------------------------------------------------------------------

--[[
  ui.theme {
      design    = "material",   -- the skin that draws the controls: "material", "fluent", or one the app registered (registerSkin)
      tokens    = { controlHeight = 32, controlRadius = 4 },  -- override the design's metrics (Fluent draws with them)
      preset    = "material",   -- or "imgui-dark" | "imgui-light" | "imgui-classic"
      seed      = "#6750A4",    -- Material 3 scheme is generated from this color
      dark      = true,
      spacing   = 8,            -- base spacing unit (dp)
      fontScale = 1.0,
      shape     = { extraSmall = 4, small = 8, medium = 12, large = 16, extraLarge = 28 },
      colors    = { primary = "#FF5722", surface = "#101010" },   -- override any role
      imgui     = { WindowBg = "#000000" },                      -- override raw ImGuiCol_*
      style     = { FrameRounding = 6, ItemSpacing = { 10, 6 } }, -- override raw ImGuiStyle fields
      fonts     = {                     -- resource names, full or relative to this script's folder; unset: Roboto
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
    ui.__theme = t
    return native.setTheme(t, script)
end

function ui.theme(t)
    return applyTheme(t, callingScript(1) or ui.__script or "app:/")
end

--- Current color scheme as { role = "#RRGGBB" }.
function ui.scheme() return native.scheme() end

--- Scheme a theme table *would* produce, without applying it.
function ui.schemeFor(t) return native.schemeFor(t) end

-- The theme is the app's: a themeState made in a component instance re-applies on every change also once the instance
-- is gone, so its watcher is an app record (appRecord), not one of the instance (as ui.watch's would be).
local function themeStateFor(init, script)
    local s = ui.state(init)
    local function apply() applyTheme(ui.raw(s), script) end
    addWatcher(watchers[s], "*", appRecord(apply))
    apply()
    return s
end

--- A ui.state whose every change re-applies it as the theme. Bind switches,
--- color pickers, sliders... directly to it.
function ui.themeState(init)
    return themeStateFor(init, callingScript(1) or ui.__script or "app:/")
end

ui.color = {
    mix = native.mix,        -- mix(a, b, t)
    tone = native.tone,      -- tone(color, 0..100)  (Material tone of the color's hue)
    alpha = native.alpha,    -- alpha(color, a)
    resolve = native.color,  -- resolve("primary") -> "#RRGGBB"
}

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
-- Async: futures, async/await
-------------------------------------------------------------------------------

-- A future is a value that arrives later. Its table holds `state` ("pending", "done", "failed", "cancelled"), `value`
-- (the first value, once done), `error` (once failed; "cancelled" once cancelled) and `progress` (the last progress
-- reported while pending, or nil), which bindings read like any field. Internal fields: __values (table.pack of every
-- value), __handlers (functions called with the future when it settles), __onProgress (functions called with each
-- progress), __consumers (how many handlers take its outcome: next/catch, await, all, a C++ future), __cancel (what
-- cancel() also stops: a C++ job, a timer, an async function), __waiting (the future a next/catch future waits on,
-- released when it is cancelled), __handled (something takes its outcome: an awaiter, next/catch, all, a C++
-- handler), __resolvable (made by future()), __core (the C++ future it was pushed from or read into: a userdata C++
-- reads back), __cxx (pushed from C++: cancel() cancels the C++ side first), __link (pushed from C++: the function C++
-- settles it through, which C++ may not keep itself), __adopters (read into C++: the links C++ cancels it through, kept
-- only by the future), __trace (a Lua error's traceback, for the report).
--
-- Handlers run synchronously when a future settles: an awaiting coroutine resumes inside the resolve(), the timer or
-- the posted C++ function that settled it, inside a frame or outside one. Settling requests a frame.
--
-- Cancellation flows down and, when nothing else waits, up: a cancelled future cancels the futures next/catch made
-- from it (their handlers don't run: cancelling isn't an error), and an await on it raises "cancelled". Cancelling a
-- future that waits on others (next/catch, an async function, all) releases them: each one nothing else consumes is
-- cancelled too (release).
local FUTURE_METHODS = {}
local FUTURE = { __index = FUTURE_METHODS, __name = "future" }
-- C++ tells a Lua future (a method argument of type imlui::Future<T>) by this metatable.
debug.getregistry()["imlui.future"] = FUTURE

local function isFuture(v) return getmetatable(v) == FUTURE end
local function newFuture() return setmetatable({ state = "pending" }, FUTURE) end

-- Rejections that nothing handled when they happened. ui.__tick reports those still unhandled at the next frame, so
-- code that attaches a handler right after (in the same posted function or handler) isn't reported.
local unhandled = {}

local function reportUnhandled()
    local list = unhandled
    unhandled = {}
    for _, f in ipairs(list) do
        if not f.__handled then ui.reportError("unhandled future rejection: " .. (f.__trace or display(f.error))) end
    end
end

-- The future each owned entry of a future's handler or progress list works for (see onSettle): [fn] = owner. Weak keys:
-- an entry goes with its function.
local entryOwner = setmetatable({}, WEAK_KEYS)

-- Whether entry `fn` still has something to do: it has no owner, or its owner is pending.
local function wanted(fn)
    local owner = entryOwner[fn]
    return owner == nil or owner.state == "pending"
end

-- Appends `fn` (owned by future `owner`, if given) to `list`, a future's __handlers or __onProgress. Each time the list
-- has doubled since it was last compacted, the entries whose owner settled meanwhile go first (not while the list is
-- being run): a long-pending future that timeouts come and go on (`timeout(ready, 50)` every second for hours) keeps
-- about the entries of the consumers still waiting, not one per consumer it ever had. The others keep their order.
local function addEntry(list, fn, owner)
    if owner ~= nil then entryOwner[fn] = owner end
    local n = #list
    if n >= (list.pruneAt or 8) and list.busy == nil then
        local j = 0
        for i = 1, n do
            local e = list[i]
            if wanted(e) then
                j = j + 1
                list[j] = e
            end
        end
        for i = j + 1, n do list[i] = nil end
        n = j
        list.pruneAt = math.max(8, 2 * n)
    end
    list[n + 1] = fn
end

-- Settles `f` as `state` with the values (done) or the error (failed, cancelled) in `...`, once. Returns whether it did.
local function settle(f, state, ...)
    if f.state ~= "pending" then return false end
    f.state = state
    if state == "done" then
        f.__values = table.pack(...)
        f.value = (...)
    else
        f.error = (...)
        if state == "failed" and not f.__handled then unhandled[#unhandled + 1] = f end
    end
    f.__cancel = nil
    f.__waiting = nil
    f.__onProgress = nil
    local handlers = f.__handlers
    f.__handlers = nil
    native.requestFrame(0)
    if handlers then
        for _, fn in ipairs(handlers) do
            if wanted(fn) then callReporting(fn, f) end
        end
    end
    return true
end

-- Calls fn(f) once `f` settled: now when it is. Marks the outcome handled and counts a consumer. `owner`: the future
-- fn settles (a next() future, a timeout, all, race, an async function's), which fn is for: once `owner` settled
-- (cancelled, timed out) while `f` is pending, fn is skipped, and dropped (see addEntry).
local function onSettle(f, fn, owner)
    f.__handled = true
    f.__consumers = (f.__consumers or 0) + 1
    if f.state ~= "pending" then return fn(f) end
    local handlers = f.__handlers
    if handlers == nil then
        handlers = {}
        f.__handlers = handlers
    end
    addEntry(handlers, fn, owner)
end

-- Adds progress handler `fn` to pending `f`: called with each progress `f` reports until it settles, or until `owner`
-- (the future fn forwards the progress to, if given) settles.
local function addProgress(f, fn, owner)
    local list = f.__onProgress
    if list == nil then
        list = {}
        f.__onProgress = list
    end
    addEntry(list, fn, owner)
end

-- A consumer of pending `f` no longer needs it: cancels `f` once no consumer is left.
local function release(f)
    if f.state ~= "pending" then return end
    local n = (f.__consumers or 1) - 1
    f.__consumers = n
    if n <= 0 then FUTURE_METHODS.cancel(f) end
end

-- Reports `value` as the progress of pending `f`: sets f.progress, calls the onProgress handlers. Returns whether it
-- did.
local function reportProgress(f, value)
    if f.state ~= "pending" then return false end
    f.progress = value
    native.requestFrame(0)
    local list = f.__onProgress
    if list then
        -- Not compacted while it runs (by a handler that adds one), so the indices hold.
        list.busy = (list.busy or 0) + 1
        for i = 1, #list do
            if f.state ~= "pending" then break end -- a handler settled it
            local fn = list[i]
            if wanted(fn) then callReporting(fn, value) end
        end
        list.busy = list.busy > 1 and list.busy - 1 or nil
    end
    return true
end

-- Settles pending `g` the way settled `f` did.
local function settleLike(g, f)
    if f.state == "done" then
        settle(g, "done", table.unpack(f.__values, 1, f.__values.n))
    else
        g.__trace = f.__trace
        settle(g, f.state, f.error)
    end
end

-- Settles `g` the way `f` settles (and waits on it: cancelling `g` releases `f`).
local function follow(g, f)
    if g.state == "pending" then g.__waiting = f end
    onSettle(f, function() settleLike(g, f) end, g)
end

-- The traceback of the last error a handler raised (xpcall's message handler keeps the error value itself).
local lastTrace
local function keepTrace(err)
    lastTrace = type(err) == "string" and debug.traceback(err, 2) or nil
    return err
end

-- Settles `g` with the outcome of xpcall(handler, keepTrace, ...): its results, the future it returned (followed), or
-- its error.
local function settleWith(g, ok, ...)
    if not ok then
        g.__trace = lastTrace
        settle(g, "failed", (...))
    elseif select("#", ...) == 1 and isFuture((...)) then
        follow(g, (...))
    else
        settle(g, "done", ...)
    end
end

local function checkFuture(f, method)
    if not isFuture(f) then error(("%s: call it on a future (f:%s(...)), got %s"):format(method, method, type(f)), 3) end
end
local function checkHandler(fn, method, what)
    if fn ~= nil and type(fn) ~= "function" then
        error(("%s: %s must be a function or nil, got %s"):format(method, what, type(fn)), 3)
    end
end

--- f:next(onValue, onError) -> future. When `f` is done, onValue(values...); when it failed, onError(error). The new
--- future settles with what the handler returns (a future it returns is followed), or fails with what it raises. A
--- missing handler passes the outcome on. When `f` is cancelled, so is the new future (no handler runs). Cancelling
--- the new future releases what it waits on (`f`, or the future a handler returned): cancelled unless something else
--- consumes it. Handlers run in the scope they were set in.
function FUTURE_METHODS:next(onValue, onError)
    checkFuture(self, "next")
    checkHandler(onValue, "next", "onValue")
    checkHandler(onError, "next", "onError")
    if onValue then onValue = inCurrentScope(onValue) end
    if onError then onError = inCurrentScope(onError) end
    local g = newFuture()
    g.__waiting = self
    onSettle(self, function(f)
        if f.state == "done" then
            if onValue then
                settleWith(g, xpcall(onValue, keepTrace, table.unpack(f.__values, 1, f.__values.n)))
            else
                follow(g, f)
            end
        elseif f.state == "cancelled" then
            settle(g, "cancelled", "cancelled")
        elseif onError then
            settleWith(g, xpcall(onError, keepTrace, f.error))
        else
            follow(g, f)
        end
    end, g)
    return g
end

--- f:catch(onError) -> future: f:next(nil, onError).
function FUTURE_METHODS:catch(onError)
    checkFuture(self, "catch")
    checkHandler(onError, "catch", "onError")
    return self:next(nil, onError)
end

--- f:cancel() -> boolean. Settles a pending future as cancelled (error "cancelled"), which cancels the futures next()
--- made from it, and stops what it waits on: the C++ work behind it, a sleep's timer, an async function (and the
--- future it awaits, released), all()'s inputs (released), next()'s source (released). False when `f` already settled.
function FUTURE_METHODS:cancel()
    checkFuture(self, "cancel")
    if self.state ~= "pending" then return false end
    local stop, waiting = self.__cancel, self.__waiting
    if rawget(self, "__cxx") then
        -- A C++ future settles first, running its C++ handlers (Future::onSettled, whenSettled, notifyWhenSettled)
        -- before the Lua future's awaiters and next() handlers, as when C++ settles it. It doesn't tell this state
        -- (the canceller cancels without its link; other states holding it are told), so settling here is the only
        -- settle, unless a C++ handler cancelled
        -- it from Lua meanwhile: then this one does nothing.
        if stop then callReporting(stop) end
        settle(self, "cancelled", "cancelled")
    else
        settle(self, "cancelled", "cancelled")
        if stop then callReporting(stop) end
    end
    if waiting then callReporting(release, waiting) end
    return true
end

--- f:onProgress(fn) -> f. Calls fn(progress) at each progress `f` reports from now until it settles (a C++ job's,
--- coalesced to at most one per loop iteration, or f:report()). The current one is f.progress. fn runs in the scope
--- onProgress was called in.
function FUTURE_METHODS:onProgress(fn)
    checkFuture(self, "onProgress")
    if type(fn) ~= "function" then error("onProgress: a function expected, got " .. type(fn), 2) end
    if self.state == "pending" then addProgress(self, inCurrentScope(fn)) end
    return self
end

--- f:report(progress) -> boolean: reports the progress (a number, by convention 0..1) of a future made by future().
--- False when it already settled.
function FUTURE_METHODS:report(value)
    checkFuture(self, "report")
    if not rawget(self, "__resolvable") then error("report: only a future made by future() takes progress", 2) end
    if type(value) ~= "number" then error("report: a number expected, got " .. type(value), 2) end
    return reportProgress(self, value)
end

--- f:resolve(values...) / f:reject(error) -> boolean: settle a future made by future(). False when it already settled.
function FUTURE_METHODS:resolve(...)
    checkFuture(self, "resolve")
    if not rawget(self, "__resolvable") then error("resolve: only a future made by future() can be resolved", 2) end
    return settle(self, "done", ...)
end
function FUTURE_METHODS:reject(err)
    checkFuture(self, "reject")
    if not rawget(self, "__resolvable") then error("reject: only a future made by future() can be rejected", 2) end
    return settle(self, "failed", err)
end

--- A pending future that the script settles with f:resolve(...) or f:reject(err).
function ui.future()
    local f = newFuture()
    f.__resolvable = true
    return f
end

-- The coroutine library's own functions: scripts get coroutine.create, resume, wrap and close that give each
-- coroutine a scope stack of its own (see coResume); the async functions' coroutines keep theirs in their task.
local rawCreate, rawResume, rawClose, rawStatus = coroutine.create, coroutine.resume, coroutine.close, coroutine.status

-- Async functions. tasks[coroutine] = { co, future, scopes = its scope stack, waiting = the future it awaits,
-- cancelled }. The stack starts with the scope the async function was called in (false: app level).
local tasks = setmetatable({}, { __mode = "k" })

-- Closes the coroutine of `task` (its pending to-be-closed variables, POP_SCOPEs included) with its scope stack in
-- place, and puts the current one back.
local function closeTask(task)
    local saved = scopes
    useScopes(task.scopes)
    rawClose(task.co) -- returns an error a __close raised; never raises
    useScopes(saved)
end

-- After a resume of `task`, with its scope stack still in place (`saved` is the resumer's): puts `saved` back and
-- settles the task's future when the body returned or raised. A body that yielded without await (coroutine.yield)
-- fails: nothing would ever resume it.
local function finish(task, saved, ok, ...)
    useScopes(saved)
    local co = task.co
    if rawStatus(co) == "dead" then
        tasks[co] = nil
        if ok then
            settle(task.future, "done", ...)
        else
            local err = (...)
            if type(err) == "string" then task.future.__trace = debug.traceback(co, err) end
            closeTask(task) -- closes its pending to-be-closed variables
            settle(task.future, "failed", err)
        end
    elseif task.waiting == nil and not task.cancelled then
        tasks[co] = nil
        closeTask(task)
        settle(task.future, "failed", "async: the function yielded with coroutine.yield; use await")
    end
end

-- Resumes `task` with `...`, with its own scope stack in place (the scope it was started in, and those it entered).
local function step(task, ...)
    task.waiting = nil
    local saved = scopes
    useScopes(task.scopes)
    return finish(task, saved, rawResume(task.co, ...)) -- resume never raises: `saved` is always put back
end

--- async(fn) -> function. Calling the result runs fn(...) in a new coroutine, which may `await`, and returns a future
--- of fn's results right away (when fn first awaits). An error fn raises fails the future. Cancelling the future
--- stops the coroutine where it waits (its to-be-closed variables are closed) and releases the future it awaits.
--- The coroutine runs in the scope async's result was called in, like a timer.
function ui.async(fn)
    if type(fn) ~= "function" then error("async: a function expected, got " .. type(fn), 2) end
    return function(...)
        local f = newFuture()
        local task = { co = rawCreate(fn), future = f, scopes = { scopes[#scopes] or false } }
        tasks[task.co] = task
        f.__cancel = function()
            task.cancelled = true
            tasks[task.co] = nil
            local waiting = task.waiting
            task.waiting = nil
            if waiting then release(waiting) end
            if rawStatus(task.co) == "suspended" then closeTask(task) end
        end
        step(task, ...)
        return f
    end
end

--- await(f) -> values... Inside an async function: waits until future `f` settles (the coroutine yields; the UI keeps
--- running), then returns its values, or raises its error (catchable with pcall; "cancelled" for a cancelled one). A
--- value that isn't a future is returned as is. Raises outside an async function.
function ui.await(f)
    local task = tasks[coroutine.running()]
    if task == nil then error("await: not inside an async function (wrap the caller in async(fn))", 2) end
    if not isFuture(f) then return f end
    if f.state == "pending" then
        task.waiting = f
        onSettle(f, function()
            -- Not once the task's future settled: cancel() settles it (running its handlers) before it stops the
            -- task, and a handler that settles `f` must not resume a cancelled function.
            if not task.cancelled and task.future.state == "pending" then step(task) end
        end, task.future)
        coroutine.yield()
    else
        f.__handled = true
    end
    if f.state == "done" then return table.unpack(f.__values, 1, f.__values.n) end
    error(f.error, 0)
end

-- Plain coroutines. coScopes[co] is the scope stack of a coroutine a script created, swapped in while it runs, as an
-- async function's is: it starts with the scope the coroutine was created in (false: app level), and a coroutine that
-- yields inside a scope (a component's builder, a handler) keeps the scope to itself instead of leaving it on the
-- resumer's stack, where the code after the resume would run in it and the coroutine's pop, once it resumes, would
-- pop the resumer's scope. A coroutine without one (an async function's, the main thread) runs on the resumer's.
local coScopes = setmetatable({}, { __mode = "k" })

-- Puts the resumer's stack `saved` back and returns the results of the resume or close.
local function coRestore(saved, ...)
    useScopes(saved)
    return ...
end

local function coCreate(fn)
    if type(fn) ~= "function" then error("bad argument #1 to 'create' (function expected)", 2) end
    local co = rawCreate(fn)
    coScopes[co] = { scopes[#scopes] or false }
    return co
end

-- coroutine.resume with the coroutine's own scope stack in place. Neither resume nor this raises once `co` is a
-- coroutine, so the resumer's stack is always put back.
local function coResume(co, ...)
    if type(co) ~= "thread" then error("bad argument #1 to 'resume' (coroutine expected)", 2) end
    local own = coScopes[co]
    if own == nil or own == scopes then return rawResume(co, ...) end
    local saved = scopes
    useScopes(own)
    return coRestore(saved, rawResume(co, ...))
end

-- coroutine.close with the coroutine's own stack in place, for the pops of its pending POP_SCOPEs. A coroutine that
-- is running or resuming another one can't be closed: close raises, with the stack left as it is.
local function coClose(co)
    if type(co) ~= "thread" then error("bad argument #1 to 'close' (coroutine expected)", 2) end
    local own = coScopes[co]
    local status = rawStatus(co)
    if own == nil or own == scopes or (status ~= "suspended" and status ~= "dead") then return rawClose(co) end
    local saved = scopes
    useScopes(own)
    return coRestore(saved, rawClose(co))
end

-- The results of a coroutine.wrap function's resume: its values, or its error raised in the caller, like Lua's own
-- wrap: a coroutine that raised is closed first (an error its __close raises replaces the error) and a string error
-- gets the caller's position. Tail-called, so level 2 is the wrap function's caller.
local function wrapResults(co, ok, ...)
    if ok then return ... end
    local err = ...
    if rawStatus(co) == "dead" then
        local closed, closeErr = coClose(co)
        if not closed then err = closeErr end
    end
    error(err, type(err) == "string" and 2 or 0)
end

local function coWrap(fn)
    if type(fn) ~= "function" then error("bad argument #1 to 'wrap' (function expected)", 2) end
    local co = coCreate(fn)
    return function(...) return wrapResults(co, coResume(co, ...)) end
end

coroutine.create, coroutine.resume, coroutine.close, coroutine.wrap = coCreate, coResume, coClose, coWrap

--- sleep(ms) -> future, done after `ms` milliseconds (a timer, like setTimeout). Cancelling it clears the timer.
function ui.sleep(ms)
    if ms == nil then ms = 0 end
    checkDelay("sleep", ms)
    local f = newFuture()
    local id = addTimer(function() settle(f, "done") end, ms, false, false)
    f.__cancel = function() ui.clearTimer(id) end
    return f
end

--- all({f1, f2, ...}) -> future of the list of their values (the first value of each), in order. Fails or is cancelled
--- like the first input that fails or is cancelled; then the other inputs are released (each one nothing else consumes
--- is cancelled), as they are when it is cancelled. Values that aren't futures are taken as they are.
function ui.all(list)
    if type(list) ~= "table" then error("all: a list of futures expected, got " .. type(list), 2) end
    local n = list.n or lastIndex(list) -- a nil among the inputs (`{ a, nil, c }`) is a value too
    local f = newFuture()
    local results, left = { n = n }, n
    -- The inputs, kept apart from `list` (the script may change it). Releasing a settled one does nothing.
    local inputs = {}
    for i = 1, n do
        if isFuture(list[i]) then inputs[#inputs + 1] = list[i] end
    end
    local function releaseAll()
        for _, item in ipairs(inputs) do release(item) end
    end
    -- Until every input has its handler (and so counts all as a consumer), a failure releases nothing: the release
    -- after the loop does.
    local armed = false
    for i = 1, n do
        local item = list[i]
        if isFuture(item) then
            onSettle(item, function()
                if f.state ~= "pending" then return end
                if item.state == "done" then
                    results[i] = item.value
                    left = left - 1
                    if left == 0 then settle(f, "done", results) end
                else
                    f.__trace = item.__trace
                    settle(f, item.state, item.error)
                    if armed then releaseAll() end
                end
            end, f)
        else
            results[i] = item
            left = left - 1
        end
    end
    armed = true
    if f.state == "pending" then
        if left == 0 then
            settle(f, "done", results)
        else
            f.__cancel = releaseAll
        end
    elseif f.state ~= "done" then
        releaseAll() -- an input had failed or been cancelled already
    end
    return f
end

--- timeout(f, ms) -> future that settles like `f` (with its values, and its progress), unless `f` is still pending
--- after `ms` milliseconds: then it fails with "timed out after <ms> ms" and releases `f` (cancelled unless something
--- else consumes it). Cancelling it clears the timer and releases `f`. `ms` is checked like sleep's.
function ui.timeout(f, ms)
    if not isFuture(f) then error("timeout: a future expected, got " .. type(f), 2) end
    checkDelay("timeout", ms)
    local g = newFuture()
    local id
    g.__waiting = f
    onSettle(f, function()
        if id then ui.clearTimer(id) end
        if g.state == "pending" then settleLike(g, f) end
    end, g)
    if g.state == "pending" then
        if f.progress ~= nil then g.progress = f.progress end
        addProgress(f, function(value) reportProgress(g, value) end, g)
        id = addTimer(function()
            if settle(g, "failed", ("timed out after %g ms"):format(ms)) then release(f) end
        end, ms, false, false)
        g.__cancel = function() ui.clearTimer(id) end
    end
    return g
end

--- race({f1, f2, ...}) -> future that settles like the first of them to settle, whichever way (done, failed or
--- cancelled); an input settled already, or a value that isn't a future, wins at once (the first in order). Then the
--- others are released (each one nothing else consumes is cancelled), as they are when the race is cancelled. An
--- empty list gives a cancelled future.
function ui.race(list)
    if type(list) ~= "table" then error("race: a list of futures expected, got " .. type(list), 2) end
    local n = list.n or lastIndex(list) -- a nil among the inputs (`{ a, nil, c }`) is a value too
    local g = newFuture()
    local inputs = {}
    for i = 1, n do
        if isFuture(list[i]) then inputs[#inputs + 1] = list[i] end
    end
    local function releaseAll(except)
        for _, f in ipairs(inputs) do
            if f ~= except then release(f) end
        end
    end
    local armed = false
    for _, f in ipairs(inputs) do
        onSettle(f, function()
            if armed and g.state == "pending" then
                settleLike(g, f)
                releaseAll(f)
            end
        end, g)
    end
    armed = true
    for i = 1, n do
        local item = list[i]
        if not isFuture(item) then
            settle(g, "done", item)
            releaseAll(nil)
            break
        elseif item.state ~= "pending" then
            settleLike(g, item)
            releaseAll(item)
            break
        end
    end
    if g.state == "pending" then
        if n == 0 then
            settle(g, "cancelled", "cancelled")
        else
            g.__cancel = function() releaseAll(nil) end
        end
    end
    return g
end

-- C++ futures (imlui::Future<T>, module imlui.types.future) push through this: a new future and its link, which C++
-- keeps (a LuaFunction) and calls on the main thread to settle it: link("done", value), link("failed", message,
-- handled), link("cancelled"), link("progress", value); link() returns the future. `canceller` (a C function) cancels
-- the C++ side when the script cancels; `core` (a userdata) lets C++ read the future back as itself. A settlement
-- passed after it applies at once.
function ui.__futureLink(canceller, core, ...)
    local f = newFuture()
    f.__cancel = canceller
    f.__core = core
    f.__cxx = true
    local function link(kind, ...)
        if kind == nil then return f end
        if kind == "progress" then
            reportProgress(f, (...))
        elseif kind == "failed" then
            local err, handled = ...
            if handled then f.__handled = true end
            settle(f, "failed", err)
        elseif kind == "cancelled" then
            settle(f, "cancelled", "cancelled")
        else
            settle(f, "done", ...)
        end
    end
    if select("#", ...) > 0 then link(...) end
    -- The future holds its link: C++ keeps it with the element whose method returned the future (not in the registry),
    -- which may go first while Lua still holds the future.
    f.__link = link
    return f, link
end

-- A Lua future read into C++ (a method argument of type imlui::Future<T>) that wasn't pushed from C++: the C++ future
-- follows it through `receiver` (a C function): receiver("done", values...), receiver("failed", message),
-- receiver("cancelled"), receiver("progress", value). Returns the link C++ keeps: link() returns the future,
-- link("cancelled") cancels it. `core` is set as f.__core unless it has one.
function ui.__futureAdopt(f, core, receiver)
    if f.__core == nil then f.__core = core end
    if f.state == "pending" then
        addProgress(f, function(value) receiver("progress", value) end)
        if f.progress ~= nil then receiver("progress", f.progress) end
    end
    onSettle(f, function()
        if f.state == "done" then
            receiver("done", table.unpack(f.__values, 1, f.__values.n))
        elseif f.state == "failed" then
            receiver("failed", display(f.error))
        else
            receiver("cancelled")
        end
    end)
    local function link(kind)
        if kind == nil then return f end
        if kind == "cancelled" then FUTURE_METHODS.cancel(f) end
    end
    -- The future holds the links (C++'s handle is weak): once Lua drops a pending future, nothing can settle it, and it
    -- goes with its receiver, whose finalizer cancels the C++ side.
    local adopters = f.__adopters
    if adopters == nil then
        adopters = {}
        f.__adopters = adopters
    end
    adopters[#adopters + 1] = link
    return link
end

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
    -- The tree holds what it shows now; ids no longer keep their elements (see `pinned`).
    if pinned[1] ~= nil then pinned = {} end
    rotatePresenceHold()
    if unhandled[1] ~= nil then reportUnhandled() end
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
---   ui.snackbar("Item removed", { action = "Undo", onAction = fn, duration = 4000, closable = false })
function ui.snackbar(text, opts)
    opts = opts or {}
    snack.text = text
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
ui.imguiVersion = native.imguiVersion
ui.quit = native.quit
ui.reload = native.reload
ui.setTitle = native.setTitle
ui.textSize = native.textSize

-- Scaling: sizes are in dp; dp -> pixels = monitor content scale * user zoom.
ui.zoom = native.zoom                       -- zoom() -> current (or pending) zoom factor
ui.setZoom = native.setZoom                 -- setZoom(z), clamped to 0.5..3, applied next frame
ui.dpiScale = native.dpiScale               -- dpiScale() -> effective dp -> pixel factor
ui.contentScale = native.contentScale       -- contentScale() -> monitor content scale
ui.setZoomShortcuts = native.setZoomShortcuts -- setZoomShortcuts(false) turns off Ctrl +/-/0/wheel

-- Culling: containers skip the children out of view (only their cached size is laid out). On by default.
ui.setCulling = native.setCulling           -- setCulling(false) renders every child, for debugging and comparison
ui.culling = native.culling                 -- culling() -> whether it's on

-- Window size (dp) and Material 3 window size classes.
ui.windowSize = native.windowSize           -- windowSize() -> w, h of the window in dp (pixels / dpiScale())
ui.sizeClass = native.sizeClass             -- sizeClass() -> "compact" | "medium" | "expanded" | "large" | "extraLarge"
ui.sizeClassFor = native.sizeClassFor       -- sizeClassFor(widthDp) -> name
ui.setWindowSize = native.setWindowSize     -- setWindowSize(w, h) in dp (times the content scale), after this frame

-- The window's caption actions and state, for an app that draws its own title bar (ApplicationWindow { titleBar = false },
-- TitleBar): minimize, maximize and restore apply after this frame; close quits as the OS's close button does.
ui.minimizeWindow = native.minimizeWindow
ui.maximizeWindow = native.maximizeWindow
ui.restoreWindow = native.restoreWindow
ui.toggleMaximizeWindow = native.toggleMaximizeWindow -- maximize, or restore when maximized
ui.closeWindow = native.closeWindow
ui.windowMaximized = native.windowMaximized -- windowMaximized() -> bool, as the frame began
ui.windowFocused = native.windowFocused     -- windowFocused() -> bool: the window is the active one

-------------------------------------------------------------------------------
-- Script environment & loading
-------------------------------------------------------------------------------

-- Lookup order for free names inside UI scripts: ui.*, Lua globals (C++
-- singletons are globals), app-level element ids (QML style: `nameField.text`;
-- ids in a component or delegate scope are in its `ids` table instead), then any
-- Capitalized name becomes an element constructor (so elements registered
-- from C++ just work; registered types get typed constructors).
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

-- The caches of the chunk environments (see chunkEnv), weak: a global a script assigns (a new key of ui.env) is
-- removed from them, so it takes precedence there as it does in ui.env.
local envCaches = setmetatable({}, { __mode = "k" })

-- Its own fields are the globals UI scripts assigned (`ui` is served by __index, so assigning it is a new key too).
ui.env = setmetatable({}, {
    __index = function(_, k)
        if k == "ui" then return ui end
        local v = ui[k]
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

    --- True when resource `name` is a file or a folder.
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
local function imageIn(props, script)
    if type(props) ~= "table" then props = { props } end
    props.__base = script
    return image(props)
end
function ui.Image(props)
    return imageIn(props, callingScript(1) or ui.__script or "app:/")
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
-- Script loading
-------------------------------------------------------------------------------

-- What a script loaded as a resource sees as `ui`: the ui table, with the functions that resolve relative names
-- (ui.resource.*, Image, theme, themeState) bound to `script`, so they work wherever its code runs, tail calls
-- included. Everything else reads and writes the ui table itself. Reads are a chain of tables (the empty proxy, then
-- `own`, then ui): no function runs for them. Returns the proxy and `own` (read it raw: its __index is ui).
local function scriptUi(script)
    local own = setmetatable({
        resource = resourceApi(function() return script end),
        Image = function(props) return imageIn(props, script) end,
        theme = function(t) return applyTheme(t, script) end,
        themeState = function(init) return themeStateFor(init, script) end,
    }, { __index = ui })
    return setmetatable({}, { __index = own, __newindex = ui }), own
end

-- The environment of a UI script loaded as resource `script` (the entry script, components): ui.env, except that
-- `ui` and the free names of the bound functions (Image, theme, ...) come from scriptUi(script). Globals it assigns
-- go to ui.env, so they're shared between scripts as before.
--
-- Free names are looked up every frame (bindings), so the lookup is short: the environment stays empty (every
-- assignment reaches ui.env) and reads go to a cache table, then to one function that does the whole lookup in
-- order: a global a script assigned (raw in ui.env), `ui` and the bound functions (scriptUi), ui, the Lua globals,
-- the app-level ids, an implicit constructor. The cache holds only what can't change behind it: `ui` and the bound
-- functions, which only a global of the same name could shadow, and assigning one removes them from every cache
-- (ui.env's __newindex). Everything else is looked up again each time, so ids, ui members and globals that change
-- are seen as before.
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
            if k == "ui" then v = scoped else v = rawget(own, k) end
            if v ~= nil then
                rawset(cache, k, v)
                return v
            end
            v = ui[k]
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
ui.import = require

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
    return chunk()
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
    -- frameCallbacks is a list (addRecord's `pruneAt` is a field of it, not a callback).
    return {
        timers = count(timers), frameCallbacks = #frameCallbacks, watchers = count(watchers),
        watchKeys = keys, stores = count(stores), connections = count(connections),
        modelConnections = count(modelConnections), appModelHolds = count(appModelHolds),
        scopeModelHolds = count(scopeModelHolds), inherited = count(inherited), scopeOf = count(scopeOf),
        ownedFns = count(ownedFns), unhandled = count(unhandled), tasks = count(tasks), coScopes = count(coScopes),
        envCaches = count(envCaches), pinned = count(pinned), scopes = count(scopes),
    }
end

return ui
