// A feature declared the way an app declares its own (tests/CMakeLists.txt: imlui_feature(app_style ... NAMES
// appStyleGreet), outside imlui's source folder), alone: its function works, imlui's notifications feature isn't
// linked here, so its names and its permission are errors that name it.
#include <gtest/gtest.h>

import std;

import app_style.backends.gui;
import imlui;
import imlui.features.linked;
import imlui.runtime.permissions;
import imlui.testing;

using namespace imlui;

TEST(AppStyleFeatureTest, IsLinkedAlone) {
    ASSERT_EQ(linkedFeatures().size(), 1U);
    EXPECT_EQ(linkedFeatures()[0].name, "app_style");
    // The build declared both features, with their names and permissions.
    EXPECT_EQ(declaredFeatureOf(FeatureName::Kind::Lua, "appStyleGreet"), "app_style");
    EXPECT_EQ(declaredFeatureOf(FeatureName::Kind::Lua, "notify"), "notifications");
    EXPECT_EQ(declaredFeatureOf(FeatureName::Kind::Permission, "notifications"), "notifications");
    EXPECT_EQ(declaredFeatureOf(FeatureName::Kind::Lua, "nothing"), "");
}

// Its part for a backend the program has (gui, which a target made with add_executable gets), used only while the app is
// shown in that one.
TEST(AppStyleFeatureTest, ItsPartForTheBackend) {
    ASSERT_EQ(linkedBackendParts().size(), 1U);
    EXPECT_EQ(linkedBackendParts()[0].feature, "app_style");
    EXPECT_EQ(linkedBackendParts()[0].backend, "gui");
    EXPECT_FALSE(app_style::backends::gui::inUse());
    useBackendParts("gui");
    EXPECT_TRUE(app_style::backends::gui::inUse());
    useBackendParts("tui");
    EXPECT_FALSE(app_style::backends::gui::inUse());
}

TEST(AppStyleFeatureTest, ItsFunctionWorksAndAnotherFeaturesNamesAreErrors) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        assert(table.concat(features(), ",") == "app_style", table.concat(features(), ","))
        assert(appStyleGreet("you") == "hello you")
        local ok, err = pcall(function() notify { title = "t" } end)
        assert(not ok and err:find("notify: the notifications feature isn't linked in this program", 1, true), err)
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

// `notifications` is the notifications feature's permission: unknown here, with an error that names the feature.
TEST(AppStyleFeatureTest, AnUnlinkedFeaturesPermissionNamesTheFeature) {
    EXPECT_FALSE(permissions::isKnown("notifications"));
    EXPECT_EQ(permissions::unknownMessage("notifications"),
              "permission 'notifications' is the notifications feature's, which isn't linked in this program: add it "
              "to the program's FEATURES (imlui_add_app(<target> ... FEATURES notifications))");
    EXPECT_TRUE(permissions::androidMapping("notifications", 33).permissions.empty());
    EXPECT_EQ(permissions::windowsSettingsUri("notifications"), "ms-settings:privacy");
}
