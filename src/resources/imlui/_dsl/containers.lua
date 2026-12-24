-- imlui._dsl.containers: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- The Lua-side containers: Repeater, ListView (its delegates in view), If, Loader and Responsive. A feature's element
-- that asks for delegates as a ListView does (the table feature's Table) uses its functions: dsl.listCount, ...
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.containers is a part of the DSL, not a module: require \"imlui\"", 2) end
local types, lastIndex = dsl.types, dsl.lastIndex
local scopeOf, inScope, newScope = dsl.scopeOf, dsl.inScope, dsl.newScope
local isElement, setParent, holder, finishElement = dsl.isElement, dsl.setParent, dsl.holder, dsl.finishElement
local beginBulk, noteDelegate, modelFnsOf = dsl.beginBulk, dsl.noteDelegate, dsl.modelFnsOf
local checkRetype = dsl.checkRetype
local EMPTY, dropped, DROP_ON_ERROR = dsl.EMPTY, dsl.dropped, dsl.DROP_ON_ERROR
local hasPresence, presenceList, noteReplaced = dsl.hasPresence, dsl.presenceList, dsl.noteReplaced

-------------------------------------------------------------------------------
-- Dynamic children: Repeater, ListView, If, Loader
-------------------------------------------------------------------------------

-- The Lua-side containers take a table of props (their model, delegate, condition, item or classes are named), raising
-- at the caller's line for anything else: `Repeater "x"` would fail later on a field of a string, far from the cause.
-- (And for an element of another type.)
local function checkProps(name, p)
    if type(p) ~= "table" then error(("%s: a table of props expected, got %s"):format(name, type(p)), 3) end
    checkRetype(p, name, 3)
end

-- The Lua-side containers' own props, which their types (InlineContainer, ListView) don't declare: a dev build's check
-- of an element's props takes them too (finishElement's `extra`). Responsive's are its size classes (SIZE_INDEX).
local REPEATER_PROPS = { model = true, delegate = true, key = true }
local IF_PROPS = { condition = true, otherwise = true }
local LOADER_PROPS = { item = true }

-- What a model can be (resolveModel's): a list, a count, a C++ list model, nil or false (none); as given (not
-- `resolved`) also a function or a bind (a table), which give one of those when read. Anything else (a string, whose
-- `#` would make a list of nils) is the message.
local function modelProblem(name, model, resolved)
    local t = type(model)
    if t == "nil" or model == false or t == "table" or t == "number" or (t == "function" and not resolved) then
        return nil
    end
    if t == "userdata" and modelFnsOf(model) ~= nil then return nil end
    return ("%s: model must be a list, a count, a function or a list model, got %s"):format(name, t)
end

-- A Repeater's and a ListView's model and delegate, checked where the container is made (the caller's line, as
-- checkProps): a missing or wrong delegate would otherwise fail on every frame inside the renderer.
local function checkModelProps(name, p, delegateRequired)
    local problem = modelProblem(name, p.model, false)
    if problem then error(problem, 3) end
    local d = p.delegate
    if type(d) ~= "function" and (delegateRequired or (d ~= nil and d ~= false)) then
        error(("%s: delegate must be a function(item, index, ids), got %s"):format(name, type(d)), 3)
    end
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


