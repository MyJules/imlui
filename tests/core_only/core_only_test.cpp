// A program with the core alone: no FEATURES (tests/CMakeLists.txt, imlui_core_only_tests). Its generated
// linkedFeatures() is empty, none of a feature's files or Lua functions is there, and a script that calls a feature's
// function gets an error naming the feature and the FEATURES line, at its own line. (That none of a feature's code is
// in it is the link-map check's, feature_isolation.link_map.)
#include <gtest/gtest.h>

import std;

import imlui;
import imlui.testing;

using namespace imlui;

TEST(CoreOnlyTest, LinksNoFeature) {
    EXPECT_TRUE(linkedFeatures().empty());
    EXPECT_EQ(linkedFeature("notifications"), nullptr);
    EXPECT_EQ(linkedFeature("audio"), nullptr);
    EXPECT_TRUE(linkedFeaturePackages().empty());
    EXPECT_FALSE(featuresBlockPermission("notifications"));
}

TEST(CoreOnlyTest, ScriptsSeeNoFeature) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        assert(type(features()) == "table" and #features() == 0, "features() isn't empty")
        assert(ui.features ~= nil and #ui.features() == 0)
        assert(ui.native.notify == nil and ui.native.shownNotifications == nil,
               "a feature's native functions are there")
        assert(ui.native.audioPlay == nil and ui.native.audioLoad == nil, "the audio feature's functions are there")
        assert(ui.native.features ~= nil)
    )"),
              "");
    EXPECT_FALSE(h.resources().exists("imlui:/imlui/_features/notifications.lua"));
    EXPECT_FALSE(h.resources().exists("imlui:/definitions/features/notifications.lua"));
    EXPECT_FALSE(h.resources().exists("imlui:/imlui/_features/audio.lua"));
    EXPECT_FALSE(h.resources().exists("imlui:/definitions/features/audio.lua"));
    EXPECT_TRUE(luaui::errors().empty());
}

// Each of the notifications and audio features' names raises, at the caller's line, an error that says the
// feature isn't linked and how to link it.
TEST(CoreOnlyTest, AnUnlinkedFeatureIsAClearError) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        local function check(name, call, feature)
            feature = feature or "notifications"
            local ok, err = pcall(call)
            assert(not ok, name .. " didn't raise")
            assert(err:find(name .. ": the " .. feature .. " feature isn't linked in this program", 1, true), err)
            assert(err:find("FEATURES " .. feature, 1, true), err)
            -- At the caller's line: the chunk's position, not the DSL's.
            assert(err:match("^[^:]+:%d+: " .. name), err)
            assert(not err:find("imlui.lua", 1, true), err)
        end
        check("notify", function() notify { title = "t" } end)
        check("cancelNotification", function() cancelNotification("id") end)
        check("onNotification", function() onNotification(function() end) end)
        check("notify", function() ui.notify { title = "t" } end)
        check("playSound", function() playSound("click.wav") end, "audio")
        check("preloadSound", function() preloadSound("click.wav") end, "audio")
        check("onAudioDevicesChanged", function() onAudioDevicesChanged(function() end) end, "audio")
        check("audio.volume", function() return audio.volume end, "audio")
        check("audio.outputs", function() audio.outputs() end, "audio")
        check("audio.output", function() audio.output = nil end, "audio")
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}
