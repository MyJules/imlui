// The add-on skins a program links (imlui.skin.linked, cmake/ImluiSkins.cmake). imlui_tests chooses none, so it links
// imlui_skins_default, every skin imlui ships: Fluent, registered before main() with its design, its files mounted
// next to the library's, and listed by ui.skins(). A program that chooses Material only is checked by its own
// executable (material_only/material_only_test.cpp).
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.resources;
import imlui.skin.fluent;
import imlui.skin.linked;
import imlui.skin.registry;
import imlui.test.headless_frame;
import imlui.theme.theme;

using namespace imlui;

// The default list: Fluent's entry, which names its design and its functions.
TEST(LinkedSkinsTest, AProgramThatChoosesNoneLinksEverySkinImluiShips) {
    const std::span<const LinkedSkin> skins = linkedSkins();
    ASSERT_EQ(skins.size(), 1u);
    EXPECT_EQ(skins[0].name, "fluent");
    EXPECT_EQ(skins[0].add, fluent::linkedSkin.add);
    EXPECT_EQ(skins[0].packages, fluent::linkedSkin.packages);
    EXPECT_EQ(skins[0].mount, fluent::linkedSkin.mount);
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
    ASSERT_EQ(packages.size(), 1u);
    EXPECT_EQ(packages[0].mountPoint, "imlui:/fonts/");
    Resources res;
    mountLinkedSkins(res);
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