-- [a delegate instance's `ids`] = the model index its item is at now (weak keys: it goes with the scope). Set when the
-- delegate is built and each time a container places it, so a delegate kept by key that moved (an insertion or a
-- removal before it) reads where it is: ui.delegateIndex(ids). The `index` the delegate function got stays.
local delegateIndexOf = setmetatable({}, { __mode = "k" })

--- delegateIndex(ids) -> integer | nil: where the item of the delegate whose id scope is `ids` is in the model now,
--- 1-based; nil for a table that isn't a delegate's ids.
function ui.delegateIndex(ids)
    if type(ids) ~= "table" then
        error(("delegateIndex: a delegate's ids table expected, got %s"):format(type(ids)), 2)
    end
    return delegateIndexOf[ids]
end

-- A container places entry `c` (buildDelegate's) at model index `i`.
local function placeAt(c, i)
    local ids = c.ids
    if ids ~= nil and delegateIndexOf[ids] ~= i then delegateIndexOf[ids] = i end
end

-- Builds the delegate for `item` at index `i` in its own id scope, parented to the container's holder. A delegate
-- that returns nil shows nothing for the item: its node is `false`, so the child list has no hole (`#list`, which the
-- containers use on their own lists, would stop there) and a keyed entry isn't rebuilt every call.
local function buildDelegate(self, item, i, key)
    noteDelegate()
    -- Its slot, for the UI states kept over a hot reload (keepUiState): the item's key, else its index.
    -- An element that builds its delegates itself (the table feature's Table: its columns' cells) holds them in __cells.
    local delegate = rawget(self, "__cells") or self.delegate
    local scope = newScope(rawget(self, "__type") .. " delegate", delegate, key ~= nil and key or i,
        rawget(self, "id"))
    delegateIndexOf[scope.ids] = i
    local node = inScope(scope, delegate, item, i, scope.ids)
    if node == nil then node = false end
    local c = { item = item, key = key, node = node, ids = scope.ids }
    setParent(node, holder(self))
    -- A row with an enter or exit of its own makes a Repeater track its rows (presenceList gives them its own), also
    -- once a container that gave it `__animates` takes it back.
    if node and rawget(self, "__animates") ~= true and rawget(self, "__type") == "Repeater" and isElement(node) and
        hasPresence(node) then
        rawset(self, "__animates", true)
    end
    return c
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

-- The model of container `self` (a Repeater or ListView) for this call, its `model` (or the prop its __modelProp
-- names: the table feature's Table's `rows`) resolved: the
-- items (a list or a C++ list model; nil for a number n, whose items are 1..n, without a table of them), their
-- count, and a list model's functions (modelFnsOf; nil for any other model). A count that is NaN or negative raises,
-- like a model that has no length; so does an infinite one in a Repeater, which would build delegates forever (a
-- ListView builds only those in view: its C++ element caps the count at ListView::maxItems and reports it).
local function resolveModel(self)
    local kind = rawget(self, "__type")
    local model = resolve(self, self[rawget(self, "__modelProp") or "model"])
    if type(model) == "number" then
        if not (model >= 0) or (model == math.huge and kind == "Repeater") then
            error(("%s: a model count must be a number >= 0 (finite in a Repeater), got %s"):format(kind,
                tostring(model)), 0)
        end
        return nil, math.floor(math.min(model, math.maxinteger)), nil
    end
    if model and type(model) ~= "table" then
        local problem = modelProblem(kind, model, true)
        if problem then error(problem, 0) end
    end
    model = model or EMPTY
    return model, #model, modelFnsOf(model)
end

-- The key function of a container: its `key` (a function) or, without one, the keys of a list model that has them
-- (`fns` its modelFnsOf; the second result is then the model's own, fns.key(model, i)). nil: delegates are kept by
-- index. `memo` (the container's state) keeps the model's key function, made once per model, while the model is the
-- container's and keyed: it holds the model, so it goes once another model, or none with keys, replaces it.
local function keyFunction(self, model, fns, memo)
    local keyFn = rawget(self, "key")
    if type(keyFn) ~= "function" then
        keyFn = nil
        if fns ~= nil and fns.hasKeys(model) then
            if memo.__keysOf ~= model then
                local key = fns.key
                memo.__keysOf, memo.__modelKey = model, function(_, i) return key(model, i) end
            end
            return memo.__modelKey, fns.key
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
-- A key depends only on its item and index (as a ListView's count assumes too): over a plain Lua table, an index whose
-- item is the one the last call had there (rawequal) keeps that call's key without asking `key` again, while the key
-- function is the one that made the cached keys (self.__keyedWith; the unkeyed path clears it). Without this, an
-- unchanged model would call `key` for every item on every frame.
-- `mirror`: the container's mirror of the cached items (mirror[i] is cache[i].item, see repeaterChildren), kept here
-- too.
local function keyedChildren(self, model, n, keyFn, cache, list, fresh, mirror)
    local at = model and rawItem or numberItem
    local oldN = #list
    local reuse = model ~= nil and not fresh and self.__keyedWith == keyFn
    -- Set again once the call completes: a call that raises may leave items in `cache` whose keys it checked only with
    -- this key function.
    if self.__keyedWith ~= keyFn then self.__keyedWith = nil end
    local i = 1
    local firstKey -- the key of the item at i when the loop below stops there: the matching doesn't ask for it again
    -- The common case first: the same keys at the same indices, no table to build. Over a plain Lua table, the items
    -- that are the last call's by the mirror alone (two reads an item, no entry looked at, no call), compared with
    -- `==` as a ListView's count does (sameItems): items equal by an `__eq` of their own are one item, as they are
    -- to a Repeater without a `key`.
    if reuse then
        while i <= n do
            local item = model[i]
            if item == nil or mirror[i] ~= item then break end
            i = i + 1
        end
    end
    while i <= n do
        local c = cache[i]
        local item = at(model, i)
        if c == nil then break end
        if not (reuse and rawequal(c.item, item)) then
            local k = keyOf(self, keyFn, item, i)
            if c.key ~= k or (fresh and c.item ~= item) then firstKey = k; break end
            c.item = item
            mirror[i] = item
        end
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
            local k
            local here = reuse and cache[j] -- still the last call's entry at j: nothing is moved before the building
            if j == i and firstKey ~= nil then
                k = firstKey
            elseif here and rawequal(here.item, item) then
                k = here.key
            else
                k = keyOf(self, keyFn, item, j)
            end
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
                if not took[c] then dropped(c.node, self) end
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
                placeAt(c, j) -- kept, maybe at another index
            end
            cache[j] = c
            list[j] = c.node
            mirror[j] = c.item
        end
    elseif n < oldN then
        for j = n + 1, oldN do dropped(cache[j].node, self) end
    else
        if self.__keyedWith ~= keyFn then self.__keyedWith = keyFn end
        return false
    end
    for j = n + 1, oldN do list[j] = nil; cache[j] = nil; mirror[j] = nil end
    if self.__keyedWith ~= keyFn then self.__keyedWith = keyFn end
    return true
end

--- Builds (and caches) delegate instances for a model. Without a `key`, delegates are re-created only when the
--- item at an index changes (`~=`), so per-delegate state survives; with one, a delegate is kept while an item with
--- its key is in the model (see keyedChildren).
---
--- Over a plain Lua table the model is walked on every call: an item replaced in place (`model[i] = other`) leaves
--- nothing to see it by but the item. self.__items mirrors the cached items (items[i] is cache[i].item, for every index
--- with an entry), so an unchanged item costs its read and one from the mirror, the entry (its key, its node, the
--- list) not looked at: an entry whose item is the mirror's is in the list as it was built. After a keyed call the
--- entries have keys, which an unkeyed call replaces: that call looks at every entry (self.__keyedEntries).
local function repeaterChildren(self)
    local model, n, fns = resolveModel(self)
    local cache = self.__cache
    if not cache then cache = {}; self.__cache = cache end
    local list = self.__list
    if not list then list = {}; self.__list = list end
    local items = self.__items
    if not items then items = {}; self.__items = items end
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
        if not self.__keyedEntries then self.__keyedEntries = true end
        if not keyedChildren(self, model, n, keyFn, cache, list, fns ~= nil, items) then
            self.__stamp = self.__stamp - 1
        end
    else
        -- A count that didn't change: the items are 1..n again, and every cached delegate was built for its index.
        if model == nil and self.__counted == n then return list end
        self.__counted = nil
        -- The entries built below have no key: none may be taken as the key of its item by a keyed call after this.
        if self.__keyedWith ~= nil then self.__keyedWith = nil end
        local changed = false
        local every = self.__keyedEntries -- the entries may have keys
        for i = 1, n do
            local item
            if model then item = model[i] else item = i end
            if every or item == nil or items[i] ~= item then
                local c = cache[i]
                if not c or c.item ~= item or c.key ~= nil then
                    local old = c and c.node
                    if c then dropped(old, self) end
                    c = buildDelegate(self, item, i, nil)
                    cache[i] = c
                    if old then noteReplaced(self, old, c.node) end
                end
                if list[i] ~= c.node then
                    if not changed then self.__stamp = (self.__stamp or 0) + 1 end
                    changed = true
                    list[i] = c.node
                end
                items[i] = c.item
            end
        end
        if #list > n then
            for j = n + 1, #list do dropped(list[j], self) end
            if not changed then self.__stamp = (self.__stamp or 0) + 1 end
        end
        for i = n + 1, #list do list[i] = nil; cache[i] = nil; items[i] = nil end
        if every then self.__keyedEntries = false end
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
    checkModelProps("Repeater", p, true)
    p.__type = "Repeater"
    p.__inline = true
    if hasPresence(p) then p.__animates = true end
    p.__children = function(self)
        local list = repeaterChildren(self)
        return presenceList(self, list, self.__stamp)
    end
    return (finishElement(p, REPEATER_PROPS)) -- not a tail call: see constructorCall in elements.lua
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
    local keyFn, modelKey = keyFunction(self, model, fns, st)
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
                    local k = modelKey and modelKey(model, i) or nil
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
    -- The model may have changed since __count (a delegate's handler that edits it): its rows past the end are gone. In
    -- a list model, an entry whose row changed (another item) is rebuilt too.
    local fresh = st.fns ~= nil
    if model ~= nil and not fresh and last >= first then
        local now = #model
        -- `#` may be the border before a nil set among the rows: the ones after it are still there.
        if now < last and type(model) == "table" then now = math.max(now, lastIndex(model)) end
        if last > now then last = now end
    end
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
                placeAt(c, i) -- kept, maybe at another index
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
    checkModelProps("ListView", p, false)
    p.__type = "ListView"
    -- Read-only, written back by the C++ element when it changes: 0 until then.
    if rawget(p, "firstVisibleIndex") == nil then rawset(p, "firstVisibleIndex", 0) end
    -- The C++ instance now, like ui.element's: its methods (positionViewAtIndex) work before the first render.
    if types ~= nil then types.attach(p) end
    if p.delegate then
        p.__count = listCount
        p.__range = listRange
    end
    return (finishElement(p, REPEATER_PROPS)) -- not a tail call: see constructorCall in elements.lua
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
    return (finishElement(p, IF_PROPS)) -- not a tail call: see constructorCall in elements.lua
end

-- Shows `item` in `box` (the one-element child list of a Loader or Responsive `self`): parents it, and marks the
-- one it replaces as dropped.
local function show(self, box, item)
    if box[1] == item then return end
    if box[1] ~= nil then dropped(box[1], self) end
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
    return (finishElement(p, LOADER_PROPS)) -- not a tail call: see constructorCall in elements.lua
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
    return (finishElement(p, SIZE_INDEX)) -- not a tail call: see constructorCall in elements.lua
end

-- For the features' parts (the table feature's Table): a ListView's way of asking for delegates, and the reading of a
-- prop.
dsl.resolve, dsl.listCount, dsl.listRange = resolve, listCount, listRange
dsl.dropEntry, dsl.filterKeyed, dsl.keepNone = dropEntry, filterKeyed, keepNone
