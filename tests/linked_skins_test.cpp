// The skins a program links (imlui.skin.linked, cmake/ImluiSkins.cmake). imlui_tests chooses both skins imlui ships,
// Material first (imlui_set_skins(imlui_tests material fluent)): each registered before main() with its design,
// their files mounted next to the library's, both listed by ui.designs(), and Material the default design. Programs
// that choose Material only and Fluent only are checked by their own executables (material_only/, fluent_only/).
#include <gtest/gtest.h>

import std;

import imlui.lua.design_table;
import imlui.lua.errors;
import imlui.resources;
import imlui.skin.fluent;
import imlui.skin.linked;
import imlui.skin.material.linked;
import imlui.skin.registry;
import imlui.test.headless_frame;
import imlui.theme.theme;
import imlui.skin.material;

using namespace imlui;

// The generated list, in the order the build named them: Material's entry and Fluent's, each naming its design and its
// functions (its files' packages and mount included). The first is the default design.
TEST(LinkedSkinsTest, AProgramLinksTheSkinsItNames) {
    const std::span<const LinkedSkin> skins = linkedSkins();
    ASSERT_EQ(skins.size(), 2u);
    EXPECT_EQ(skins[0].name, "material");
    EXPECT_EQ(skins[0].add, material::linkedSkin.add);
    EXPECT_EQ(skins[0].packages, material::linkedSkin.packages);
    EXPECT_EQ(skins[0].mount, material::linkedSkin.mount);
    EXPECT_EQ(skins[1].name, "fluent");
    EXPECT_EQ(skins[1].add, fluent::linkedSkin.add);
    EXPECT_EQ(skins[1].packages, fluent::linkedSkin.packages);
    EXPECT_EQ(skins[1].mount, fluent::linkedSkin.mount);
    EXPECT_EQ(defaultDesign(), "material");
    // Both chosen: neither is only another's base.
    EXPECT_TRUE(linkedBaseSkins().empty());
}

// Registered by the registry before any test ran (at static initialization), with its design.
TEST(LinkedSkinsTest, ALinkedSkinIsRegisteredWithItsDesign) {
    EXPECT_TRUE(hasSkin("fluent"));
    EXPECT_TRUE(hasDesign("fluent"));
    EXPECT_TRUE(std::ranges::contains(skinNames(), std::string{"fluent"}));
    EXPECT_TRUE(std::ranges::contains(skinNames(), std::string{"material"}));
}

// Its files: what the linked skins' packages hold, which defaultConfig() and the test harnesses mount with the
// library's own.
TEST(LinkedSkinsTest, ItsFilesAreMountedWithTheLibrarys) {
    const auto packages = linkedSkinPackages();
    ASSERT_EQ(packages.size(), 2u); // Material's fonts, Fluent's
    EXPECT_EQ(packages[0].mountPoint, "imlui:/fonts/");
    EXPECT_EQ(packages[1].mountPoint, "imlui:/fonts/");
    Resources res;
    mountLinkedSkins(res);
    EXPECT_TRUE(res.exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/Roboto-Medium.ttf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/Selawik-Regular.ttf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/Selawik-Semibold.ttf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/NotoSans-Regular.ttf")); // the letters Selawik lacks
    EXPECT_TRUE(res.exists("imlui:/fonts/NotoSans-Semibold.ttf"));
    EXPECT_FALSE(res.exists("imlui:/fonts/FluentSystemIcons-Regular.ttf")); // its icon pack's (icon_packs_test.cpp)

    test::HeadlessFrame h{test::HeadlessFrame::Options{.embedded = true}};
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Selawik-Regular.ttf"));
}

// ui.designs(): the registered names, sorted, the skins (no `base`) as skinNames(); a Lua settings page builds its
// choices from it. The skins are only listed there: there is no skins().
TEST(LinkedSkinsTest, LuaListsTheSkins) {
    test::HeadlessFrame h;
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        local list = ui.designs()
        local seen = {}
        for i, d in ipairs(list) do
            if d.base == nil then seen[d.name] = true end
            assert(i == 1 or list[i - 1].name < d.name, "not sorted")
        end
        assert(seen.material and seen.fluent)
        assert(ui.skins == nil)
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

// designs() lists every name a theme accepts, the Lua designs built on the skins included; a skin has no `base`.
TEST(LinkedSkinsTest, DesignsListsTheSkinsAndTheDesigns) {
    test::HeadlessFrame h;
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        registerDesign("night", { base = "fluent", label = "Night", dark = true })
        local skinsSeen, designsSeen = {}, {}
        for _, d in ipairs(designs()) do
            designsSeen[d.name] = d
            if d.base == nil then skinsSeen[d.name] = true end
        end
        assert(skinsSeen.material and skinsSeen.fluent and not skinsSeen.night)
        assert(designsSeen.material.skin == "material" and designsSeen.material.base == nil)
        assert(designsSeen.fluent.skin == "fluent" and designsSeen.fluent.label == "Fluent")
        assert(designsSeen.night.skin == "fluent" and designsSeen.night.base == "fluent")
        assert(designsSeen.night.label == "Night")
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(skinNames(), (std::vector<std::string>{"fluent", "material"}));
    EXPECT_EQ(designNames().size(), 3u);
    luaui::clearLuaDesigns();
    EXPECT_EQ(designNames().size(), 2u);
    EXPECT_FALSE(skinOf("night"));
}
