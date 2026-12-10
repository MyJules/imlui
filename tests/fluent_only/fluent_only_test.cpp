// A program that chooses the Fluent skin alone (imlui_set_skins(imlui_fluent_only_tests fluent), tests/CMakeLists.txt):
// it links the icon pack "fluent" and no other, so Material Icons is neither in it nor mounted, Material's design
// (still built in) draws with Fluent's glyphs, every control icon still has one, and a name Fluent's pack doesn't map
// is missing (a placeholder). Its own executable: imlui_tests links every pack, as every program that chooses none.
#include <gtest/gtest.h>

import std;

import imlui;
import imlui.platform.process;
import imlui.testing;

using namespace imlui;

namespace {

/// What every file of the icon pack "material" is named (src/imlui/icons/material/resources.lua).
constexpr std::array<std::string_view, 3> materialIconFiles{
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

// The harness's files (the library's packages and the linked add-ons') and defaultConfig()'s have Fluent's font and
// codepoints, and none of Material Icons' files. In a packed build bin/ holds imlui_icons_material.pak too, for the
// programs that link it, and this one doesn't mount it.
TEST(FluentOnlyTest, ItsFilesHaveNoMaterialIcons) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/FluentSystemIcons-Regular.ttf"));
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Roboto-Regular.ttf"));
    for (const std::string_view file : materialIconFiles)
        EXPECT_FALSE(h.resources().exists(file)) << file;

    const std::optional<std::filesystem::path> self = platform::executablePath();
    ASSERT_TRUE(self);
    std::string exe = self->string();
    char* argv[] = {exe.data(), nullptr};
    const EngineConfig cfg = defaultConfig(1, argv);
    EXPECT_TRUE(cfg.resources.exists("imlui:/fonts/FluentSystemIcons-Regular.codepoints"));
    for (const std::string_view file : materialIconFiles)
        EXPECT_FALSE(cfg.resources.exists(file)) << file;
    for (const std::string& line : cfg.resources.describe())
        EXPECT_EQ(line.find("imlui_icons_material"), std::string::npos) << line;
}

// Every control icon has a glyph under either design, from Fluent's pack: Material's design, whose own pack isn't
// linked, falls through to it. A name Fluent's table doesn't map, or a qualified Material one, is missing.
TEST(FluentOnlyTest, ControlIconsDrawWithFluentUnderEveryDesign) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(h, std::format(R"(theme {{ design = "{}" }})", design));
        EXPECT_EQ(activeIconPack(), design);
        for (const std::string_view name : controlIcons) {
            const IconGlyph g = iconGlyph(name);
            EXPECT_EQ(g.pack, "fluent") << design << ": " << name;
            EXPECT_FALSE(g.text.empty()) << design << ": " << name;
        }
    }
    EXPECT_FALSE(hasIcon("pets"));
    EXPECT_FALSE(hasIcon("material:home"));
    EXPECT_TRUE(hasIcon("fluent:dismiss"));
    EXPECT_EQ(h.run(R"(
        local packs = ui.iconPacks()
        assert(#packs == 1 and packs[1] == "fluent", table.concat(packs, ", "))
        assert(hasIcon("home") and not hasIcon("pets"))
    )"),
              "");
    // A frame with a missing name draws (its placeholder) without an error.
    ASSERT_EQ(h.run(R"(root = Row { Icon { "pets" }, Button { text = "OK", icon = "pets" } })"), "");
    h.renderFrames("root", 2);
    EXPECT_TRUE(luaui::errors().empty());
}
