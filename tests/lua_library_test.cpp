// Tests for src/resources/imlui.lua itself, loaded in a plain Lua state with a stub `imlui.native`.
#include <gtest/gtest.h>

import lua;

namespace {

class LuaLibraryTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_state = lua::newstate();
        lua::openlibs(m_state);
        // Only what imlui.lua touches outside of callbacks; the rest may stay nil.
        std::string boot = std::string{"package.path = '"} + IMLUI_RESOURCES_DIR + "/?.lua;' .. package.path\n" +
                           R"(package.preload["imlui.native"] = function()
                                  local now = 0
                                  reported = {}
                                  return { time = function() return now end, log = function() end,
                                           platform = function() return "linux" end,
                                           reportError = function(msg) reported[#reported + 1] = msg end }
                              end
                              ui = require("imlui"))";
        run(boot);
    }

    void TearDown() override { lua::close(m_state); }

    /// Runs `code` with the library in global `ui`; fails the test on any Lua error.
    void run(std::string_view code) {
        ASSERT_EQ(lua::loadbuffer(m_state, code, "=test"), lua::ok) << lua::tostring(m_state, -1);
        ASSERT_EQ(lua::pcall(m_state, 0, 0, 0), lua::ok) << lua::tostring(m_state, -1);
    }

    lua::State* m_state = nullptr;
};

} // namespace

TEST_F(LuaLibraryTest, WatchReturnsAFunctionThatRemovesTheWatcher) {
    run(R"(
        local s = ui.state { x = 1 }
        local calls, all = 0, 0
        local stop = ui.watch(s, "x", function() calls = calls + 1 end)
        local stopAll = ui.watch(s, "*", function() all = all + 1 end)
        assert(type(stop) == "function")
        s.x = 2
        assert(calls == 1 and all == 1)
        stop()
        s.x = 3
        assert(calls == 1 and all == 2, "removed watcher still called")
        stop() -- removing twice is harmless
        stopAll()
        s.x = 4
        assert(all == 2)
    )");
}

TEST_F(LuaLibraryTest, WatcherCanRemoveItselfWhileRunning) {
    run(R"(
        local s = ui.state { x = 0 }
        local first, second = 0, 0
        local stop
        stop = ui.watch(s, "x", function() first = first + 1; stop() end)
        ui.watch(s, "x", function() second = second + 1 end)
        s.x = 1
        s.x = 2
        assert(first == 1, "self-removing watcher ran " .. first .. " times")
        assert(second == 2, "the next watcher was skipped")
    )");
}

TEST_F(LuaLibraryTest, OnFrameReturnsAFunctionThatRemovesTheCallback) {
    run(R"(
        local a, b, seen = 0, 0, nil
        local stopA = ui.onFrame(function(t) a = a + 1; seen = t end)
        local stopB
        stopB = ui.onFrame(function() b = b + 1; stopB() end)
        ui.__tick(1.5)
        assert(a == 1 and b == 1 and seen == 1.5)
        ui.__tick(2)
        assert(a == 2 and b == 1, "self-removed callback ran again")
        stopA()
        ui.__tick(3)
        assert(a == 2, "removed callback ran")
    )");
}

