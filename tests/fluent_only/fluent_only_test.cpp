// A program that chooses the Fluent skin alone (imlui_set_skins(imlui_fluent_only_tests fluent), tests/CMakeLists.txt):
// Fluent is its one design and so its default (a theme with no `design` draws Fluent), Material isn't registered (a
// theme that asks for it is told which designs there are), and it links the icon pack "fluent" and no other, so
// Material Icons is neither in it nor mounted, every control icon has a Fluent glyph, and a name Fluent's pack doesn't
// have is missing (a placeholder). Nor are Material's fonts (Roboto, the Material skin's files): the library carries
// no fonts of its own. Its own executable: imlui_tests links both skins and both packs.
#include <gtest/gtest.h>

import std;

import imlui;
import imlui.platform.process;
import imlui.testing;
import imlui.theme.theme_for;

using namespace imlui;

namespace {

/// What every file of the Material skin and the icon pack "material" is named (src/imlui/skin/material/resources.lua,
/// src/imlui/icons/material/resources.lua).
constexpr std::array<std::string_view, 6> materialFiles{
    "imlui:/fonts/Roboto-Regular.ttf",
    "imlui:/fonts/Roboto-Medium.ttf",
    "imlui:/fonts/LICENSE-Roboto.txt",
    "imlui:/fonts/MaterialIconsRound-Regular.otf",
    "imlui:/fonts/MaterialIconsRound-Regular.codepoints",
    "imlui:/fonts/LICENSE-MaterialIcons.txt",
};

/// Applies `code` (a theme), which takes effect at the next frame, as in the Engine.
void applyTheme(imlui::testing::HeadlessFrame& h, std::string_view code) {
    ASSERT_EQ(h.run(code), "");
    ASSERT_EQ(h.run("root = Column {}"), "");
    h.renderFrames("root", 2);
}

} // namespace

// The generated lists: the Fluent skin and its pack, no other.
TEST(FluentOnlyTest, LinksTheFluentPackAlone) {
    ASSERT_EQ(linkedSkins().size(), 1u);
    EXPECT_EQ(linkedSkins()[0].name, "fluent");
    ASSERT_EQ(linkedIconPacks().size(), 1u);
    EXPECT_EQ(linkedIconPacks()[0].name, "fluent");
    EXPECT_EQ(iconPackNames(), std::vector<std::string>{"fluent"});
    EXPECT_EQ(findIconPack("material"), nullptr);
}

// Fluent alone is registered, and is the default design: Theme{}'s, and a Lua theme's without `design`. Material, not
// chosen, is an unknown design, reported with the designs there are, and the theme keeps Fluent.
TEST(FluentOnlyTest, FluentIsTheOnlyDesignAndTheDefault) {
    EXPECT_EQ(skinNames(), std::vector<std::string>{"fluent"});
    EXPECT_FALSE(hasSkin("material"));
    EXPECT_FALSE(hasDesign("material"));
    EXPECT_EQ(defaultDesign(), "fluent");
    EXPECT_EQ(Theme{}.design, "fluent");

    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    applyTheme(h, R"(theme { dark = false })");
    EXPECT_EQ(theme().design, "fluent");
    EXPECT_EQ(skin().name(), "fluent");
    EXPECT_TRUE(luaui::errors().empty());

    applyTheme(h, R"(theme { design = "material" })");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("theme.design: unknown design 'material' (registered: 'fluent';"),
              std::string::npos)
        << luaui::errors()[0];
    EXPECT_NE(luaui::errors()[0].find("using 'fluent'"), std::string::npos) << luaui::errors()[0];
    EXPECT_EQ(theme().design, "fluent");
    EXPECT_EQ(skin().name(), "fluent");
    luaui::clearErrors();
}

// An app that sets no theme has its design's own colors, not Theme{}'s, which are Material's.
TEST(FluentOnlyTest, AnAppWithNoThemeHasFluentsColors) {
    const Theme own = themeFor("fluent", true);
    const Theme unset = defaultTheme();
    EXPECT_EQ(unset.design, "fluent");
    EXPECT_EQ(unset.seed, own.seed);
    if (!unset.contrast) EXPECT_EQ(unset.scheme.primary, own.scheme.primary); // not with the OS in high contrast
}

// The harness's files (the library's packages and the linked add-ons') and defaultConfig()'s have Fluent's font and
// codepoints and Selawik, and none of the Material skin's nor Material Icons' files. In a packed build bin/ holds
// imlui_skin_material.pak and imlui_icons_material.pak too, for the programs that link them, and this one mounts
// neither.
TEST(FluentOnlyTest, ItsFilesHaveNoMaterialFiles) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/FluentSystemIcons-Regular.ttf"));
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Selawik-Regular.ttf"));
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/NotoSans-Regular.ttf"));
    for (const std::string_view file : materialFiles)
        EXPECT_FALSE(h.resources().exists(file)) << file;

    const std::optional<std::filesystem::path> self = platform::executablePath();
    ASSERT_TRUE(self);
    std::string exe = self->string();
    char* argv[] = {exe.data(), nullptr};
    const EngineConfig cfg = defaultConfig(1, argv);
    EXPECT_TRUE(cfg.resources.exists("imlui:/fonts/FluentSystemIcons-Regular.codepoints"));
    for (const std::string_view file : materialFiles)
        EXPECT_FALSE(cfg.resources.exists(file)) << file;
    for (const std::string& line : cfg.resources.describe()) {
        EXPECT_EQ(line.find("imlui_icons_material"), std::string::npos) << line;
        EXPECT_EQ(line.find("imlui_skin_material"), std::string::npos) << line;
    }
}

// Every icon the Fluent skin draws comes from Fluent's pack. Material Icons' names (and a qualified Material one) are
// missing: no pack translates another's names.
TEST(FluentOnlyTest, ControlIconsDrawWithFluent) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    applyTheme(h, R"(theme { design = "fluent" })");
    EXPECT_EQ(activeIconPack(), "fluent");
    for (const std::string_view name : skin().iconNames()) {
        const IconGlyph g = iconGlyph(name);
        EXPECT_EQ(g.pack, "fluent") << name;
        EXPECT_FALSE(g.text.empty()) << name;
    }
    EXPECT_FALSE(hasIcon("close"));
    EXPECT_FALSE(hasIcon("pets"));
    EXPECT_FALSE(hasIcon("material:home"));
    EXPECT_TRUE(hasIcon("fluent:dismiss"));
    EXPECT_EQ(h.run(R"(
        local packs = ui.iconPacks()
        assert(#packs == 1 and packs[1] == "fluent", table.concat(packs, ", "))
        assert(hasIcon("home") and hasIcon("dismiss") and not hasIcon("pets") and not hasIcon("close"))
    )"),
              "");
    // A frame with a missing name draws (its placeholder) without an error.
    ASSERT_EQ(h.run(R"(root = Row { Icon { "pets" }, Button { text = "OK", icon = "pets" } })"), "");
    h.renderFrames("root", 2);
    EXPECT_TRUE(luaui::errors().empty());
}
