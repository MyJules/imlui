-- imlui._dsl.state: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- ui.state, watch and bind; connect and the dispatch of signals to their listeners; timers, onFrame, requestFrame and
-- rectOf.
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.state is a part of the DSL, not a module: require \"imlui\"", 2) end
local native, types = dsl.native, dsl.types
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

-- For the parts after this one.
dsl.watchers, dsl.stores, dsl.watchedKeys, dsl.addWatcher = watchers, stores, watchedKeys, addWatcher
dsl.connections, dsl.modelConnections, dsl.modelFnsOf = connections, modelConnections, modelFnsOf
dsl.appModelHolds, dsl.scopeModelHolds = appModelHolds, scopeModelHolds
dsl.timers, dsl.frameCallbacks, dsl.addTimer, dsl.checkDelay = timers, frameCallbacks, addTimer, checkDelay
