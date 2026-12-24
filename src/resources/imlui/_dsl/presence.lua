-- imlui._dsl.presence: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- The children containers drop (collected at the next ui.__tick when a ticking element is among them), and the enter
-- and exit of the containers' children (presenceList).
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.presence is a part of the DSL, not a module: require \"imlui\"", 2) end
local native, types, lastIndex = dsl.native, dsl.types, dsl.lastIndex
local isElement, parents, WEAK_VALUES = dsl.isElement, dsl.parents, dsl.WEAK_VALUES

-------------------------------------------------------------------------------
-- Dropped children, enter and exit
-------------------------------------------------------------------------------

local EMPTY = {}

-- Ticking C++ elements (Timer) tick until Lua collects their table. When a container drops children (a rebuilt
-- delegate, a Loader item that changed), it passes each to dropped(), and the next ui.__tick runs a full garbage
-- collection when a ticking element is one of them or inside one (droppedTicking), so a dropped Timer that nothing
-- else references stops right away instead of firing until the next GC cycle. (One still referenced, e.g. a page
-- kept in a table or by an id, is not collected and keeps ticking; it is told it was dropped: an AudioPlayer
-- stops its sound then.) Content without a ticking element costs no
-- collection: a full one is proportional to the whole heap, and a Loader whose item function builds a new Text on
-- every call drops one every frame.
-- What was dropped since the last tick, weak (a dropped element may be collected before it), and whether something
-- was dropped that isn't known (droppedAll: everything a failed rebuild built).
local droppedNodes = setmetatable({}, { __mode = "k" })
local droppedAll = false
-- `self`: the container that dropped it and calls presenceList next. If it tracks its children, its presence state holds
-- `node` until then: what it showed is held weakly there, and one collected in between couldn't exit.
local function dropped(node, self)
    ui.__dropped = true
    if type(node) ~= "table" then return end
    droppedNodes[node] = true
    local st = self and rawget(self, "__presence")
    if st then st.leaving[node] = true end
end

-- Whether a ticking element was dropped since the last call: it is one of the dropped elements, or inside one (its
-- parents lead to one; a container's parent links outlive the drop). Each one found is told (types.dropped:
-- Element::dropped(), which an AudioPlayer still held by a variable stops its sound in). A Timer only a dropped
-- element's function refers to (not in its tree) isn't looked for: it stops at the next collection cycle. Forgets what
-- was dropped.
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
        local node, depth = el, 0
        while node ~= nil do
            depth = depth + 1
            if nodes[node] ~= nil then
                hit = true
                types.dropped(el)
                break
            end
            -- More ancestors than any tree has: parent links in a cycle. Collect, as before.
            if depth > 10000 then
                hit = true
                break
            end
            node = parents[node]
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

-- Enter and exit of the containers' children (the C++ side: imlui.types.presence). A container's `enter`, `exit`,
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
-- ended their exits: imlui.types.presence ends an exit that isn't rendered), and has the tick collect them.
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

-- Whether the exit of element `c` (that leaveTree said exits) ended. Asks every child of an inline one, also after one
-- that still exits: asking is what keeps a child exiting on this frame (native.presenceGone).
local function goneTree(c)
    if rawget(c, "__inline") then
        local list, n = innerShown(c)
        local all = true
        for i = 1, n do
            local x = rawget(list, i)
            if isElement(x) and not goneTree(x) then all = false end
        end
        return all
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
--   leaving      [child] = true for what the container dropped since the last call (dropped), strong
--   stamp        the container's stamp of its list at the last call (a Repeater's: the list changed when it moves)
--   transitions  childTransition's cache
local function newPresence()
    return {
        prev = setmetatable({}, WEAK_VALUES), prevN = 0, buf = setmetatable({}, WEAK_VALUES), bufN = 0,
        at = setmetatable({}, WEAK_KEYS), pos = setmetatable({}, WEAK_KEYS), away = setmetatable({}, WEAK_KEYS),
        exiting = 0, swap = {}, leaving = {},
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
    local leaving = st.leaving
    if next(leaving) ~= nil then
        for x in pairs(leaving) do leaving[x] = nil end
    end
    if exiting == 0 then return list end
    return out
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

-- For the parts after this one.
dsl.EMPTY, dsl.WEAK_KEYS, dsl.inherited = EMPTY, WEAK_KEYS, inherited
dsl.dropped, dsl.DROP_ON_ERROR, dsl.droppedTicking = dropped, DROP_ON_ERROR, droppedTicking
dsl.rotatePresenceHold, dsl.hasPresence = rotatePresenceHold, hasPresence
dsl.presenceList, dsl.noteReplaced = presenceList, noteReplaced
