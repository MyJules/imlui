// A program that chooses Material only (imlui_set_skins(imlui_material_only_tests material), tests/CMakeLists.txt): it
// registers Material alone, so it has no "fluent" design, a theme that asks for one is told which designs there are,
// and its files hold no Fluent font; and it links Material's icon pack alone, so Fluent UI System Icons isn't there
// either. Its own executable: imlui_tests links both skins imlui ships.
#include <gtest/gtest.h>

import std;

import imlui;
import imlui.platform.process;
import imlui.testing;

using namespace imlui;

namespace {

/// What every font file the Fluent skin and its icon pack carry is named (src/imlui/skin/fluent/resources.lua,
/// src/imlui/icons/fluent/resources.lua).
constexpr std::array<std::string_view, 11> fluentFiles{
    "imlui:/fonts/Selawik-Regular.ttf",
    "imlui:/fonts/Selawik-Semibold.ttf",
    "imlui:/fonts/LICENSE-Selawik.txt",
    "imlui:/fonts/NotoSans-Regular.ttf",
    "imlui:/fonts/NotoSans-Semibold.ttf",
    "imlui:/fonts/LICENSE-NotoSans.txt",
    "imlui:/fonts/Inter-Arrows-Selawik-Regular.ttf",
    "imlui:/fonts/Inter-Arrows-Selawik-Semibold.ttf",
    "imlui:/fonts/FluentSystemIcons-Regular.ttf",
    "imlui:/fonts/FluentSystemIcons-Regular.codepoints",
    "imlui:/fonts/LICENSE-FluentSystemIcons.txt",
};

} // namespace

// The generated linkedSkins() of this program lists Material alone, the one design and so the default.
TEST(MaterialOnlyTest, LinksMaterialAlone) {
    ASSERT_EQ(linkedSkins().size(), 1u);
    EXPECT_EQ(linkedSkins()[0].name, "material");
    EXPECT_EQ(defaultDesign(), "material");
    ASSERT_EQ(linkedSkinPackages().size(), 1u); // Material's fonts, imlui_skin_material's files
    EXPECT_EQ(linkedSkinPackages()[0].mountPoint, "imlui:/fonts/");
    EXPECT_FALSE(hasSkin("fluent"));
    EXPECT_FALSE(hasDesign("fluent"));
    EXPECT_TRUE(hasSkin("material"));
    EXPECT_EQ(skinNames(), std::vector<std::string>{"material"});
}

// `theme { design = "fluent" }` is an unknown design, reported with the designs there are (Material alone), and the
// theme keeps the default, Material. ui.designs() lists Material alone.
TEST(MaterialOnlyTest, AFluentThemeIsAnUnknownDesign) {
    imlui::testing::HeadlessFrame h;
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(theme { design = "fluent" })"), "");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("theme.design: unknown design 'fluent' (registered: 'material';"),
              std::string::npos)
        << luaui::errors()[0];
    EXPECT_NE(luaui::errors()[0].find("using 'material'"), std::string::npos) << luaui::errors()[0];
    EXPECT_EQ(skin().name(), "material");
    EXPECT_EQ(h.run(R"(
        local list = ui.designs()
        assert(#list == 1 and list[1].name == "material" and list[1].base == nil)
    )"),
              "");
    luaui::clearErrors();
}

// The library's files without Fluent's: the harness's (the library's packages and the linked skin's, Material's) and
// defaultConfig()'s have Roboto and Material Icons at imlui:/fonts/, and no Selawik nor Fluent UI System Icons.
TEST(MaterialOnlyTest, ItsFilesHaveNoFluentFonts) {
    imlui::testing::HeadlessFrame h;
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/MaterialIconsRound-Regular.otf"));
    for (const std::string_view file : fluentFiles)
        EXPECT_FALSE(h.resources().exists(file)) << file;

    // defaultConfig() as the program's host calls it, from its folder: in a packed build bin/ holds
    // imlui_skin_fluent.pak too, for the programs that link Fluent, and this one doesn't mount it.
    const std::optional<std::filesystem::path> self = platform::executablePath();
    ASSERT_TRUE(self);
    std::string exe = self->string();
    char* argv[] = {exe.data(), nullptr};
    const EngineConfig cfg = defaultConfig(1, argv);
    EXPECT_TRUE(cfg.resources.exists("imlui:/fonts/Roboto-Regular.ttf"));
    for (const std::string_view file : fluentFiles)
        EXPECT_FALSE(cfg.resources.exists(file)) << file;
}

// The icon pack "material" alone: every control icon from it, a qualified Fluent name missing.
TEST(MaterialOnlyTest, LinksTheMaterialPackAlone) {
    ASSERT_EQ(linkedIconPacks().size(), 1u);
    EXPECT_EQ(linkedIconPacks()[0].name, "material");
    EXPECT_EQ(iconPackNames(), std::vector<std::string>{"material"});
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    // The theme applied, as the Engine does at startup.
    ASSERT_EQ(h.run(R"(theme { design = "material" } root = Column {})"), "");
    h.renderFrames("root", 2);
    EXPECT_EQ(activeIconPack(), "material");
    for (const std::string_view name : skin().iconNames())
        EXPECT_EQ(iconGlyph(name).pack, "material") << name;
    EXPECT_TRUE(hasIcon("pets"));
    EXPECT_TRUE(hasIcon("material:home"));
    EXPECT_FALSE(hasIcon("fluent:dismiss"));
    EXPECT_EQ(h.run(R"(
        local packs = ui.iconPacks()
        assert(#packs == 1 and packs[1] == "material", table.concat(packs, ", "))
    )"),
              "");
}
