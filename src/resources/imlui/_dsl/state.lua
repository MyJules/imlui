-- imlui._dsl.state: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- ui.state, watch and bind, and the states carried over a hot reload; connect and the dispatch of signals to their listeners; timers, onFrame, requestFrame and
-- rectOf.
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.state is a part of the DSL, not a module: require \"imlui\"", 2) end
local native, types, debug = dsl.native, dsl.types, dsl.debug
local newRecord, appRecord, dropRecord, listenerOf = dsl.newRecord, dsl.appRecord, dsl.dropRecord, dsl.listenerOf
local addRecord, pruneRecords, liveFns, callReporting = dsl.addRecord, dsl.pruneRecords, dsl.liveFns, dsl.callReporting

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

-------------------------------------------------------------------------------
-- States across a hot reload
-------------------------------------------------------------------------------
-- A hot reload runs the script in a new Lua state, whose states start from their initial values. The plain data of
-- the old ones is carried over: before the new state is made, C++ (imlui.lua.carried_states) calls the old state's
-- snapshot function (the registry's "imlui.stateSnapshot", below), copies its result into the new state's registry
-- ("imlui.carriedStates") and this part takes it from there when it runs. Each state made from then until the new
-- state's first ui.__tick (the load: the script's top level and the components it builds) looks for its predecessor:
-- by its name, when it has one, else by its place among the states its script made during its load (the n-th
-- unnamed one). A script is the chunk that called ui.state (its source, `@app:/main.lua`); a name is that script's.
-- States made later (a delegate's, a Loader's component) aren't matched, nor remembered for the next reload: the
-- order they're made in depends on what the user did.

