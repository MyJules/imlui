-- imlui._dsl.async: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- Futures, async/await, all/race/timeout/sleep, the futures C++ pushes and reads, and the coroutine library's
-- functions that give each coroutine a scope stack of its own.
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.async is a part of the DSL, not a module: require \"imlui\"", 2) end
local native, debug, lastIndex = dsl.native, dsl.debug, dsl.lastIndex
local scopeStack, useScopes, inCurrentScope = dsl.scopeStack, dsl.useScopes, dsl.inCurrentScope
local callReporting, display, WEAK_KEYS = dsl.callReporting, dsl.display, dsl.WEAK_KEYS
local addTimer, checkDelay = dsl.addTimer, dsl.checkDelay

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
-- settles it through, which C++ may not keep itself), __adopterLink (read into C++: the link C++ cancels it through,
-- one for every C++ future that adopted it, kept only by the future), __trace (a Lua error's traceback, for the
-- report).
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

-- Reports the rejections still unhandled (ui.__tick, at the start of every frame).
local function reportUnhandled()
    if unhandled[1] == nil then return end
    local list = unhandled
    unhandled = {}
    for _, f in ipairs(list) do
        if not f.__handled then ui.reportError("unhandled future rejection: " .. (f.__trace or display(f.error))) end
    end
end
-- The list of those rejections now, for the memory stats (reportUnhandled replaces it).
local function unhandledList() return unhandled end

-- What each owned entry of a future's handler or progress list works for (see onSettle): [fn] = owner, a future
-- or a function that says whether the entry still has a use (an adopter's, see ui.__futureAdopt). Weak keys: an entry
-- goes with its function.
local entryOwner = setmetatable({}, WEAK_KEYS)

-- Whether entry `fn` still has something to do: it has no owner, its owner is pending, or its owner function says so.
local function wanted(fn)
    local owner = entryOwner[fn]
    if owner == nil then return true end
    if type(owner) == "function" then return owner() end
    return owner.state == "pending"
end

-- Appends `fn` (owned by `owner`, if given) to `list`, a future's __handlers or __onProgress. Each time the list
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

-- Settles `g` the way `f` settles (and waits on it: cancelling `g` releases `f`). A `g` that settled already (cancelled
-- inside the handler that returned `f`) doesn't consume `f`: it is cancelled now unless something else does, and an
-- error it failed with stays unhandled.
local function follow(g, f)
    if g.state ~= "pending" then
        if f.state == "pending" and (f.__consumers or 0) <= 0 then FUTURE_METHODS.cancel(f) end
        return
    end
    g.__waiting = f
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

-- The scope stack in use is scopeStack[1] (see the elements part: `scopes` there, swapped with useScopes).

-- Closes the coroutine of `task` (its pending to-be-closed variables, POP_SCOPEs included) with its scope stack in
-- place, and puts the current one back.
local function closeTask(task)
    local saved = scopeStack[1]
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
    local saved = scopeStack[1]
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
        local scopes = scopeStack[1]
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
        -- Inside a C function that can't yield (a table.sort comparator) the yield raises: now, before `f` gets a
        -- handler that would wake a later await of the task.
        if not coroutine.isyieldable() then coroutine.yield() end
        task.waiting = f
        onSettle(f, function()
            -- Only while the task waits for `f`, and not once its future settled: cancel() settles it (running its
            -- handlers) before it stops the task, and a handler that settles `f` must not resume a cancelled function.
            if task.waiting == f and task.future.state == "pending" then step(task) end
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
    local scopes = scopeStack[1]
    coScopes[co] = { scopes[#scopes] or false }
    return co
end

-- coroutine.resume with the coroutine's own scope stack in place. Neither resume nor this raises once `co` is a
-- coroutine, so the resumer's stack is always put back.
local function coResume(co, ...)
    if type(co) ~= "thread" then error("bad argument #1 to 'resume' (coroutine expected)", 2) end
    local own = coScopes[co]
    local saved = scopeStack[1]
    if own == nil or own == saved then return rawResume(co, ...) end
    useScopes(own)
    return coRestore(saved, rawResume(co, ...))
end

-- coroutine.close with the coroutine's own stack in place, for the pops of its pending POP_SCOPEs. A coroutine that
-- is running or resuming another one can't be closed: close raises, with the stack left as it is.
local function coClose(co)
    if type(co) ~= "thread" then error("bad argument #1 to 'close' (coroutine expected)", 2) end
    local own = coScopes[co]
    local status = rawStatus(co)
    local saved = scopeStack[1]
    if own == nil or own == saved or (status ~= "suspended" and status ~= "dead") then return rawClose(co) end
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
--
-- The first adopter becomes f.__core (a later read as its type is that C++ future again), kept while f is pending. A
-- later one (a read as another type, or after the first went) is owned by receiver("used"): once C++ dropped its future
-- without a handler on it, that lets the C++ state go and says false, and addEntry drops its two entries as the
-- lists grow. So a pending future read into C++ every frame keeps about the adopters that still have a use.
function ui.__futureAdopt(f, core, receiver)
    local owner
    if f.__core == nil then
        f.__core = core
    else
        owner = function() return receiver("used") end
    end
    if f.state == "pending" then
        addProgress(f, function(value) receiver("progress", value) end, owner)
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
    end, owner)
    -- One link serves every adopter: it only returns or cancels the future. The future holds it (C++'s handles are
    -- weak): once Lua drops a pending future, nothing can settle it, and it goes with its receivers, whose finalizers
    -- cancel the C++ side.
    local link = f.__adopterLink
    if link == nil then
        link = function(kind)
            if kind == nil then return f end
            if kind == "cancelled" then FUTURE_METHODS.cancel(f) end
        end
        f.__adopterLink = link
    end
    return link
end

-- For the parts after this one.
dsl.reportUnhandled, dsl.unhandledList, dsl.tasks, dsl.coScopes = reportUnhandled, unhandledList, tasks, coScopes
