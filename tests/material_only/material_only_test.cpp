// A program that chooses Material only (imlui_set_skins(imlui_material_only_tests material), tests/CMakeLists.txt): it
// links no add-on skin, so it has no "fluent" design, a theme that asks for one is told which designs there are, and
// its files hold no Fluent font. Its own executable: imlui_tests links every skin, as every program that chooses none.
#include <gtest/gtest.h>

import std;

import imlui;
import imlui.testing;

using namespace imlui;

namespace {

/// What every font file the Fluent skin carries is named (src/imlui/skin/fluent/resources.lua).
constexpr std::array<std::string_view, 6> fluentFiles{
    "imlui:/fonts/Selawik-Regular.ttf",           "imlui:/fonts/Selawik-Semibold.ttf",
    "imlui:/fonts/LICENSE-Selawik.txt",           "imlui:/fonts/FluentSystemIcons-Regular.ttf",
    "imlui:/fonts/FluentSystemIcons-Regular.codepoints", "imlui:/fonts/LICENSE-FluentSystemIcons.txt",
};

} // namespace

// The generated linkedSkins() of this program is empty: Material, built in, is the one design.
TEST(MaterialOnlyTest, LinksNoAddOnSkin) {
    EXPECT_TRUE(linkedSkins().empty());
    EXPECT_TRUE(linkedSkinPackages().empty());
    EXPECT_FALSE(hasSkin("fluent"));
    EXPECT_FALSE(hasDesign("fluent"));
    EXPECT_TRUE(hasSkin("material"));
    EXPECT_EQ(skinNames(), std::vector<std::string>{"material"});
}

// `theme { design = "fluent" }` is an unknown design, reported with the designs there are (Material alone), and the
// theme keeps Material. ui.skins() lists Material alone.
TEST(MaterialOnlyTest, AFluentThemeIsAnUnknownDesign) {
    imlui::testing::HeadlessFrame h;
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(theme { design = "fluent" })"), "");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("theme.design: unknown design 'fluent' (registered: 'material')"),
              std::string::npos)
        << luaui::errors()[0];
    EXPECT_EQ(skin().name(), "material");
    EXPECT_EQ(h.run(R"(
        local names = ui.skins()
        assert(#names == 1 and names[1] == "material", table.concat(names, ", "))
    )"),
              "");
    luaui::clearErrors();
}

// The library's files without Fluent's: the harness's (the library's packages and the linked skins', none) and
// defaultConfig()'s have Roboto and Material Icons at imlui:/fonts/, and no Selawik nor Fluent UI System Icons.
TEST(MaterialOnlyTest, ItsFilesHaveNoFluentFonts) {
    imlui::testing::HeadlessFrame h;
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/MaterialIconsRound-Regular.otf"));
    for (const std::string_view file : fluentFiles)
        EXPECT_FALSE(h.resources().exists(file)) << file;

#if IMLUI_TEST_PACKED_RESOURCES
    // defaultConfig() mounts every archive next to the executable, and bin/ holds the Fluent skin's too, for the
    // programs that link it: only the harness's files say what this one carries.
    GTEST_SKIP() << "packed build: defaultConfig() mounts every .pak in bin/, imlui_skin_fluent.pak among them";
#else
    std::string exe = "imlui_material_only_tests";
    char* argv[] = {exe.data(), nullptr};
    const EngineConfig cfg = defaultConfig(1, argv);
    EXPECT_TRUE(cfg.resources.exists("imlui:/fonts/Roboto-Regular.ttf"));
    for (const std::string_view file : fluentFiles)
        EXPECT_FALSE(cfg.resources.exists(file)) << file;
#endif
}
