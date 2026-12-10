// The skins a program links (imlui.skin.linked, cmake/ImluiSkins.cmake). imlui_tests chooses both skins imlui ships,
// Material first (imlui_set_skins(imlui_tests material fluent)): each registered before main() with its design,
// their files mounted next to the library's, both listed by ui.skins(), and Material the default design. Programs
// that choose Material only and Fluent only are checked by their own executables (material_only/, fluent_only/).
#include <gtest/gtest.h>

import std;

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
    EXPECT_FALSE(res.exists("imlui:/fonts/FluentSystemIcons-Regular.ttf")); // its icon pack's (icon_packs_test.cpp)

    test::HeadlessFrame h{test::HeadlessFrame::Options{.embedded = true}};
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_TRUE(h.resources().exists("imlui:/fonts/Selawik-Regular.ttf"));
}

// ui.skins(): the registered names, sorted, as skinNames(); a Lua settings page builds its choices from it.
TEST(LinkedSkinsTest, LuaListsTheSkins) {
    test::HeadlessFrame h;
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        local names = ui.skins()
        local seen = {}
        for i, name in ipairs(names) do
            seen[name] = true
            assert(i == 1 or names[i - 1] < name, "not sorted: " .. table.concat(names, ", "))
        end
        assert(seen.material and seen.fluent, table.concat(names, ", "))
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}