// A write notifies the watchers there were when it happened: one added by a watcher runs from the next write on, one
// removed by a watcher that runs first is still called this time. A watcher that writes a state again (this one or
// another) notifies in turn without disturbing the outer notification.
TEST_F(LuaLibraryTest, WatchersAddedOrRemovedWhileNotifyingWaitForTheNextWrite) {
    run(R"(
        local s, other = ui.state { x = 0 }, ui.state { y = 0 }
        local log = {}
        local stopB
        ui.watch(s, "x", function(v)
            log[#log + 1] = "a" .. v
            if v == 1 then
                stopB()
                ui.watch(s, "x", function(w) log[#log + 1] = "c" .. w end)
                other.y = v -- nested notification
            end
        end)
        stopB = ui.watch(s, "x", function(v) log[#log + 1] = "b" .. v end)
        ui.watch(other, "*", function(v) log[#log + 1] = "y" .. v end)
        s.x = 1
        assert(table.concat(log, " ") == "a1 y1 b1", table.concat(log, " "))
        s.x = 2
        assert(table.concat(log, " ") == "a1 y1 b1 a2 c2", table.concat(log, " "))
    )");
}

// The frame callbacks of a frame are those there were when it started, however many (more than table.unpack can
// return), and a callback that adds or removes callbacks, or runs a tick itself, doesn't change who runs this frame.
TEST_F(LuaLibraryTest, FrameCallbacksRunFromASnapshotOfAnySize) {
    run(R"(
        local calls = 0
        local function count() calls = calls + 1 end
        local stops = {}
        for i = 1, 1000001 do stops[i] = ui.onFrame(count) end
        ui.__tick(1)
        assert(calls == 1000001, calls)
        for i = #stops, 1, -1 do stops[i]() end -- last first: a removal looks for its callback from the end

        local log = {}
        local stopB, nested
        ui.onFrame(function(t)
            log[#log + 1] = "a" .. t
            if t == 1 then
                stopB()
                ui.onFrame(function(u) log[#log + 1] = "c" .. u end)
                nested = true
                ui.__tick(9) -- runs a, the new c and not b; the outer frame still goes on to b
                nested = false
            end
        end)
        stopB = ui.onFrame(function(t) log[#log + 1] = "b" .. t end)
        ui.__tick(1)
        assert(table.concat(log, " ") == "a1 a9 c9 b1", table.concat(log, " "))
        ui.__tick(2)
        assert(table.concat(log, " ") == "a1 a9 c9 b1 a2 c2", table.concat(log, " "))
    )");
}

TEST_F(LuaLibraryTest, RadioButtonsWithAGroupShareAMemberSet) {
    run(R"(
        local a = ui.RadioButton { text = "A", group = "size" }
        local b = ui.RadioButton { text = "B", group = "size" }
        local c = ui.RadioButton { text = "C", group = "color" }
        local d = ui.RadioButton { text = "D" }
        assert(a.__type == "RadioButton")
        assert(a.__radioGroup ~= nil and a.__radioGroup == b.__radioGroup)
        assert(a.__radioGroup == ui.__radioGroups.size)
        assert(a.__radioGroup[a] and a.__radioGroup[b] and not a.__radioGroup[c])
        assert(c.__radioGroup == ui.__radioGroups.color and c.__radioGroup ~= a.__radioGroup)
        assert(d.__radioGroup == nil)
    )");
}

TEST_F(LuaLibraryTest, NativeWrappersAreExposed) {
    run(R"(
        local native = require("imlui.native")
        assert(ui.isDark == native.isDark)
        assert(ui.deltaTime == native.deltaTime)
        assert(ui.imguiVersion == native.imguiVersion)
    )");
}

TEST_F(LuaLibraryTest, PlatformComesFromNative) {
    run(R"(
        assert(ui.platform == "linux", "read from the stub's native platform function")
        assert(ui.isPlatform("linux") and ui.isPlatform("desktop"))
    )");
}

TEST_F(LuaLibraryTest, ArgsAndOptions) {
    run(R"(
        assert(type(ui.args) == "table" and #ui.args == 0, "the stub native has none")
        ui.args = { "--page", "lists", "--dark", "--size=12", "--empty=", "plain", "--last", "--page", "other" }
        assert(ui.option("page") == "lists", "the first one wins")
        assert(ui.option("dark") == true, "followed by an option: a flag")
        assert(ui.option("size") == "12" and ui.option("empty") == "")
        assert(ui.option("last") == true, "followed by an option")
        assert(ui.option("missing") == nil and ui.option("missing", 7) == 7)
        assert(ui.option("plain") == nil, "not an option")
        assert(not pcall(ui.option, ""), "a name is required")
        ui.args = { "--flag" }
        assert(ui.option("flag") == true, "the last argument")
    )");
}

TEST_F(LuaLibraryTest, ScreenshotNeedsAPath) {
    run(R"(
        local ok, err = pcall(ui.screenshot, "")
        assert(not ok and err:find("a file path expected", 1, true), err)
        ok, err = pcall(ui.screenshot, "shot.png")
        assert(not ok and err:find("no window", 1, true), err)
    )");
}

TEST_F(LuaLibraryTest, IsPlatformMatchesNamesAndGroups) {
    run(R"(
        ui.platform = "macos"
        assert(ui.isPlatform("macos"))
        assert(ui.isPlatform("windows", "macos"))
        assert(ui.isPlatform("desktop"))
        assert(not ui.isPlatform("mobile"))
        assert(not ui.isPlatform("windows", "linux"))
        ui.platform = "ios"
        assert(ui.isPlatform("mobile") and not ui.isPlatform("desktop"))
        ui.platform = "unknown"
        assert(not ui.isPlatform("desktop") and not ui.isPlatform("mobile"))
        assert(not pcall(ui.isPlatform, "widows"), "a misspelled name raises")
        assert(not pcall(ui.isPlatform), "no names raises")
    )");
}

TEST_F(LuaLibraryTest, ByPlatformPicksOwnKeyThenGroupThenDefault) {
    run(R"(
        local t = { macos = "M", desktop = "D", default = "X" }
        ui.platform = "macos"
        assert(ui.byPlatform(t) == "M")
        ui.platform = "linux"
        assert(ui.byPlatform(t) == "D", "linux falls back to desktop")
        ui.platform = "android"
        assert(ui.byPlatform(t) == "X", "android falls back to default")
        assert(ui.byPlatform({ windows = 1 }) == nil, "nothing matches: nil")
        ui.platform = "windows"
        assert(ui.byPlatform({ windows = false, default = "X" }) == false, "false is a value")
        local f = function() return 1 end
        assert(ui.byPlatform({ default = f }) == f, "a function is returned as it is, not called")
        assert(not pcall(ui.byPlatform, { widows = 1 }), "an unknown key raises")
        assert(not pcall(ui.byPlatform, "windows"), "not a table raises")
    )");
}

TEST_F(LuaLibraryTest, ByPlatformNothingIsSkippedAmongChildren) {
    run(R"(
        ui.platform = "macos"
        -- nil (nothing matched) and false (nothing, on purpose) among positional children build fine; the element
        -- walks and the renderer skip what isn't an element.
        local col = ui.Column {
            ui.byPlatform { windows = ui.Text { text = "menu" } },
            ui.byPlatform { macos = false, default = ui.Text { text = "bar" } },
            ui.Text { text = "body" },
        }
        assert(rawget(col, 1) == nil and rawget(col, 2) == false)
        assert(rawget(col, 3).text == "body")
    )");
}

TEST_F(LuaLibraryTest, PickSizeClassFallsBackToTheNearestSmallerClass) {
    run(R"(
        local p = { medium = "M", large = "L" }
        assert(ui.pickSizeClass(p, "compact") == "M", "no smaller class: the smallest defined one")
        assert(ui.pickSizeClass(p, "medium") == "M")
        assert(ui.pickSizeClass(p, "expanded") == "M", "expanded falls back to medium")
        assert(ui.pickSizeClass(p, "large") == "L")
        assert(ui.pickSizeClass(p, "extraLarge") == "L")
        assert(ui.pickSizeClass(p, "bogus") == "M", "unknown names count as compact")
        assert(ui.pickSizeClass({}, "large") == nil)
        local q = { compact = false, expanded = "E" }
        assert(ui.pickSizeClass(q, "compact") == false, "false is a defined class")
        assert(ui.pickSizeClass(q, "medium") == false)
        assert(ui.pickSizeClass(q, "extraLarge") == "E")
    )");
}

TEST_F(LuaLibraryTest, ResponsiveShowsTheElementForTheCurrentSizeClass) {
    run(R"(
        local class = "compact"
        ui.sizeClass = function() return class end
        local phone, tablet, desktop = ui.Column {}, ui.Column {}, ui.Row {}
        local r = ui.Responsive { compact = phone, medium = tablet, expanded = desktop, large = false }
        assert(r.__type == "Responsive" and r.__inline)
        local function shown() return r:__children()[1] end
        assert(shown() == phone)
        class = "medium"; assert(shown() == tablet)
        class = "expanded"; assert(shown() == desktop)
        class = "large"; assert(shown() == nil, "false shows nothing")
        class = "extraLarge"; assert(shown() == nil)
        class = "compact"; assert(shown() == phone, "the same element instance comes back")
    )");
}

TEST_F(LuaLibraryTest, ElementIdsThatCollideWithUiMembersOrGlobalsAreReported) {
    run(R"(
        local shadowed = ui.Column { id = "io" }
        assert(#reported == 1, "no error for an id that a global shadows")
        assert(reported[1] == "element id 'io' collides with Lua global 'io'; it can't be referenced by name — rename it",
               reported[1])
        assert(ui.env.io == io, "the lookup order stays: ui, then globals, then ids")
        assert(ui.ids.io == shadowed)

        ui.Text { id = "state" }
        assert(#reported == 2)
        assert(reported[2]:find("element id 'state' collides with ui member 'ui.state'", 1, true), reported[2])

        local field = ui.TextField { id = "nameField" }
        local count = ui.Row { id = 3 } -- not a name: nothing to collide with
        assert(#reported == 2, "a free id was reported: " .. tostring(reported[3]))
        assert(ui.env.nameField == field)
    )");
}

TEST_F(LuaLibraryTest, LuaSideContainersRegisterTheirIds) {
    run(R"(
        local rep = ui.Repeater { id = "rep", model = 2, delegate = function() return ui.Text {} end }
        local list = ui.ListView { id = "list", model = 1, delegate = function() return ui.Text {} end }
        local plain = ui.ListView { id = "plainList", ui.Text {} }
        local cond = ui.If { id = "cond", condition = true }
        local loader = ui.Loader { id = "loader", item = ui.Text {} }
        local resp = ui.Responsive { id = "resp", compact = ui.Text {} }
        assert(ui.env.rep == rep and ui.env.list == list and ui.env.plainList == plain)
        assert(ui.env.cond == cond and ui.env.loader == loader and ui.env.resp == resp)
        assert(#reported == 0, tostring(reported[1]))

        -- The same collision checks as the other elements.
        ui.Loader { id = "io" }
        assert(#reported == 1 and reported[1]:find("element id 'io' collides with Lua global 'io'", 1, true),
               tostring(reported[1]))
        ui.Repeater { id = "bind", model = 0, delegate = function() end }
        assert(#reported == 2 and reported[2]:find("collides with ui member 'ui.bind'", 1, true), tostring(reported[2]))
    )");
}

// Without the C++ types (plain element tables, no metatable before), parent links and scopes work the same.
TEST_F(LuaLibraryTest, ParentLinksAndScopesWithoutRegisteredTypes) {
    run(R"(
        local leaf = ui.Text { "x" }
        local col = ui.Column { leaf }
        assert(leaf.parent == col and col.parent == nil)
        assert(getmetatable(leaf) == getmetatable(col), "untyped elements share one metatable")
        col.spacing = 4
        assert(rawget(col, "spacing") == 4)

        local C = ui.component(function(props, ids) return ui.Column { ui.Text { id = "t" }, ids = ids } end)
        local a, b = C {}, C {}
        assert(a.ids.t == a[1] and b.ids.t == b[1] and ui.ids.t == nil)
        assert(#reported == 0, tostring(reported[1]))
    )");
}

// A watcher, a frame callback and a timer set up while a delegate is built belong to its scope: a delegate rebuilt
// again and again leaves none of them behind (they don't run, aren't kept, and don't keep the delegate's elements or
// its scope alive). At app level they stay, as before.
TEST_F(LuaLibraryTest, ScopedCallbacksGoWithTheirDelegate) {
    run(R"(
        ui.native.requestFrame = function() end
        local s = ui.state { x = 0 }
        local writes, frames, ticks, appWrites = 0, 0, 0, 0
        ui.watch(s, "x", function() appWrites = appWrites + 1 end)
        local aliveElements = setmetatable({}, { __mode = "k" })
        local aliveScopes = setmetatable({}, { __mode = "k" })
        local items = {}
        local function refill() for i = 1, 10 do items[i] = { i } end end -- new items: every delegate is rebuilt
        refill()
        local list = ui.ListView { model = items, delegate = function(item, i, ids)
            local t = ui.Text { text = tostring(item[1]) }
            -- Each callback refers to the element: kept by them, the delegate would never be collected.
            ui.watch(s, "x", function() writes = writes + 1; t.seen = true end)
            ui.watch(s, "never", function() t.seen = true end) -- a key nobody writes: pruned as it grows
            ui.onFrame(function() frames = frames + 1; t.seen = true end)
            ui.setInterval(function() ticks = ticks + 1; t.seen = true end, 1)
            aliveElements[t] = true
            aliveScopes[ids] = true
            return t
        end }
        -- Rebuilds every delegate `times` times, with a frame now and then (it drops the timers of collected scopes).
        local function rebuild(times)
            for round = 1, times do
                refill()
                list.__count(list)
                list.__range(list, 1, 10)
                if round % 50 == 0 then
                    collectgarbage()
                    ui.__tick(0)
                end
            end
            collectgarbage()
            collectgarbage()
            ui.__tick(0)
            collectgarbage()
            writes, frames, ticks = 0, 0, 0
        end
        local function count(t)
            local n = 0
            for _ in pairs(t) do n = n + 1 end
            return n
        end
        rebuild(50)
        assert(count(aliveElements) == 10, count(aliveElements) .. " delegates alive")
        assert(count(aliveScopes) == 10, count(aliveScopes) .. " delegate scopes alive")
        s.x = 1
        assert(writes == 10 and appWrites == 1, writes .. " watchers ran")
        ui.__tick(1)
        assert(frames == 10, frames .. " frame callbacks ran")
        assert(ticks == 10, ticks .. " timers fired")

        -- Many more rebuilds: what the dropped delegates set up doesn't pile up.
        -- (What stays is a plateau, whatever the number of rebuilds: -3 to 13 KB with lua.newstate's collector over 180
        -- runs under load; 30 to 80 KB with Lua 5.5's stock incremental settings.)
        local before = collectgarbage("count")
        rebuild(500)
        local grown = collectgarbage("count") - before
        assert(grown < 64, ("%.0f KB more after 500 rebuilds"):format(grown))
        s.x = 2
        ui.__tick(2)
        assert(writes == 10 and frames == 10 and appWrites == 2, writes .. " watchers, " .. frames .. " frame callbacks")

        -- Removing one by hand still works, and its scope's table lets it go.
        local stop
        local C = ui.component(function()
            stop = ui.watch(s, "x", function() writes = writes + 1 end)
            return ui.Text {}
        end)
        local keep = C {}
        writes = 0
        s.x = 3
        assert(writes == 11, writes)
        stop()
        s.x = 4
        assert(writes == 21, writes)
        assert(keep ~= nil)
    )");
}

// A Repeater's key that is nil or NaN falls back to the item; an item that is NaN (or nil) too has one stand-in key, so
// it neither raises ("table index is NaN") nor rebuilds its delegate every call.
TEST_F(LuaLibraryTest, RepeaterKeysThatCantIndexATable) {
    run(R"(
        local built = 0
        local items = { 0/0, "a", 0/0 }
        local rep = ui.Repeater { model = function() return items end, key = function(item) return item end,
                                  delegate = function() built = built + 1; return ui.Text {} end }
        local first = rep.__children(rep)
        assert(#first == 3 and built == 3, built)
        rep.__children(rep)
        rep.__children(rep)
        assert(built == 3, built .. " delegates built: rebuilt every call")
        items = { "a", 0/0 }
        local list = rep.__children(rep)
        assert(#list == 2 and built == 3, built)
        local nilKeys = ui.Repeater { model = { 0/0, 1 }, key = function() return nil end,
                                      delegate = function() return ui.Text {} end }
        assert(#nilKeys.__children(nilKeys) == 2)
        assert(#reported == 0, tostring(reported[1]))
    )");
}

// A keyed Repeater whose delegate raises while it rebuilds keeps the list it had: none of the delegates built or moved
// before the error is committed (one moved to an earlier index isn't left at both, so the next call can't chain an entry
// to itself and hand one delegate to two items), the ones built are let go (the next tick collects them), and the next
// call rebuilds from that list.
TEST_F(LuaLibraryTest, AKeyedRepeaterWhoseDelegateRaisesKeepsItsList) {
    run(R"(
        local fail = false
        local items = { "A", "B", "C", "D" }
        local rep = ui.Repeater { model = function() return items end, key = function(item) return item end,
                                  delegate = function(item)
                                      if fail and item == "X" then error("X failed") end
                                      return ui.Text { text = item }
                                  end }
        local function snapshot()
            local list, copy = rep.__children(rep), {}
            for i, node in ipairs(list) do copy[i] = node end
            copy.n = #list
            return copy
        end
        local before = snapshot()
        local node = {}
        for i, item in ipairs(items) do node[item] = before[i] end

        fail = true
        for _, model in ipairs({ { "C", "X", "B" }, { "N", "X" } }) do
            items = model
            ui.__dropped = false
            local ok, err = pcall(rep.__children, rep)
            assert(not ok and tostring(err):find("X failed"), tostring(err))
            local after = rep.__list
            assert(#after == 4, #after .. " delegates after the error")
            for i = 1, 4 do assert(after[i] == before[i], "delegate " .. i .. " changed by the failed rebuild") end
            assert(model[1] ~= "N" or ui.__dropped, "the delegate built before the error isn't let go")
        end

        fail = false
        items = { "D", "C", "X" }
        local list = snapshot()
        assert(list.n == 3, list.n)
        assert(list[1] == node.D and list[2] == node.C, "a kept delegate was rebuilt or misplaced")
        assert(list[3] ~= node.D and list[3] ~= node.C and list[3].text == "X")
        items = { "C", "C", "D" }
        list = snapshot()
        assert(list.n == 3 and list[1] == node.C and list[2] ~= node.C and list[3] == node.D,
               "one delegate handed to two items")
        assert(#reported == 0, tostring(reported[1]))
    )");
}

// A keyed Repeater over a plain Lua table asks `key` only for the indices whose item isn't the one it had there at the
// last call (a key depends only on its item and index): none for an unchanged model, one for a replaced item, one per
// moved index for a reorder, an insertion or a removal, with every delegate kept by its key. Another key function, or
// one set again after the Repeater went without, asks for every key.
TEST_F(LuaLibraryTest, AKeyedRepeaterOverALuaTableAsksForKeysOnlyWhereItemsChanged) {
    run(R"lua(
        local calls = 0
        local function byId(item) calls = calls + 1; return item.id end
        local items = {}
        for i = 1, 5 do items[i] = { id = i } end
        local rep = ui.Repeater { model = function() return items end, key = byId,
                                  delegate = function(item) return ui.Text { text = tostring(item.id) } end }
        local node = {}
        local function children()
            calls = 0
            local list, copy = rep.__children(rep), {}
            for i, el in ipairs(list) do copy[i] = el end
            return copy
        end
        -- Every delegate is the one built for its item's key.
        local function kept(list, what)
            assert(#list == #items, #list .. " delegates for " .. #items .. " items (" .. what .. ")")
            for i, item in ipairs(items) do
                assert(list[i] == node[item.id], "the delegate of key " .. item.id .. " wasn't kept (" .. what .. ")")
            end
        end
        local first = children()
        assert(calls == 5, calls)
        for i, item in ipairs(items) do node[item.id] = first[i] end

        for _ = 1, 3 do
            kept(children(), "unchanged")
            assert(calls == 0, calls .. " key calls for an unchanged model")
        end

        -- A replaced item: its key only. With the same key its delegate stays; with another one it is built anew.
        items[2] = { id = 2 }
        kept(children(), "same key")
        assert(calls == 1, calls)
        items[3] = { id = 30 }
        local list = children()
        assert(calls == 1, calls)
        assert(list[3] ~= node[3] and list[3].text == "30")
        node[30] = list[3]
        kept(list, "new key")
        kept(children(), "after a new key")
        assert(calls == 0, calls)

        -- A reorder (index 3 keeps its item), an insertion at the top, a removal: a call per index whose item moved.
        items = { items[5], items[4], items[3], items[2], items[1] }
        kept(children(), "reorder")
        assert(calls == 4, calls)
        table.insert(items, 1, { id = 6 })
        list = children()
        assert(calls == 6, calls)
        node[6] = list[1]
        kept(list, "insertion")
        table.remove(items, 3)
        kept(children(), "removal")
        assert(calls == 3, calls)
        kept(children(), "after the removal")
        assert(calls == 0, calls)

        -- Another key function asks for every key, and so does the same one set again after the Repeater went without.
        rep.key = function(item) calls = calls + 1; return item.id end
        kept(children(), "another key function")
        assert(calls == #items, calls)
        rep.key = nil
        rep.__children(rep)
        rep.key = byId
        children()
        assert(calls == #items, calls)
        children()
        assert(calls == 0, calls)
        assert(#reported == 0, tostring(reported[1]))
    )lua");
}

// A Repeater over a plain Lua table walks the model on every call (an item replaced in place shows only in the item)
// and compares each item with its mirror of the last call's, looking at an entry only where they differ. Every
// delegate whose item stayed is kept; a replaced item, an added one, an item a delegate failed on and a nil among the
// items get a delegate as before; after a call with a `key`, a call without one builds every delegate anew, and a
// call with a `key` again builds none over the mirror a call without left.
TEST_F(LuaLibraryTest, ARepeaterOverALuaTableKeepsTheDelegatesOfTheItemsThatStayed) {
    run(R"lua(
        local built, fail = 0, nil
        local items = {}
        for i = 1, 5 do items[i] = { id = i } end
        local rep = ui.Repeater { model = function() return items end,
                                  delegate = function(item)
                                      if item ~= nil and item.id == fail then error("delegate failed") end
                                      built = built + 1
                                      return ui.Text { text = tostring(item and item.id) }
                                  end }
        local function children()
            built = 0
            local list, copy = rep.__children(rep), {}
            for i = 1, #list do copy[i] = list[i] end
            return copy
        end
        -- Which of `list` are the delegates `before` had at the same index: "x" for another one.
        local function same(list, before)
            local out = {}
            for i = 1, math.max(#list, #before) do out[i] = list[i] == before[i] and "=" or "x" end
            return table.concat(out)
        end
        local first = children()
        assert(#first == 5 and built == 5, built)
        for _ = 1, 3 do
            assert(same(children(), first) == "=====")
            assert(built == 0, built)
        end

        -- An item replaced in place, an item edited in place (the same table: the same delegate).
        items[3] = { id = 30 }
        items[4].id = 40
        local list = children()
        assert(same(list, first) == "==x==" and built == 1 and list[3].text == "30", same(list, first))
        first = list

        -- Shorter, then longer again: the delegates past the end go, the ones before it stay.
        items[5] = nil
        list = children()
        assert(#list == 4 and built == 0 and same(list, first) == "====x", same(list, first))
        items[5] = { id = 5 }
        items[6] = { id = 6 }
        list = children()
        assert(#list == 6 and built == 2 and same(list, first) == "====xx", same(list, first))
        first = list

        -- A delegate that raises: the call fails, and the next one builds what is missing, once.
        fail = 7
        items[2] = { id = 7 }
        assert(not pcall(children))
        assert(not pcall(children))
        fail = nil
        list = children()
        assert(built == 1 and same(list, first) == "=x====" and list[2].text == "7", same(list, first))
        assert(same(children(), list) == "======" and built == 0)
        first = list

        -- With a `key`, then without again: the keyed entries are replaced, once.
        rep.key = function(item) return item.id end
        children()
        rep.key = nil
        list = children()
        assert(built == 6 and same(list, first) == "xxxxxx", built .. " " .. same(list, first))
        first = list
        assert(same(children(), first) == "======" and built == 0, built)
        items[1] = { id = 11 }
        list = children()
        assert(built == 1 and same(list, first) == "x=====", same(list, first))

        -- And with a `key` after a call without: every entry is keyed anew (none is taken for the mirror's item).
        local calls = 0
        rep.key = function(item) calls = calls + 1; return item.id end
        list = children()
        assert(calls == 6 and built == 6, calls .. " " .. built)
        calls = 0
        assert(same(children(), list) == "======" and calls == 0 and built == 0)
        items[6] = { id = 6 }
        assert(same(children(), list) == "======" and calls == 1 and built == 0, calls)
        assert(#reported == 0, tostring(reported[1]))
    )lua");
}

// A Repeater that builds many delegates in one call pauses the collector from its 64th delegate on, and resumes it
// when the call returns, also when a delegate raised. Fewer delegates don't pause it, nor does a nested Repeater's
// call, and a collector the script stopped stays stopped.
TEST_F(LuaLibraryTest, ABulkRepeaterBuildPausesTheCollector) {
    run(R"(
        local running = {}
        local fail = false
        local function repeater(n)
            return ui.Repeater { model = function() return n end, delegate = function(i)
                running[i] = collectgarbage("isrunning")
                if fail and i == 100 then error("delegate failed") end
                return ui.Text {}
            end }
        end
        local function build(rep) running = {}; return rep.__children(rep) end

        assert(#build(repeater(200)) == 200)
        assert(running[1] and running[63], "paused before the 64th delegate")
        assert(not running[64] and not running[200], "not paused")
        assert(collectgarbage("isrunning"), "not resumed")

        build(repeater(63))
        assert(running[63], "a short list paused the collector")

        fail = true
        assert(not pcall(build, repeater(200)))
        assert(not running[100] and collectgarbage("isrunning"), "not resumed after a delegate raised")
        fail = false

        -- A nested call (here from inside a delegate) doesn't end the outer call's pause.
        local inner = repeater(100)
        local outer = ui.Repeater { model = 100, delegate = function(i)
            if i == 80 then inner.__children(inner) end
            running.outer = collectgarbage("isrunning")
            return ui.Text {}
        end }
        outer.__children(outer)
        assert(not running.outer and collectgarbage("isrunning"))

        collectgarbage("stop")
        build(repeater(200))
        assert(not collectgarbage("isrunning"), "a stopped collector was restarted")
        collectgarbage("restart")
        assert(#reported == 0, tostring(reported[1]))
    )");
}

// A keyed ListView over a plain Lua table counts the model's keys again only when an item changed: each render then
// asks only for the keys of the items it shows. The list __range returns is reused by the next call.
TEST_F(LuaLibraryTest, AKeyedListViewOverALuaTableCountsKeysOnlyWhenItemsChange) {
    run(R"(
        local calls = 0
        local items = {}
        for i = 1, 20 do items[i] = { id = i } end
        local list = ui.ListView { model = items, key = function(item) calls = calls + 1; return item.id end,
                                   delegate = function() return ui.Text {} end }
        local function render(last)
            list.__count(list)
            return list.__range(list, 1, last or 5)
        end
        render()
        render() -- counts the keys once, now that there are entries
        calls = 0
        for _ = 1, 10 do render() end
        assert(calls == 50, calls .. " key calls: the keys were counted again")
        assert(list.__view.atIndex == nil, "atIndex is for list models")

        -- An item replaced: counted again, and the entry of the key that went away is dropped.
        local three = list.__view.keyed[3]
        assert(three ~= nil)
        items[3] = { id = 99 }
        calls = 0
        render()
        assert(calls > 5 and list.__view.keyed[3] == nil and list.__view.keyed[99] ~= nil, calls)
        calls = 0
        render()
        assert(calls == 5, calls)

        -- The same items behind another key function: counted again.
        list.key = function(item) calls = calls + 1; return -item.id end
        calls = 0
        render()
        assert(calls > 5 and list.__view.keyed[1] == nil and list.__view.keyed[-1] ~= nil, calls)

        local a = render(5)
        local b = render(3)
        assert(a == b and #b == 3 and b[1] ~= nil)
    )");
}

// A delegate's handler that removed rows of a plain Lua table between two __range calls of a render: the next one ends at
// the rows there are now, and asks neither `key` nor the delegate for a nil item. A nil set among the rows is a hole:
// the rows after it are still shown.
TEST_F(LuaLibraryTest, ARangeEndsWhereALuaTableEndsNow) {
    run(R"(
        local function item(i) return { id = i } end
        for _, keyed in ipairs { false, true } do
            local items = { item(1), item(2), item(3), item(4), item(5), item(6) }
            local nils = 0
            local function seen(it) if it == nil then nils = nils + 1 end end
            local list = ui.ListView { model = items,
                                       key = keyed and function(it) seen(it); return it and it.id end or nil,
                                       delegate = function(it) seen(it); return ui.Text { text = it and tostring(it.id) or "" } end }
            assert(list.__count(list) == 6)
            assert(#list.__range(list, 1, 2) == 2)
            table.remove(items, 1)
            local out = list.__range(list, 3, 6)
            assert(#out == 3 and nils == 0, #out .. " delegates, " .. nils .. " nil items")
            for i = #items, 1, -1 do items[i] = nil end
            assert(#list.__range(list, 3, 6) == 0 and nils == 0)

            for i = 1, 6 do items[i] = item(10 + i) end
            list.__count(list)
            items[2] = nil
            out = list.__range(list, 6, 6)
            assert(#out == 1 and out[1].text == "16", "the row after the hole is hidden")
        end

        -- A model with a length of its own (a proxy) ends where that says.
        local n = 4
        local proxy = setmetatable({}, { __len = function() return n end,
                                         __index = function(_, i) return i <= n and { id = i } or nil end })
        local list = ui.ListView { model = proxy, delegate = function(it) return ui.Text { tostring(it.id) } end }
        assert(list.__count(list) == 4)
        assert(#list.__range(list, 1, 4) == 4)
        n = 3
        assert(#list.__range(list, 1, 4) == 3)
    )");
}

// A group's member set lives as long as its members: one per `group` value ever used would otherwise pile up.
TEST_F(LuaLibraryTest, RadioGroupsGoWithTheirLastMember) {
    run(R"(
        for i = 1, 100 do ui.RadioButton { text = "x", group = "temp" .. i } end
        local kept = ui.RadioButton { text = "kept", group = "kept" }
        collectgarbage()
        collectgarbage()
        local n = 0
        for _ in pairs(ui.__radioGroups) do n = n + 1 end
        assert(n == 1, n .. " groups left")
        assert(ui.__radioGroups.kept == kept.__radioGroup and kept.__radioGroup[kept])
        local again = ui.RadioButton { text = "again", group = "kept" }
        assert(again.__radioGroup == kept.__radioGroup)
    )");
}

// What `debug` scripts see is up to imlui.native's `fullDebug` (NativeHooks::fullDebug, from
// EngineConfig::fullDebugLibrary): false leaves them debug.traceback alone, also through require("debug"), true or
// absent (a stand-in native) the whole library. Both modes in every build: the stub native sets the flag.
TEST(LuaLibraryDebug, ScriptsGetTheWholeDebugLibraryOnlyWhenNativeSaysSo) {
    for (const char* flag : {"false", "true", "nil"}) {
        SCOPED_TRACE(flag);
        lua::State* state = lua::newstate();
        lua::openlibs(state);
        const std::string boot =
            std::string{"package.path = '"} + IMLUI_RESOURCES_DIR + "/?.lua;' .. package.path\n" +
            "package.preload['imlui.native'] = function() return { time = function() return 0 " +
            "end, log = function() end, reportError = function(m) reported = m end, fullDebug = " + flag + " } end\n" +
            R"(
            local whole = debug
            local ui = require("imlui")
            local full = ui.native.fullDebug ~= false
            assert(require("debug") == debug)
            assert(type(debug.traceback) == "function")
            if full then
                assert(debug == whole and type(debug.getinfo) == "function")
            else
                assert(debug ~= whole and next(debug) == "traceback" and next(debug, "traceback") == nil)
                assert(debug.getregistry == nil and debug.sethook == nil and debug.getupvalue == nil)
            end
            -- The DSL still has the whole library: a duplicate id report names the component by where it is defined.
            local Twice = ui.component(function()
                ui.registerId({ id = "same" })
                ui.registerId({ id = "same" })
                return {}
            end)
            Twice {}
            assert(reported and reported:find("component (test:", 1, true), tostring(reported)))";
        ASSERT_EQ(lua::loadbuffer(state, boot, "=test"), lua::ok) << lua::tostring(state, -1);
        EXPECT_EQ(lua::pcall(state, 0, 0, 0), lua::ok) << lua::tostring(state, -1);
        lua::close(state);
    }
}

// A watcher that raises is reported like a signal listener: the other watchers of the key and the "*" watchers still
// run, and the write doesn't raise into the writer. An error object whose __tostring raises is still reported.
TEST_F(LuaLibraryTest, AWatchersErrorIsReportedAndTheOthersStillRun) {
    run(R"lua(
        local s = ui.state { x = 0 }
        local after, all = 0, 0
        ui.watch(s, "x", function() error("watcher exploded") end)
        local weird = setmetatable({}, { __tostring = function() error("tostring exploded") end })
        ui.watch(s, "x", function() error(weird) end)
        ui.watch(s, "x", function() after = after + 1 end)
        ui.watch(s, "*", function() all = all + 1 end)
        s.x = 1
        assert(s.x == 1 and after == 1 and all == 1, after .. " " .. all)
        assert(#reported == 2, #reported)
        assert(reported[1]:find("watcher exploded", 1, true) and reported[1]:find("stack traceback", 1, true))
        assert(reported[2] == "(error object)", reported[2])
    )lua");
}

// A watcher that writes the key it watches again (a clamp) supersedes the value being delivered: the nested write has
// already notified every watcher of the newer value, so the outer one stops there instead of handing the later
// watchers ("*" included) a value the key no longer has.
TEST_F(LuaLibraryTest, ANestedWriteOfTheSameKeySupersedesTheOuterDelivery) {
    run(R"(
        local s = ui.state { v = 0 }
        local seen, all = {}, {}
        ui.watch(s, "v", function(n) if n > 10 then s.v = 10 end end)
        ui.watch(s, "v", function(n) seen[#seen + 1] = n end)
        ui.watch(s, "*", function(n) all[#all + 1] = n end)
        s.v = 15
        assert(s.v == 10)
        assert(#seen == 1 and seen[1] == 10, table.concat(seen, " "))
        assert(#all == 1 and all[1] == 10, table.concat(all, " "))
        s.v = 5 -- an ordinary write reaches everyone
        assert(seen[2] == 5 and all[2] == 5)
        -- Writing another key from a watcher supersedes nothing.
        local t = ui.state { a = 0, b = 0 }
        local log = {}
        ui.watch(t, "a", function(n) t.b = n * 2 end)
        ui.watch(t, "*", function(n, _, k) log[#log + 1] = k .. n end)
        t.a = 1
        assert(table.concat(log, " ") == "b2 a1", table.concat(log, " "))
    )");
}

// The callback functions check their function argument and raise at the caller's line, like connect and async; so
// do watch's state and the Lua-side containers' props.
TEST_F(LuaLibraryTest, CallbackFunctionsAndContainersCheckTheirArguments) {
    run(R"(
        local s = ui.state {}
        local function raises(expected, f, ...)
            local ok, err = pcall(f, ...)
            assert(not ok, expected .. ": no error")
            assert(err:find(expected, 1, true), err)
            assert(err:find("^test:%d+:"), "not at the caller: " .. err)
        end
        raises("setTimeout: a function expected, got nil", function() ui.setTimeout(nil, 10) end)
        raises("setInterval: a function expected, got string", function() ui.setInterval("f", 10) end)
        raises("onFrame: a function expected, got number", function() ui.onFrame(1) end)
        raises("watch: a function expected, got nil", function() ui.watch(s, "x") end)
        raises("watch: not a ui.state table, got table", function() ui.watch({}, "x", print) end)
        raises("watch: a key expected, got nil", function() ui.watch(s, nil, print) end)
        for _, name in ipairs { "Repeater", "ListView", "If", "Loader", "Responsive" } do
            raises(name .. ": a table of props expected, got string", function() ui[name]("x") end)
        end
        -- A model that is no model (a string would make #s items of nil) and a delegate that isn't a function raise
        -- where the container is made, not on every frame inside the renderer.
        local d = function() return ui.Text {} end
        for _, name in ipairs { "Repeater", "ListView" } do
            raises(name .. ": model must be a list, a count, a function or a list model, got string",
                function() ui[name] { model = "items", delegate = d } end)
            raises(name .. ": model must be a list, a count, a function or a list model, got boolean",
                function() ui[name] { model = true, delegate = d } end)
            raises(name .. ": delegate must be a function(item, index, ids), got string",
                function() ui[name] { model = 3, delegate = "row" } end)
        end
        raises("Repeater: delegate must be a function(item, index, ids), got nil",
            function() ui.Repeater { model = 3 } end)
        -- What is fine: no model, false, a count, a list, a function, a bind; a ListView without a delegate (it shows
        -- its own children).
        for _, m in ipairs { false, 2, { "a" }, function() return 1 end, ui.bind(s, "rows") } do
            ui.Repeater { model = m, delegate = d }
            ui.ListView { model = m, delegate = d }
        end
        ui.Repeater { delegate = d }
        ui.ListView { ui.Text {} }
        -- A function or a bind that gives something else: the error when the model is read.
        local r = ui.Repeater { model = function() return "items" end, delegate = d }
        local ok, err = pcall(r.__children, r)
        assert(not ok and err:find("Repeater: model must be a list, a count, a function or a list model, got string",
            1, true), err)
    )");
}

// A container reads a bind like a C++ property does: bind(nil, k) and a bind without a getter read nil.
TEST_F(LuaLibraryTest, AContainersBindWithoutASourceReadsNil) {
    run(R"(
        local shown = ui.Text {}
        local cond = ui.If { condition = ui.bind(nil, "x"), shown, otherwise = ui.Text {} }
        assert(cond.__children(cond) ~= cond)
        local loader = ui.Loader { item = ui.bind(nil, "page") }
        assert(loader.__children(loader)[1] == nil)
        local s = ui.state { on = true }
        local on = ui.If { condition = ui.bind(s, "on"), shown }
        assert(on.__children(on) == on)
        local got = ui.If { condition = ui.bind(function() return true end), shown }
        assert(got.__children(got) == got)
    )");
}

// ui.checkId reports the app-level ids a script can't reach by name in its chunk environment: `ui` itself, and a
// global a script assigned (raw in ui.env), as well as ui members and Lua globals.
TEST_F(LuaLibraryTest, CheckIdReportsWhatTheChunkEnvironmentFindsFirst) {
    run(R"(
        assert(ui.checkId("free"))
        assert(not ui.checkId("ui"))
        assert(reported[#reported]:find("element id 'ui' collides with the ui table", 1, true), reported[#reported])
        ui.env.helper = function() end -- what `helper = ...` in a UI script does
        assert(not ui.checkId("helper"))
        assert(reported[#reported]:find("collides with script global 'helper'", 1, true), reported[#reported])
        assert(not ui.checkId("state") and not ui.checkId("io"))
    )");
}

// A themeState made inside a component instance re-applies on every change also once the instance is gone: its
// watcher is the app's, not the instance's (a component's own watchers go with it).
TEST_F(LuaLibraryTest, AThemeStateMadeInAComponentOutlivesIt) {
    run(R"(
        local applied = 0
        ui.native.setTheme = function(t) applied = applied + 1; return {} end
        local ts
        local C = ui.component(function()
            ts = ui.themeState { dark = true }
            return ui.Text {}
        end)
        local inst = C {}
        assert(applied == 1, applied)
        inst = nil
        collectgarbage(); collectgarbage()
        ts.dark = false
        assert(applied == 2, "the themeState stopped re-applying: " .. applied)
    )");
}

// A state records nothing for a write that no watcher sees, and drops what it recorded for one that had watchers once
// they ran: keys that come and go (`sel[row] = true`, then `nil`), tables and strings alike, leave nothing behind, with
// or without a "*" watcher. Before, a write counter stayed for every key ever written, and pinned table keys.
TEST_F(LuaLibraryTest, KeysThatComeAndGoDontGrowTheState) {
    run(R"(
        local function grownBy(s)
            collectgarbage(); collectgarbage()
            local before = collectgarbage("count")
            for i = 1, 20000 do
                local row = {}
                s[row] = true
                s[row] = nil
                local key = "key" .. i
                s[key] = i
                s[key] = nil
            end
            collectgarbage(); collectgarbage()
            return collectgarbage("count") - before
        end
        local grown = grownBy(ui.state {})
        assert(grown < 256, ("a state without watchers grew by %.0f KB"):format(grown))
        local watched, calls = ui.state {}, 0
        ui.watch(watched, "*", function() calls = calls + 1 end)
        ui.watch(watched, "other", function() end)
        grown = grownBy(watched)
        assert(calls == 80000, calls)
        assert(grown < 256, ("a watched state grew by %.0f KB"):format(grown))
        -- A nested write of the same key still supersedes the outer one, also on the next write of the key.
        local s, seen = ui.state { v = 0 }, {}
        ui.watch(s, "v", function(n) if n > 10 then s.v = 10 end end)
        ui.watch(s, "*", function(n) seen[#seen + 1] = n end)
        s.v = 15
        assert(table.concat(seen, " ") == "10", table.concat(seen, " "))
        s.v = 20
        assert(table.concat(seen, " ") == "10 10", table.concat(seen, " "))
        s.v = 3
        assert(table.concat(seen, " ") == "10 10 3", table.concat(seen, " "))
    )");
}

// all() and race() take a list with holes to its largest index (or to `list.n`): `{ a, nil, c }`, whose border Lua 5.5
// puts at 1, still waits for (and releases) `c`. A nil is a value like any other: all's result has it, and it wins a
// race at once.
TEST_F(LuaLibraryTest, AllAndRaceTakeTheInputsAfterAHole) {
    run(R"(
        ui.native.requestFrame = function() end
        local a, c = ui.future(), ui.future()
        local all = ui.all({ a, nil, c })
        a:resolve(1)
        assert(all.state == "pending", "all settled without its third input")
        c:resolve(3)
        assert(all.state == "done" and all.value.n == 3, tostring(all.value and all.value.n))
        assert(all.value[1] == 1 and all.value[2] == nil and all.value[3] == 3)
        local x, z = ui.future(), ui.future()
        ui.all({ x, nil, z }):cancel()
        assert(x.state == "cancelled" and z.state == "cancelled", "the input after the hole wasn't released")
        local p, q = ui.future(), ui.future()
        local partial = ui.all({ p, nil, q, n = 1 })
        p:resolve(1)
        assert(partial.state == "done" and partial.value.n == 1 and q.state == "pending", "list.n is the count")
        local r1, r3 = ui.future(), ui.future()
        local race = ui.race({ r1, nil, r3 })
        assert(race.state == "done" and race.value == nil, race.state)
        assert(r1.state == "cancelled" and r3.state == "cancelled", "the input after the hole wasn't released")
        assert(#reported == 0, tostring(reported[1]))
    )");
}

// A long-pending future that timeouts come and go on (and next() futures that are cancelled) keeps the handlers and
// progress forwarders of the consumers still waiting, not one per consumer it ever had. The others run as before, in
// order; a cancelled next() future's handler doesn't run.
TEST_F(LuaLibraryTest, ConsumersThatSettledLeaveNoHandlersOnAPendingFuture) {
    run(R"(
        local clock = 0
        ui.native.time = function() return clock end
        ui.native.requestFrame = function() end
        local ready = ui.future()
        local log = {}
        ready:next(function(v) log[#log + 1] = "next " .. v end)
        ready:onProgress(function(p) log[#log + 1] = "progress " .. p end)
        local maxHandlers, maxProgress = 0, 0
        for i = 1, 10000 do
            local g = ui.timeout(ready, 50)
            if i % 3 == 0 then
                g:cancel()
            elseif i % 3 == 1 then
                g:catch(function() end) -- handled: not reported
                clock = clock + 0.1
                ui.__tick(clock)
                assert(g.state == "failed", g.state)
            else
                local n = ready:next(function() log[#log + 1] = "a cancelled next ran" end)
                n:cancel()
                g:cancel()
            end
            maxHandlers = math.max(maxHandlers, #ready.__handlers)
            maxProgress = math.max(maxProgress, #ready.__onProgress)
        end
        assert(ready.state == "pending", "released by a timeout: " .. ready.state)
        assert(maxHandlers <= 16 and maxProgress <= 16, maxHandlers .. " handlers, " .. maxProgress .. " forwarders")
        local last = ui.timeout(ready, 50)
        local forwarded
        last:onProgress(function(p) forwarded = p end)
        ready:report(0.5)
        ready:resolve("go")
        assert(forwarded == 0.5 and last.state == "done" and last.value == "go", last.state)
        assert(table.concat(log, ", ") == "progress 0.5, next go", table.concat(log, ", "))
        assert(#reported == 0, tostring(reported[1]))
    )");
}

// A model count that is NaN, negative or (in a Repeater, which would build delegates forever) infinite raises, like a
// model without a length; a ListView takes math.huge (its C++ element caps it and reports it).
TEST_F(LuaLibraryTest, ABadModelCountRaises) {
    run(R"(
        local built = 0
        local function delegate()
            built = built + 1
            if built > 1000 then error("delegates built forever") end
            return ui.Text {}
        end
        for _, count in ipairs { 1/0, 0/0, -1 } do
            local rep = ui.Repeater { model = count, delegate = delegate }
            local ok, err = pcall(rep.__children, rep)
            assert(not ok and tostring(err):find("Repeater: a model count must be a number >= 0", 1, true),
                   tostring(err))
        end
        for _, count in ipairs { 0/0, -1 } do
            local list = ui.ListView { model = count, delegate = function() return ui.Text {} end }
            local ok, err = pcall(list.__count, list, 8)
            assert(not ok and tostring(err):find("ListView: a model count must be a number >= 0", 1, true),
                   tostring(err))
        end
        local huge = ui.ListView { model = math.huge, delegate = function() return ui.Text {} end }
        assert(huge.__count(huge, 8) == math.maxinteger)
        local rep = ui.Repeater { model = 2.5, delegate = function() return ui.Text {} end }
        assert(#rep.__children(rep) == 2)
    )");
}

// A container's presence walk that raises half way (a child's presence call) doesn't count as done: the next call with
// the same list walks it again, and the child that leaves is told.
TEST_F(LuaLibraryTest, APresenceWalkThatRaisesIsWalkedAgain) {
    run(R"(
        local leaves, fail = {}, true
        ui.native.presenceLeave = function(c)
            leaves[#leaves + 1] = c.text
            if fail then
                fail = false
                error("leave failed")
            end
            return false
        end
        ui.native.presenceGone = function() return true end
        ui.native.presenceReturn = function() end
        local items = { "a", "b" }
        local rep = ui.Repeater { model = function() return items end, exit = { opacity = 0 },
                                  delegate = function(item) return ui.Text { text = item } end }
        rep.__children(rep)
        items = { "a" }
        local ok, err = pcall(rep.__children, rep)
        assert(not ok and tostring(err):find("leave failed", 1, true), tostring(err))
        local list = rep.__children(rep)
        assert(table.concat(leaves, " ") == "b b", "the walk wasn't done again: " .. table.concat(leaves, " "))
        assert(list[1].text == "a" and list[2] == nil)
    )");
}

// ui.__memory counts the frame callbacks, not the list's own `pruneAt` field.
TEST_F(LuaLibraryTest, MemoryStatsCountTheFrameCallbacks) {
    run(R"(
        local stops = {}
        for i = 1, 20 do stops[i] = ui.onFrame(function() end) end
        assert(ui.__memory().frameCallbacks == 20, ui.__memory().frameCallbacks)
        for i = 1, 20 do stops[i]() end
        assert(ui.__memory().frameCallbacks == 0, ui.__memory().frameCallbacks)
    )");
}

// A bind given to a Responsive size class is reported, and shows nothing: it isn't an element (before, the bind table
// was shown as a child).
TEST_F(LuaLibraryTest, ResponsiveReportsABindAsASizeClass) {
    run(R"(
        ui.sizeClass = function() return "compact" end
        local s = ui.state { page = ui.Text {} }
        local r = ui.Responsive { compact = ui.bind(s, "page") }
        assert(r:__children()[1] == nil)
        assert(#reported == 1, #reported)
        assert(reported[1]:find("Responsive: a size class takes an element, false or a function, not a bind", 1, true),
               reported[1])
    )");
}
