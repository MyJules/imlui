-- imlui._dsl.elements: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- Element ids and their scopes, the records that hold callbacks, error reports, parent links, bulk builds and the
-- element constructors (ui.element, the built-in types, ui.component).
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.elements is a part of the DSL, not a module: require \"imlui\"", 2) end
local native, debug, types, lastIndex = dsl.native, dsl.debug, dsl.types, dsl.lastIndex
local publicUi = dsl.publicUi -- ui without the DSL's internals: what scripts see (imlui.lua)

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

-- The scope stack, innermost last: { ids = table, path = see newScope }, or false for app level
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

-- A new scope for one instance of `kind` built by `fn` (a component's function, a delegate) inside the current scope.
-- Its `path` is where it sits among the scopes, for the stable keys of the UI states kept over a hot reload (see
-- uiStateKey): { kind, fn, slot, container id, up = the enclosing scope's path or false }, `slot` telling it from its
-- siblings (a component instance's `id`, a delegate's key or index; nil: none). The path holds no ids or callbacks,
-- so a scope's path keeps nothing of the enclosing scope alive but its own path (and function).
local function newScope(kind, fn, slot, container)
    local up = scopes[#scopes]
    return { ids = weakIds(), path = { kind, fn, slot, container, up = up and up.path or false } }
end

-- The description of `scope` in duplicate-id reports: "component (file:line)".
local function describeScope(scope)
    local kind, fn = scope.path[1], scope.path[2]
    local info = type(fn) == "function" and debug.getinfo(fn, "S")
    if info then return ("%s (%s:%d)"):format(kind, info.short_src, info.linedefined) end
    return kind
end

-- Registers element `el` under `id` in `scope` (nil: app level). The first element registered under an id keeps
-- it; another one is reported as a duplicate. The same element again is fine.
local function registerIn(scope, el, id)
    local ids = scope and scope.ids or ui.ids
    local existing = ids[id]
    if existing == el then return end
    if existing ~= nil then
        ui.reportError(("duplicate element id '%s' in %s; the first element keeps it"):format(
            tostring(id), scope and describeScope(scope) or "the app scope"))
        return
    end
    if scope == nil then ui.checkId(id) end
    ids[id] = el
    pinned[#pinned + 1] = el
end

-------------------------------------------------------------------------------
-- UI state across a hot reload
-------------------------------------------------------------------------------
-- An element with an `id` keeps its UI state (a ScrollView's scroll, a TreeNode's open state, a TabBar's tab:
-- Element::saveUiState) over a hot reload: by default for the types that have one (KEEPS_UI_STATE), and for any type
-- built with `keepUiState = true`; `keepUiState = false` opts out. It goes from the old Lua state's element to the new
-- one's (imlui.types.carried_ui_states). They are matched by a key that stays the same from one load of the script to the
-- next: the element's id and its scope path (newScope), each scope as its kind, its function's script (not its line,
-- which an edit above it moves) and its slot, outermost first. So the same element of two rows of a list, or of two
-- instances of a component that have ids, has a key of its own; two instances without an id share theirs, and the
-- second one built during the load doesn't keep its state (logged when it set `keepUiState = true`). C++ reads the elements from `uiStateOwners`
-- before the new state is made, and the new elements get their predecessors' state as they are built
-- (imlui.types.keepUiState). App-level ids are unique across the scripts (ui.ids), so the key has no script then.

local function sourceOf(fn)
    local info = type(fn) == "function" and debug.getinfo(fn, "S")
    return info and info.source or "?"
end

-- The stable key of element id `id` in `scope` (nil: app level).
local function uiStateKey(scope, id)
    local parts = {}
    local p = scope and scope.path
    while p do
        local slot = p[3] ~= nil and tostring(p[3]) or ""
        local container = p[4] ~= nil and tostring(p[4]) .. ":" or ""
        parts[#parts + 1] = ("%s@%s[%s%s]"):format(p[1], sourceOf(p[2]), container, slot)
        p = p.up
    end
    local n = #parts
    for i = 1, n // 2 do parts[i], parts[n + 1 - i] = parts[n + 1 - i], parts[i] end
    parts[n + 1] = tostring(id)
    return table.concat(parts, "/")
end

-- [key] = the element that last kept its UI state under the key (weak values: a collected element's entry goes). In
-- the registry, where C++ reads it (CarriedUiStates::take).
local uiStateOwners = setmetatable({}, { __mode = "v" })
debug.getregistry()["imlui.uiStateKeys"] = uiStateOwners
-- The keys taken during the load (until the first ui.__tick: endUiStateLoad), for the duplicates; nil after. Later an
-- element of a key replaces the last one (a rebuilt delegate).
local loadUiKeys = {}

-- The built-in types that save a UI state (Element::saveUiState): an element of one of them with an `id` keeps it
-- unless built with `keepUiState = false`. Another type (an app's C++ element) keeps it with `keepUiState = true`. A
-- feature's part adds its own (dsl.KEEPS_UI_STATE: the table feature's TreeNode).
local KEEPS_UI_STATE = { ScrollView = true, ListView = true, TabBar = true }

-- Element `el` (with an id) keeps its UI state over a hot reload: `keepUiState` when set, else by its type. Returns
-- whether it does and whether the script asked for it.
local function keepsUiState(el)
    local flag = rawget(el, "keepUiState")
    if flag ~= nil then return flag == true, true end
    return KEEPS_UI_STATE[rawget(el, "__type")] == true, false
end

-- Element `el`, with id `id` in `scope` (nil: app level), keeps its UI state (see keepsUiState).
local function keepUiState(el, scope, id)
    if types == nil then return end
    local keeps, asked = keepsUiState(el)
    if not keeps then return end
    local key = uiStateKey(scope, id)
    if loadUiKeys ~= nil then
        if loadUiKeys[key] then
            -- Logged only when the script asked for it: by default, two instances of a component without an id are
            -- common and just start fresh.
            if not asked then return end
            local msg = "keepUiState: element '%s' has the same key as another one built before it (%s), so it "
                .. "doesn't keep its UI state over a hot reload; give the component instance or container an id"
            native.log("warn", msg:format(tostring(id), key))
            return
        end
        loadUiKeys[key] = true
    end
    uiStateOwners[key] = el
    types.keepUiState(el, key)
end

--- Registers `props.id` (if set) in the current scope: the innermost component instance or delegate being built,
--- or app level (ui.ids, checked with ui.checkId) outside of them. Every element constructor calls it, the Lua-side
--- containers (Repeater, ListView, If, Loader, Responsive) too. The element may keep its UI state over a hot reload
--- (keepUiState).
function ui.registerId(props)
    local id = rawget(props, "id")
    if id ~= nil then
        local scope = scopes[#scopes] or nil
        registerIn(scope, props, id)
        keepUiState(props, scope, id)
    end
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
    elseif rawget(publicUi, id) ~= nil then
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

-- Raises when `props`, given to the constructor of `name`, is an element of another type already: its instance stays the
-- first type's. `level`: error()'s, of the constructor's caller. (The same type again is fine.)
local function checkRetype(props, name, level)
    if isElement(props) and rawget(props, "__type") ~= name then
        error(("%s: the table is a %s already; give each element a table of its own"):format(name,
            rawget(props, "__type")), level + 1)
    end
end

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
local CHILD_KEYS = { "otherwise", "menuBar", "header", "content", "menu", "contextMenu" }
--- Props that hold a list of elements, children too (a Dialog's `actions`).
local LIST_CHILD_KEYS = { "actions" }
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
    for _, k in ipairs(LIST_CHILD_KEYS) do
        local list = rawget(el, k)
        if type(list) == "table" and not isElement(list) then
            for i = 1, lastIndex(list) do
                local c = rawget(list, i)
                if isElement(c) then f(c, arg) end
            end
        end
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
-- drop, element-valued children (CHILD_KEYS, LIST_CHILD_KEYS), the children a container built (`__list`, `__box`), an inline
-- container's holder (`__inline`). ui.element's constructors take their shortcut (types.build) only without any of them:
-- types.build checks them in C++ (notPlainKeys in src/imlui/types/registry.cppm), so the two lists must be the same
-- keys, which ui.__checkPlainPathKeys checks right here, when the DSL loads: a key added to CHILD_KEYS (or taken out)
-- but not to the C++ list fails the load (every test), instead of children that silently miss their parent.
local PLAIN_PATH_KEYS = { "parent", "__list", "__box", "__inline" }
for _, k in ipairs(CHILD_KEYS) do PLAIN_PATH_KEYS[#PLAIN_PATH_KEYS + 1] = k end
for _, k in ipairs(LIST_CHILD_KEYS) do PLAIN_PATH_KEYS[#PLAIN_PATH_KEYS + 1] = k end
ui.__plainPathKeys = PLAIN_PATH_KEYS

--- Raises unless the list `keys` (types.plainPathKeys()) holds the same keys as PLAIN_PATH_KEYS, in any order.
function ui.__checkPlainPathKeys(keys)
    local want, got = {}, {}
    for _, k in ipairs(PLAIN_PATH_KEYS) do want[k] = true end
    for _, k in ipairs(keys) do got[k] = true end
    local missing, extra = {}, {}
    for k in pairs(want) do if not got[k] then missing[#missing + 1] = k end end
    for k in pairs(got) do if not want[k] then extra[#extra + 1] = k end end
    if #missing > 0 or #extra > 0 then
        table.sort(missing)
        table.sort(extra)
        error(("imlui: types.build's plain-path keys (notPlainKeys in src/imlui/types/registry.cppm) differ from the " ..
            "DSL's (PLAIN_PATH_KEYS: `parent`, `__list`, `__box`, `__inline`, CHILD_KEYS and LIST_CHILD_KEYS): missing {%s}, extra {%s}")
            :format(table.concat(missing, ", "), table.concat(extra, ", ")), 2)
    end
end
if types ~= nil then ui.__checkPlainPathKeys(types.plainPathKeys()) end

-- A dev build and a UI test run (native.checkProps) report each prop a constructor's table gives that its element's
-- type doesn't take, which would do nothing and say nothing (a typo, `Text { colr = "error" }`; another type's prop; a
-- handler the type doesn't have, `Button { onClick = f }`): a warning in the log with the line of the constructor's
-- call, once per line, type and prop (and once per run of UI tests: native.firstWarning). The registry finds them
-- (types.checkedBuild on the constructors' short path, types.checkProps on the general one, see
-- src/imlui/types/prop_check.cppm) and calls reportProp. Only the constructor's table is checked: fields a script
-- sets on the element later are its own. A shipped build checks nothing. `propChecker` is the registry (`types`) when
-- it checks them, else nil.
local propChecker = native.checkProps ~= false and types or nil
local reportedProps = {} -- ["where\0type\0prop"] = true: said already (as many as the scripts have such lines)

-- Where the constructor checking its props was called: "file:line" of the first frame outside imlui's own Lua (the
-- DSL's parts, imlui.lua, the features' parts), and whether a tail call hid the frame of the call itself (`return
-- Text { ... }` in a function): the line is then the one that called that function. nil when there is none.
-- imlui's own constructors call on without a tail call, so a tail call below the script's frame is always the script's.
local function constructorCall()
    for level = 3, 64 do -- 1: this function, 2: reportProp
        local info = debug.getinfo(level, "Sl")
        if info == nil then break end
        local source = info.source
        if info.what ~= "C" and source ~= "@imlui:/imlui.lua" and not source:find("^@imlui:/imlui/_") then
            local below = debug.getinfo(level - 1, "t")
            local file = source:sub(1, 1) == "@" and source:sub(2) or info.short_src
            return file .. ":" .. info.currentline, below ~= nil and below.istailcall
        end
    end
    return nil, false
end

-- The registry's report of prop `key` of an element of type `typeName`, which the type doesn't take; `closest`: the
-- name it most likely meant (nil: none close). Logged as a warning (not an error: the element works without it).
local function reportProp(typeName, key, closest)
    local where, tailCall = constructorCall()
    local seen = (where or "?") .. "\0" .. typeName .. "\0" .. key
    if reportedProps[seen] then return end
    reportedProps[seen] = true
    local msg = ("%s has no prop '%s'"):format(typeName, key)
    if closest ~= nil then msg = msg .. (" (did you mean '%s'?)"):format(closest) end
    if where ~= nil then msg = (tailCall and "%s (...tail calls...): %s" or "%s: %s"):format(where, msg) end
    if native.firstWarning(msg) then native.log("warn", msg) end
end
if propChecker then propChecker.setPropReporter(reportProp) end

-- The end of every constructor, once `__type` is set: the check of its props (dev builds; `extra`: a set of the names
-- a Lua-side container takes besides its type's), the shared metatable (a `parent` prop is reported and dropped), the
-- children's parent links, the scope the element is built in (see scopeOf) and the id.
local function finishElement(props, extra)
    if propChecker then propChecker.checkProps(props, extra) end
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
-- What noteBuilt does once bulkBuilt counts the delegate (element): pauses the collector at the GC_PAUSE_MIN-th, and
-- checks the bound after. Only at those counts: the constructors count an element themselves and call this only then.
local function checkBuilt()
    if gcLimit then
        if bulkBuilt % GC_CHECK_EVERY == 0 and collectgarbage("count") > gcLimit then resumeGc() end
    elseif bulkBuilt == GC_PAUSE_MIN and collectgarbage("isrunning") then
        local kb = collectgarbage("count")
        gcLimit = kb + math.max(kb, GC_PAUSE_GROWTH)
        collectgarbage("stop")
    end
end
-- Counts a delegate (element) built in a bulk build.
local function noteBuilt()
    bulkBuilt = bulkBuilt + 1
    checkBuilt()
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
    local registry = types ~= nil and types.isType(name) and types or nil -- `types` when `name` is a registered type
    -- Most elements are built from a fresh table: no metatable (so its fields read raw, with no call), at most
    -- positional children, no `parent` prop. For those of a registered type the constructor does what
    -- finishElement does with less work, in one call to C++ (types.build): `__type` set (the table resized once for
    -- it and `__native`), the instance attached, the type's metatable, and only the positional children linked (each
    -- one it can't link in C++ with linkChild). Same result. build returns false for any other table, having changed
    -- nothing. `build` is nil for a type that takes the general path.
    local build = registry and name ~= "Responsive" and (propChecker and registry.checkedBuild or registry.build) or nil
    return function(props)
        if bulkElements then -- noteBuilt, without a call for most elements
            local n = bulkBuilt + 1
            bulkBuilt = n
            if n == GC_PAUSE_MIN or n % GC_CHECK_EVERY == 0 then checkBuilt() end
        end
        if type(props) ~= "table" then props = { props } end
        if build then
            local built, id = build(props, name, linkChild)
            if built then
                local scope = scopes[#scopes] or nil
                if scope ~= nil then scopeOf[props] = scope end
                if id ~= nil then
                    registerIn(scope, props, id)
                    keepUiState(props, scope, id)
                end
                return props
            end
        end
        checkRetype(props, name, 2)
        props.__type = name
        if registry then registry.attach(props) end
        return (finishElement(props)) -- not a tail call: the check of its props looks for the caller's frame
    end
end

--- Names of the element types registered from C++ with Engine::registerType<T>(), sorted.
function ui.types()
    if types == nil then return {} end
    return types.names()
end

local BUILTIN = {
    -- windows
    "ApplicationWindow", "Window", "Dialog", "BottomSheet",
    -- layout
    "Column", "Row", "Box", "Grid", "ScrollView", "Card", "TabBar", "Tab", "Section",
    -- app bars, navigation & menus
    "TopAppBar", "NavigationItem", "NavigationBar", "NavigationRail", "NavigationSuite", "ModalNavigationDrawer",
    "MenuBar", "Menu", "MenuItem",
    -- text & decoration
    "Text", "Icon", "Image", "Link", "Divider", "Spacer", "Rectangle",
    -- controls
    "Button", "IconButton", "Checkbox", "Switch", "RadioButton", "RadioGroup", "Chip", "SegmentedButton", "ListItem",
    "Slider", "SpinBox", "TextField", "TextArea", "ComboBox",
    -- data & feedback
    "ProgressBar", "CircularProgress", "BusyIndicator", "Canvas",
    -- non-visual / debugging
    "Timer", "Shortcut", "ImGuiDemo",
}
for _, name in ipairs(BUILTIN) do ui[name] = ui.element(name) end

--- RadioButtons and MenuItems sharing a `group` value act as one group (one group, whichever of the two its members
--- are): the C++ side (imlui.ui.radio_peers) unchecks the other members (through their bindings) when one is chosen.
--- ui.__radioGroups[group] is a weak-keyed set of the group's elements. Each member holds its set (props.__radioGroup)
--- and the table is weak-valued, so a group goes once its last member is collected.
ui.__radioGroups = setmetatable({}, { __mode = "v" })
local function grouped(constructor)
    return function(props)
        props = constructor(props)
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
end
ui.RadioButton = grouped(ui.RadioButton)
ui.MenuItem = grouped(ui.MenuItem)

--- A TextField's and a TextArea's selection and undo state are written back by the C++ element when they change: these
--- until then (the caret at the start, nothing to undo), so a script reads them before.
local function editing(constructor)
    return function(props)
        if type(props) == "table" then
            if rawget(props, "selectionStart") == nil then rawset(props, "selectionStart", 1) end
            if rawget(props, "selectionEnd") == nil then rawset(props, "selectionEnd", 0) end
            if rawget(props, "canUndo") == nil then rawset(props, "canUndo", false) end
            if rawget(props, "canRedo") == nil then rawset(props, "canRedo", false) end
        end
        return (constructor(props)) -- not a tail call: see constructorCall
    end
end
ui.TextField = editing(ui.TextField)
ui.TextArea = editing(ui.TextArea)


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
        local scope = newScope("component", fn, type(props) == "table" and rawget(props, "id") or nil)
        local root = inScope(scope, fn, props, scope.ids)
        local id = type(props) == "table" and rawget(props, "id") or nil
        if id ~= nil and type(root) == "table" then registerIn(scopes[#scopes] or nil, root, id) end
        return root
    end
end

-- For the parts after this one.
dsl.weakIds, dsl.pinnedIds, dsl.unpinIds = weakIds, pinnedIds, unpinIds
dsl.scopeStack, dsl.useScopes, dsl.scopeOf = scopeStack, useScopes, scopeOf
dsl.inScope, dsl.inCurrentScope, dsl.atAppLevel, dsl.newScope = inScope, inCurrentScope, atAppLevel, newScope
dsl.uiStateOwners, dsl.KEEPS_UI_STATE = uiStateOwners, KEEPS_UI_STATE
-- The load ends at the first ui.__tick: from then on a key's newest element replaces the last (a rebuilt delegate).
dsl.endUiStateLoad = function() loadUiKeys = nil end
dsl.WEAK_VALUES, dsl.ownedFns, dsl.listenerOf = WEAK_VALUES, ownedFns, listenerOf
dsl.appRecord, dsl.newRecord, dsl.dropRecord = appRecord, newRecord, dropRecord
dsl.pruneRecords, dsl.addRecord, dsl.liveFns = pruneRecords, addRecord, liveFns
dsl.display, dsl.callReporting = display, callReporting
dsl.parents, dsl.isElement, dsl.holder, dsl.setParent, dsl.finishElement = parents, isElement, holder, setParent,
    finishElement
dsl.checkRetype = checkRetype
dsl.beginBulk, dsl.noteDelegate = beginBulk, noteDelegate
dsl.reportedProps = reportedProps -- (counted by ui.__memory)
