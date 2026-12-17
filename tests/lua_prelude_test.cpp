// Tests for parts of src/resources/imlui.lua that scripts reach as plain globals or small ui.* helpers: what a
// shipped build lets load/loadfile/dofile load, ui.raw, and require.
#include <gtest/gtest.h>

import std;

import lua;
import imlui.resources.directory_mount;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;

// A shipped build (`fullDebug` false) loads text chunks only: load, loadfile and dofile refuse a binary (string.dump)
// chunk whatever mode they're asked for, since Lua doesn't verify bytecode. Text still loads, with the same arguments
// (an environment passed as nil is still nil). True or absent (a stand-in native): binary chunks load as in plain Lua.
TEST(LuaPreludeLoad, ShippedBuildsLoadTextChunksOnly) {
    for (const char* flag : {"false", "true", "nil"}) {
        SCOPED_TRACE(flag);
        lua::State* state = lua::newstate();
        lua::openlibs(state);
        const std::string boot =
            std::string{"package.path = '"} + IMLUI_RESOURCES_DIR + "/?.lua;' .. package.path\n" +
            "package.preload['imlui.native'] = function() return { time = function() return 0 " +
            "end, log = function() end, reportError = function() end, fullDebug = " + flag + " } end\n" +
            R"(
            local ui = require("imlui")
            local shipped = ui.native.fullDebug == false
            local binary = string.dump(function() return 42 end)
            local path = os.tmpname()
            local file = assert(io.open(path, "wb"))
            file:write(binary)
            file:close()

            local fn, err = load(binary, "=bin", "b")
            local fromFile, fileErr = loadfile(path, "bt")
            local done, doResult = pcall(dofile, path)
            os.remove(path)
            if shipped then
                assert(fn == nil and err:find("binary chunk", 1, true), tostring(err))
                assert(fromFile == nil and fileErr:find("binary chunk", 1, true), tostring(fileErr))
                assert(not done and doResult:find("binary chunk", 1, true), tostring(doResult))
            else
                assert(fn() == 42 and fromFile() == 42 and done and doResult == 42)
            end

            assert(load("return 1 + 1")() == 2)
            assert(load("return x", "=text", "t", { x = 7 })() == 7)
            local noEnv = load("return x", "=text", "bt", nil)
            assert(not pcall(noEnv)) -- _ENV is nil: reading a global raises
            local parts = { "return ", "3" }
            assert(load(function() return table.remove(parts, 1) end)() == 3))";
        ASSERT_EQ(lua::loadbuffer(state, boot, "=test"), lua::ok) << lua::tostring(state, -1);
        EXPECT_EQ(lua::pcall(state, 0, 0, 0), lua::ok) << lua::tostring(state, -1);
        lua::close(state);
    }
}

// The same through the engine's state: a script's load refuses a binary chunk unless the host gives scripts the
// whole debug library.
TEST(LuaPreludeLoad, ScriptsLoadBinaryChunksOnlyWithTheFullDebugLibrary) {
    for (const bool full : {false, true}) {
        SCOPED_TRACE(full ? "full" : "shipped");
        test::HeadlessFrame h{test::HeadlessFrame::Options{.fullDebug = full}};
        EXPECT_EQ(h.run(std::string{"local full = "} + (full ? "true" : "false") + R"(
            local fn, err = load(string.dump(function() return 1 end))
            if full then
                assert(fn() == 1)
            else
                assert(fn == nil and err:find("binary chunk", 1, true), tostring(err))
            end
            assert(load("return 2")() == 2))"),
                  "");
    }
}

// ui.raw returns a state's own table (writes to it bypass the proxy: no watcher runs), and any other value as it is.
TEST(LuaPreludeRaw, ReturnsTheStatesTableOrTheValueItself) {
    test::HeadlessFrame h;
    EXPECT_EQ(h.run(R"(
        local s = state { n = 1, list = { 1, 2 } }
        local t = raw(s)
        assert(t ~= s and getmetatable(t) == nil and rawget(t, "n") == 1 and t.list == s.list)
        local seen = 0
        watch(s, "n", function() seen = seen + 1 end)
        t.n = 5
        assert(s.n == 5 and seen == 0)
        s.n = 6
        assert(t.n == 6 and seen == 1)
        assert(ui.raw == raw and raw(t) == t)
        local plain = {}
        assert(raw(plain) == plain and raw(3) == 3 and raw("x") == "x" and raw(nil) == nil)
    )"),
              "");
}

// require finds a component next to the entry script, caches it in package.loaded, and falls back to imlui:/. It has
// no other name.
TEST(LuaPreludeRequire, LoadsAComponentNextToTheEntryScript) {
    test::TempDir dir;
    dir.write("main.lua", "return Column {}");
    dir.write("Badge.lua", R"(
        ui.badgeLoads = (ui.badgeLoads or 0) + 1
        return component(function(props) return Text { text = props.label } end))");
    test::HeadlessFrame h;
    h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
    EXPECT_EQ(h.run(R"(
        assert(ui.import == nil and import == nil)
        ui.__load("app:/main.lua")
        local Badge = require "Badge"
        assert(require("Badge") == Badge and package.loaded.Badge == Badge)
        assert(ui.badgeLoads == 1)
        local text = Badge { label = "new" }
        assert(text.__type == "Text" and text.text == "new")
        assert(require("imlui") == ui)
        local ok, err = pcall(require, "Nope")
        assert(not ok and err:find("no resource 'app:/Nope.lua'", 1, true), err)
    )"),
              "");
}

// The linked features' Lua parts (native.features()): each feature the second list names has a part, which imlui.lua
// runs with ui; one it leaves out (twemoji's files are a font: LinkedFeature::luaPart false) has none looked for. A
// part that isn't there is an error naming it, not a feature silently missing its functions.
TEST(LuaPreludeFeatures, RunsEachPartAndAMissingOneIsAnError) {
    for (const bool withPart : {true, false}) {
        SCOPED_TRACE(withPart);
        lua::State* state = lua::newstate();
        lua::openlibs(state);
        std::string boot = std::string{"package.path = '"} + IMLUI_RESOURCES_DIR + "/?.lua;' .. package.path\n" +
                           R"(package.preload['imlui.native'] = function() return { time = function() return 0 end,
                               log = function() end, reportError = function() end,
                               features = function() return { "tea", "font" }, { tea = true } end } end
                           )";
        if (withPart)
            boot += "package.preload['imlui._features.tea'] = function(ui) ui.tea = function() return 'hot' end end\n";
        boot += R"(
            local ok, ui = pcall(require, "imlui")
            if WITH_PART then
                assert(ok, ui)
                assert(ui.tea() == "hot")
                local names = ui.features()
                assert(#names == 2 and names[1] == "tea" and names[2] == "font")
            else
                assert(not ok and ui:find("module 'imlui._features.tea' not found", 1, true), ui)
            end)";
        lua::pushboolean(state, withPart);
        lua::setglobal(state, "WITH_PART");
        ASSERT_EQ(lua::loadbuffer(state, boot, "=test"), lua::ok) << lua::tostring(state, -1);
        EXPECT_EQ(lua::pcall(state, 0, 0, 0), lua::ok) << lua::tostring(state, -1);
        lua::close(state);
    }
}