local REGISTRY = debug.getregistry()
-- [source] = { n = <unnamed states made during the load>, order = { [i] = proxy }, named = { [name] = proxy },
-- names = { [name] = true } }: the states this load made, which the next reload's snapshot reads. Weak values: a state
-- that's gone isn't carried. `names` keeps a name taken also once its state is gone, so a second state of the same
-- name never takes the first one's place. Made during the load only: bounded by the script's code.
local loadStates = {}
local initKeysOf = setmetatable({}, { __mode = "k" }) -- proxy -> { [key] = type name }: its `init`'s keys and types
local loading = true -- until the first ui.__tick
-- The previous state's snapshot ({ [source] = { order = { [i] = entry }, named = { [name] = entry } } }, each entry
-- { data = {...}, init = { [key] = <its initial value's type name> } }), during the load. An entry is taken when its state is matched.
local carried = REGISTRY["imlui.carriedStates"]
REGISTRY["imlui.carriedStates"] = nil
local freshNext = false -- ui.reload{ fresh = true }: the next snapshot is empty

local function scriptStates(source)
    local t = loadStates[source]
    if t == nil then
        local weak = { __mode = "v" }
        t = { n = 0, order = setmetatable({}, weak), named = setmetatable({}, weak), names = {} }
        loadStates[source] = t
    end
    return t
end

-- Fills `data` (a copy of `init`) with the values of `old` (a snapshot entry) that carry over. A key of `init` keeps
-- the old value unless the script changed the type of its initial value (old.init holds the old initial values'
-- types): the value itself may have any type, so a placeholder (`selected = false`) the app replaced with an appid is
-- carried. A key the old state gained while it ran (not in its `init`) and that is in this `init` now keeps the old
-- value when it has the initial value's type. A key that was in the old state's `init` but isn't in this one is
-- dropped; one gained at runtime and still not in `init` carries over. Values are whole: a table is the old one, not
-- merged with `init`'s.
local function restore(data, init, old)
    local oldInit = old.init or {}
    for k, v in pairs(old.data or {}) do
        local iv = nil -- not `init and init[k] or nil`: that drops an initial value of `false`
        if init ~= nil then iv = init[k] end
        if iv ~= nil then
            local was = oldInit[k]
            if (was ~= nil and was == type(iv)) or (was == nil and type(v) == type(iv)) then data[k] = v end
        elseif not oldInit[k] then
            data[k] = v
        end
    end
end

-- Tracks the state `proxy`, made from `init` by `source` (named `name`, or nil) during the load, and fills `data`
-- from its predecessor's entry, if any.
local function matchState(proxy, data, init, name, source)
    local t = scriptStates(source)
    local key, slot
    if name ~= nil then
        if t.names[name] then return end -- a second state of the name starts fresh
        t.names[name] = true
        t.named[name] = proxy
        key, slot = name, "named"
    else
        t.n = t.n + 1
        t.order[t.n] = proxy
        key, slot = t.n, "order"
    end
    local keys = {}
    if init ~= nil then
        for k, v in pairs(init) do keys[k] = type(v) end
    end
    initKeysOf[proxy] = keys
    local old = carried and carried[source] and carried[source][slot]
    local entry = old and old[key]
    if entry ~= nil then
        old[key] = nil
        restore(data, init, entry)
    end
end

-- The load ends at the first frame (ui.__tick): the snapshot goes.
local function endLoad()
    loading = false
    carried = nil
end

-- At most this many values are copied into a snapshot (a table counts once per place it's reached from); past it,
-- the remaining states aren't carried. Tables nest at most MAX_DEPTH deep.
local SNAPSHOT_BUDGET, MAX_DEPTH = 1000000, 100

-- A copy of `v` if it's plain data (a boolean, number, string, or table of those without a metatable, no cycle, not
-- nested deeper than MAX_DEPTH), else nil. `path`: the tables being copied (a cycle); `budget`: { values left }.
local function plainCopy(v, path, depth, budget)
    budget[1] = budget[1] - 1
    if budget[1] < 0 then return nil end
    local tv = type(v)
    if tv == "boolean" or tv == "number" or tv == "string" then return v end
    if tv ~= "table" or getmetatable(v) ~= nil or path[v] or depth >= MAX_DEPTH then return nil end
    path[v] = true
    local out = {}
    for k, x in next, v do
        local tk = type(k)
        if tk ~= "boolean" and tk ~= "number" and tk ~= "string" then
            out = nil
            break
        end
        local c = plainCopy(x, path, depth + 1, budget)
        if c == nil then
            out = nil
            break
        end
        out[k] = c
    end
    path[v] = nil
    return out
end

-- The snapshot of this state's load-time states, for the next reload (C++ copies it into the new state). A key whose
-- value isn't plain data (see plainCopy) is left out. false after ui.reload{ fresh = true }: C++ then carries nothing
-- over, the elements' UI states (keepUiState) neither. The request stays until a load succeeds (it closes this state):
-- after a failed one, this state runs on and the next reload is still fresh.
local function snapshot()
    if freshNext then return false end
    local budget = { SNAPSHOT_BUDGET }
    local function entry(proxy)
        local data = stores[proxy]
        if data == nil then return nil end
        local copy = {}
        for k, v in next, data do
            local tk = type(k)
            if tk == "boolean" or tk == "number" or tk == "string" then
                local c = plainCopy(v, {}, 1, budget)
                if c ~= nil then copy[k] = c end
            end
        end
        local init = {}
        for k, tv in next, initKeysOf[proxy] or {} do
            local tk = type(k)
            if tk == "boolean" or tk == "number" or tk == "string" then init[k] = tv end
        end
        return { data = copy, init = init }
    end
    local out = {}
    for source, t in next, loadStates do
        local order, named = {}, {}
        for i, proxy in next, t.order do order[i] = entry(proxy) end
        for name, proxy in next, t.named do named[name] = entry(proxy) end
        out[source] = { order = order, named = named }
    end
    if budget[1] < 0 then
        native.log("warn", "hot reload: the states hold too much data to carry over; some start from their "
            .. "initial values")
    end
    return out
end
REGISTRY["imlui.stateSnapshot"] = snapshot

-- The number of states the next reload's snapshot would read (for the memory stats).
local function loadStateCount()
    local n = 0
    for _, t in next, loadStates do
        for _ in next, t.order do n = n + 1 end
        for _ in next, t.named do n = n + 1 end
    end
    return n
end

-- A state made from `init` (nil for none) by the code of `source` (a chunk's source), named `name` (nil for none).
local function newState(init, name, source)
    local data = {}
    if init ~= nil then
        for k, v in pairs(init) do data[k] = v end
    end
    local proxy = {}
    if loading then matchState(proxy, data, init, name, source) end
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

-- ui.state's and ui.themeState's arguments: (init) or (name, init). Raises at the caller of `fn`'s caller.
local function stateArgs(fn, a, b)
    if type(a) ~= "string" then return nil, a end
    if a == "" then error(fn .. ": a state's name must not be empty", 3) end
    return a, b
end

-- The source of the chunk whose code called ui.state (the caller of callerSource's caller), "?" when there's none.
-- A tail call (`return state {...}`) gives the source of the code below it: the same on every load, which is all the
-- matching needs.
local function callerSource()
    local info = debug.getinfo(3, "S")
    return info and info.source or "?"
end

--- Observable state table. Reads/writes look like a plain table; writes
--- notify watchers registered with ui.watch().
--- ui.state(init) or ui.state(name, init): a hot reload carries its plain data over (see "States across a hot
--- reload" above), matched by `name` when given, else by order.
function ui.state(a, b)
    local name, init = stateArgs("state", a, b)
    return newState(init, name, callerSource())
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

local quitCallbacks = {} -- records (see newRecord)
--- Calls fn() once when the app is about to quit (the window's close button, closeWindow(), the OS ending it): after
--- the last frame, with the window and the state still there, so it can read windowNormalSize(), windowMaximized()
--- and the rest and save them. Not on a hot reload, and not when the process is killed. Scoped like onFrame: inside
--- a component instance or delegate, dropped with it. Returns a function that removes it.
function ui.onQuit(fn)
    if type(fn) ~= "function" then error("onQuit: a function expected, got " .. type(fn), 2) end
    local rec = newRecord(fn)
    addRecord(quitCallbacks, rec)
    return function()
        dropRecord(rec)
        removeFrom(quitCallbacks, rec)
    end
end

--- Called by the engine when its frame loop ends: runs the onQuit callbacks, in the order they were added. One that
--- raises an error is reported; the others still run.
function ui.__quit()
    local fns = {}
    for i = 1, liveFns(quitCallbacks, fns) do callReporting(fns[i]) end
end

local backCallbacks = {} -- records (see newRecord)
--- Calls fn() when Back is pressed (Android's Back button or gesture, a keyboard's Browser Back key) and nothing in the
--- UI took it: no dialog, drawer, menu or popup closed on it, no text field stopped. fn returns true when it handled
--- it (went back a page); anything else passes it on. The newest runs first; when none handles it, the platform's
--- default applies (Android: minimizeWindow(); a desktop: nothing). Scoped like onFrame: inside a component instance
--- or delegate, dropped with it. Returns a function that removes it.
function ui.onBack(fn)
    if type(fn) ~= "function" then error("onBack: a function expected, got " .. type(fn), 2) end
    local rec = newRecord(fn)
    addRecord(backCallbacks, rec)
    return function()
        dropRecord(rec)
        removeFrom(backCallbacks, rec)
    end
end

--- Called by the engine at the end of a frame on which Back was pressed and nothing in the UI took it: runs the
--- onBack callbacks, the newest first, until one returns true; else the platform's default. One that raises an error
--- is reported and counts as not handled.
function ui.__back()
    local fns = {}
    for i = liveFns(backCallbacks, fns), 1, -1 do
        local ok, handled = xpcall(fns[i], debug.traceback)
        if not ok then
            ui.reportError(dsl.display(handled))
        elseif handled == true then
            return
        end
    end
    -- Android leaves the app as it does a root activity: to the home screen, the app kept in memory.
    if ui.isPlatform("android") then ui.minimizeWindow() end
end

-- The app's lifecycle on a phone (none of it happens on a desktop): records per event, by ui.__lifecycle's names.
local lifecycleCallbacks = { background = {}, foreground = {}, lowMemory = {} }
local function onLifecycle(event, what, fn)
    if type(fn) ~= "function" then error(what .. ": a function expected, got " .. type(fn), 3) end
    local list = lifecycleCallbacks[event]
    local rec = newRecord(fn)
    addRecord(list, rec)
    return function()
        dropRecord(rec)
        removeFrom(list, rec)
    end
end
--- Calls fn() when the app goes to the background (a phone's home button, another app in front, the screen off):
--- right away, before the OS may kill it without a quit (Android does), so save what must survive here. No frames are
--- rendered until it is back (onForeground). Scoped like onFrame. Returns a function that removes it.
function ui.onBackground(fn)
    local stop = onLifecycle("background", "onBackground", fn) -- not a tail call: the error names the caller's line
    return stop
end
--- Calls fn() when the app is back in the foreground; a frame follows. Scoped like onFrame. Returns a function that
--- removes it.
function ui.onForeground(fn)
    local stop = onLifecycle("foreground", "onForeground", fn) -- not a tail call: the error names the caller's line
    return stop
end
--- Calls fn() when the OS runs low on memory: drop what the app can rebuild (caches of its own). imlui then trims its
--- caches and runs a full collection. Scoped like onFrame. Returns a function that removes it.
function ui.onLowMemory(fn)
    local stop = onLifecycle("lowMemory", "onLowMemory", fn) -- not a tail call: the error names the caller's line
    return stop
end

--- Called by the engine for a lifecycle event ("background", "foreground", "lowMemory"): runs that event's callbacks
--- in the order they were added. One that raises an error is reported; the others still run.
function ui.__lifecycle(event)
    local list = lifecycleCallbacks[event]
    if list == nil then return end
    local fns = {}
    for i = 1, liveFns(list, fns) do callReporting(fns[i]) end
end

-- The callback lists of the features' parts (each a list of records: newRecord, addRecord), which ui.__memory counts
-- with the lifecycle callbacks. A feature's part appends its lists (src/resources/imlui.lua, "The optional features").
local callbackLists = {}

-- The keys a dialog of imlui's own has while it is up (the filedialogs feature's picker), which the app's shortcuts don't
-- see: `plain`, those that type, move and press, also while its focus is on a control that doesn't claim them; `chord`,
-- one more (keyChord()'s).
local takenKeys = { plain = false, chord = nil }
ui.__takenKeys = takenKeys

--- Calls fn() when the key chord `keys` ("F11", "Ctrl+S", "Ctrl+Shift+P") is pressed: once per press, not on key
--- repeat, wherever the focus is, unless a focused window or an active item claims the chord (a text field keeps its
--- Ctrl+A, and any plain key while typing). "Ctrl+WheelUp" and "Ctrl+WheelDown" are the mouse wheel, fn() called once
--- per notch, unless a zoomable view under the mouse took it. Raises an error at the call for a chord it can't read. Scoped like
--- onFrame (it is one): inside a component instance or delegate, dropped with it. Returns a function that removes it.
function ui.shortcut(keys, fn)
    if type(fn) ~= "function" then error("shortcut: a function expected, got " .. type(fn), 2) end
    local ok, chord, wheel = pcall(native.keyChord, keys)
    if not ok then error(chord, 2) end
    if wheel then
        return ui.onFrame(function()
            for _ = 1, native.wheelNotches(chord) * wheel do fn() end
        end)
    end
    return ui.onFrame(function()
        if chord ~= takenKeys.chord and native.shortcutPressed(chord, takenKeys.plain) then fn() end
    end)
end

--- The Shortcut elements, as the last frame rendered had them, in tree order. Without `element`: those that would
--- fire now (enabled, in the top layer of keys or with scope = "app"), hint-only ones too. With an element: the enabled
--- ones of the layer it renders in (empty until it rendered once after the first call). Each is a table { keys = {
--- the chords as written }, hint, keyLabel, description (nil when unset), priority, scope = "layer" | "app",
--- hintOnly, element, run } where run() calls its onActivated (nil for a hint-only one).
function ui.shortcuts(element)
    local list = native.shortcuts(element)
    for _, entry in ipairs(list) do
        if not entry.hintOnly then
            local shortcut = entry.element
            entry.run = function() native.runShortcut(shortcut) end
        end
    end
    return list
end

--- Asks for a frame to be rendered (after `ms` milliseconds if given). The engine
--- only renders on input, animations, timers and these requests.
function ui.requestFrame(ms) native.requestFrame((ms or 0) / 1000) end

--- Where an element was laid out on the last frame rendered: { x, y, width, height } in dp from the window's top-left
--- (the layout's rect: `offsetX` / `scale` and the like move the drawing, not this), or nil when it wasn't rendered on
--- that frame (culled out of view, a hidden page, not in the tree) or isn't a visual element. A non-visual element
--- that shows something not laid out (an open Dialog, ModalNavigationDrawer, the snackbar) has the rect where it
--- showed. `target` is an element or the id of one in the app scope (ui.ids); `part` names a piece of it that the
--- element records (the snackbar's "action" and "close"). For UI tests and tools: it walks the layout cache, so not
--- per frame.
function ui.rectOf(target, part)
    local el = target
    if type(target) == "string" then el = ui.ids[target] end
    if type(el) ~= "table" then return nil end
    local x, y, width, height = native.elementRect(el, part)
    if x == nil then return nil end
    return { x = x, y = y, width = width, height = height }
end

-- For the parts after this one.
dsl.newState, dsl.stateArgs, dsl.endLoad, dsl.loadStateCount = newState, stateArgs, endLoad, loadStateCount
dsl.requestFreshReload = function() freshNext = true end
dsl.watchers, dsl.stores, dsl.watchedKeys, dsl.addWatcher = watchers, stores, watchedKeys, addWatcher
dsl.connections, dsl.modelConnections, dsl.modelFnsOf = connections, modelConnections, modelFnsOf
dsl.appModelHolds, dsl.scopeModelHolds = appModelHolds, scopeModelHolds
dsl.timers, dsl.frameCallbacks, dsl.addTimer, dsl.checkDelay = timers, frameCallbacks, addTimer, checkDelay
dsl.lifecycleCallbacks, dsl.callbackLists, dsl.removeFrom = lifecycleCallbacks, callbackLists, removeFrom
