// A program that links imlui and draws no UI: imlui_set_skins(imlui_no_skins_tests none) (tests/CMakeLists.txt). Its
// build links, registers and packs no skin and no icon pack, so its generated lists are empty; what doesn't draw (Lua,
// the resources) works, and what needs a skin (a frame, a theme, a window) is a clear error naming SKINS none, never a
// crash. Its own executable: every other test program chooses skins.
#include <gtest/gtest.h>

import std;

import imlui;
import imlui.platform.process;
import imlui.testing;

using namespace imlui;

namespace {

/// The words every error of a program with no skin starts with (noSkinsError()).
constexpr std::string_view builtWithNone = "this program was built with SKINS none";

/// Whether `errors` holds exactly one error, which contains `builtWithNone` and `what`.
::testing::AssertionResult oneNoSkinsError(const std::vector<std::string>& errors, std::string_view what) {
    if (errors.size() != 1) {
        std::string all;
        for (const std::string& error : errors)
            all += "\n  " + error;
        return ::testing::AssertionFailure() << errors.size() << " errors, expected one:" << all;
    }
    if (!errors[0].contains(builtWithNone) || !errors[0].contains(what))
        return ::testing::AssertionFailure() << "'" << errors[0] << "' doesn't say '" << builtWithNone << "' and '"
                                             << what << "'";
    return ::testing::AssertionSuccess();
}

} // namespace

// The generated lists are empty: no skin, no base skin, no icon pack, none of their files; nothing is registered and
// there is no default design.
TEST(NoSkinsTest, LinksNoSkinOrPack) {
    EXPECT_TRUE(linkedSkins().empty());
    EXPECT_TRUE(linkedBaseSkins().empty());
    EXPECT_TRUE(linkedIconPacks().empty());
    EXPECT_TRUE(linkedSkinPackages().empty());
    EXPECT_TRUE(linkedIconPackPackages().empty());
    EXPECT_FALSE(hasAnySkin());
    EXPECT_TRUE(skinNames().empty());
    EXPECT_EQ(defaultDesign(), "");
    EXPECT_FALSE(hasSkin("material"));
    EXPECT_FALSE(hasSkin("fluent"));
    EXPECT_FALSE(hasSkin(""));
}

// What draws nothing works: a Lua state with the library loaded runs scripts, and the library's own files are there
// with no skin's or pack's fonts.
TEST(NoSkinsTest, RunsScriptsWithoutAUi) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        local parts = {}
        for word in ("a,b,c"):gmatch("[^,]+") do parts[#parts + 1] = word end
        assert(#parts == 3 and string.format("%d", 6 * 7) == "42")
    )"),
              "");
    EXPECT_TRUE(h.resources().exists("imlui:/imlui.lua"));
    EXPECT_FALSE(h.resources().exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_FALSE(h.resources().exists("imlui:/fonts/MaterialIconsRound-Regular.otf"));
    EXPECT_FALSE(h.resources().exists("imlui:/fonts/FluentSystemIcons-Regular.ttf"));
    EXPECT_TRUE(iconPackNames().empty());
    EXPECT_TRUE(luaui::errors().empty());
}

// A frame of elements is an error that says why, once, and draws nothing; the frames after it don't repeat it.
TEST(NoSkinsTest, AFrameIsAClearError) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    ASSERT_EQ(h.run(R"(root = Column { Button { id = "b", text = "Go" }, Text { text = "t" }, Switch {} })"), "");
    h.renderFrames("root", 3);
    EXPECT_TRUE(oneNoSkinsError(luaui::errors(), "a frame"));
    luaui::clearErrors();
}

// A theme is an error that says why, and not "unknown design": there are no designs at all.
TEST(NoSkinsTest, AThemeIsAClearError) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(theme { design = "material", dark = false })"), "");
    EXPECT_TRUE(oneNoSkinsError(luaui::errors(), "a theme"));
    EXPECT_EQ(theme().design, "");
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(theme { seed = "#336699" })"), "");
    EXPECT_TRUE(oneNoSkinsError(luaui::errors(), "a theme"));
    luaui::clearErrors();
    // schemeFor() only computes a scheme: no theme is set, so no error.
    EXPECT_EQ(h.run(R"(assert(ui.schemeFor { seed = "#336699", dark = true }.primary))"), "");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// skin() asked for anyway (C++ that draws a control itself) gives a skin that draws and measures nothing.
TEST(NoSkinsTest, SkinIsOneThatDrawsNothing) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    EXPECT_EQ(skin().name(), "");
    EXPECT_TRUE(skin().iconNames().empty());
    EXPECT_EQ(skin().iconButtonSize().x, 0.0f);
    EXPECT_FALSE(skin().applicationBackground());
}

// The Engine doesn't open a window: run() logs the error and returns 1, and ends what the host started while it set up
// (as a run that writes the Lua definitions does): the posted work and the C++ timers are dropped, unrun, and the
// background pool is stopped, its task run or dropped.
TEST(NoSkinsTest, AnEngineDoesntRun) {
    const std::optional<std::filesystem::path> self = platform::executablePath();
    ASSERT_TRUE(self);
    std::string exe = self->string();
    char* argv[] = {exe.data(), nullptr};
    Engine engine{defaultConfig(1, argv)};
    const auto held = std::make_shared<int>(0);
    engine.post([held] { ++*held; });
    addMainTimer(0.0, [held] { ++*held; });
    runInBackground([held](std::stop_token) {});
    EXPECT_EQ(engine.run(), 1);
    EXPECT_EQ(postedCount(), 0u);
    EXPECT_EQ(mainTimerCount(), 0u);
    EXPECT_EQ(backgroundTaskCount(), 0u);
    EXPECT_EQ(held.use_count(), 1); // all three let go of it
    EXPECT_EQ(*held, 0);            // the posted work and the timer never ran
}
