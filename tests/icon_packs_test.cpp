// Icon packs (imlui.theme.icons, imlui.theme.linked_icons): imlui_tests chooses no skins, so it links every pack imlui
// ships, material then fluent. A plain name tries the design's pack first, then the others in their order; a
// qualified one ("fluent:dismiss") its pack alone, a Material name it maps first, then one of its own; switching the
// design switches the glyphs; a name no pack draws is a placeholder box with a warning once per name. Programs that
// link one pack are checked by their own executables (material_only/, fluent_only/).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.icons.fluent.linked;
import imlui.icons.material.linked;
import imlui.lua.errors;
import imlui.resources;
import imlui.theme.icons;
import imlui.theme.linked_icons;
import imlui.theme.theme;
import imlui.widgets.draw;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class IconPacksTest : public ::testing::Test {
protected:
    ~IconPacksTest() override {
        setMissingIconWarnings(false);
        setTheme(Theme{});
        applyPendingTheme();
    }

    void applyTheme(std::string_view code) {
        ASSERT_EQ(m_h.run(code), "");
        ASSERT_TRUE(applyPendingTheme());
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// The default list: every pack imlui ships, in the order they were declared, each entry its module's.
TEST(IconPacksLinked, AProgramThatChoosesNoneLinksEveryPack) {
    const std::span<const LinkedIconPack> packs = linkedIconPacks();
    ASSERT_EQ(packs.size(), 2u);
    EXPECT_EQ(packs[0].name, "material");
    EXPECT_EQ(packs[0].pack, material_icons::linkedIconPack.pack);
    EXPECT_EQ(packs[1].name, "fluent");
    EXPECT_EQ(packs[1].mount, fluent_icons::linkedIconPack.mount);
    const std::vector<std::string> names = iconPackNames();
    ASSERT_GE(names.size(), 2u);
    EXPECT_EQ(names[0], "material");
    EXPECT_EQ(names[1], "fluent");
    // Each pack's files: its font and codepoints, at imlui:/fonts/.
    const auto packages = linkedIconPackPackages();
    ASSERT_EQ(packages.size(), 2u);
    Resources res;
    mountLinkedIconPacks(res);
    EXPECT_TRUE(res.exists("imlui:/fonts/MaterialIconsRound-Regular.otf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/MaterialIconsRound-Regular.codepoints"));
    EXPECT_TRUE(res.exists("imlui:/fonts/FluentSystemIcons-Regular.ttf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/FluentSystemIcons-Regular.codepoints"));
    EXPECT_FALSE(res.exists("imlui:/fonts/Roboto-Regular.ttf"));
}

// A plain name: the design's pack first, then the other packs in their order.
TEST_F(IconPacksTest, APlainNameTriesTheDesignsPackFirst) {
    applyTheme("theme {}");
    EXPECT_EQ(activeIconPack(), "material");
    EXPECT_EQ(iconGlyph("close").pack, "material");
    EXPECT_FALSE(iconGlyph("close").centered);

    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(activeIconPack(), "fluent");
    const IconGlyph close = iconGlyph("close");
    EXPECT_EQ(close.pack, "fluent");
    EXPECT_TRUE(close.centered);
    EXPECT_EQ(close.font, iconPackFont("fluent"));
    EXPECT_EQ(close.code, iconPackCode("fluent", "close"));
    // Fluent's table doesn't map "pets": the next pack, Material Icons.
    EXPECT_EQ(iconGlyph("pets").pack, "material");

    // No pack first: the packs in their order.
    useIconPack("");
    EXPECT_EQ(iconGlyph("close").pack, "material");
    useIconPack("no_such_pack");
    EXPECT_EQ(iconGlyph("close").pack, "material");
    useIconPack("fluent");
    EXPECT_EQ(iconGlyph("close").pack, "fluent");
}

// A pack added at run time comes after the linked ones: a plain name reaches it when they have no glyph for it.
TEST_F(IconPacksTest, AnAddedPackComesAfterTheLinkedOnes) {
    struct Remove {
        ~Remove() { removeIconPack("test_added"); } // the next tests see the linked packs alone
    } remove;
    addIconPack({.name = "test_added",
                 .font = "imlui:/fonts/FluentSystemIcons-Regular.ttf",
                 .codepoints = "imlui:/fonts/FluentSystemIcons-Regular.codepoints",
                 .names = {{"zz_test_only", "dismiss"}, {"close", "add"}},
                 .sizes = {20},
                 .centerInk = true});
    const std::vector<std::string> names = iconPackNames();
    ASSERT_TRUE(std::ranges::contains(names, std::string{"test_added"}));
    EXPECT_GT(std::ranges::find(names, "test_added") - names.begin(), 1);
    applyTheme("theme {}");
    EXPECT_EQ(iconGlyph("zz_test_only").pack, "test_added");
    EXPECT_EQ(iconGlyph("zz_test_only").code, iconPackCode("fluent", "close"));
    EXPECT_EQ(iconGlyph("close").pack, "material"); // the linked packs come first
    useIconPack("test_added");
    EXPECT_EQ(iconGlyph("close").pack, "test_added"); // but the design's pack comes before them
    EXPECT_EQ(iconGlyph("close").code, iconPackCode("fluent", "add"));
    // Removed: gone from the list and from lookups, the linked packs untouched.
    useIconPack("material");
    EXPECT_TRUE(removeIconPack("test_added"));
    EXPECT_EQ(iconPackNames(), (std::vector<std::string>{"material", "fluent"}));
    EXPECT_FALSE(hasIcon("zz_test_only"));
}

// A qualified name: that pack alone, one of its own names first, else a Material name it maps.
TEST_F(IconPacksTest, AQualifiedNameForcesItsPack) {
    applyTheme("theme {}");
    const IconGlyph mapped = iconGlyph("fluent:close"); // a Material name Fluent maps (to "dismiss")
    EXPECT_EQ(mapped.pack, "fluent");
    EXPECT_EQ(mapped.code, iconPackCode("fluent", "close"));
    const IconGlyph own = iconGlyph("fluent:dismiss"); // Fluent's own name
    EXPECT_EQ(own.pack, "fluent");
    EXPECT_EQ(own.code, mapped.code);
    EXPECT_EQ(iconGlyph("fluent:dismiss", 24.0f).code, iconPackCode("fluent", "close", 24.0f));
    EXPECT_NE(iconGlyph("fluent:dismiss", 24.0f).code, own.code);
    EXPECT_TRUE(hasIcon("fluent:dismiss"));
    EXPECT_TRUE(hasIcon("fluent:number_symbol"));
    // A name that is both one of Fluent's own and a Material name it maps elsewhere: its own glyph. Plain, under the
    // Fluent design, the Material name's mapping ("tag" -> number_symbol).
    EXPECT_TRUE(hasIcon("fluent:tag"));
    EXPECT_NE(iconGlyph("fluent:tag").code, iconPackCode("fluent", "tag"));
    EXPECT_EQ(iconGlyph("fluent:number_symbol").code, iconPackCode("fluent", "tag"));
    EXPECT_NE(iconGlyph("fluent:phone").code, iconPackCode("fluent", "phone")); // own phone, not call
    EXPECT_NE(iconGlyph("fluent:calendar_today").code, iconPackCode("fluent", "calendar_today"));
    EXPECT_TRUE(hasIcon("fluent:calendar_today"));

    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(iconGlyph("material:close").pack, "material");
    EXPECT_EQ(iconGlyph("material:home").pack, "material");
    // Not in that pack, no such pack, nothing after the colon: missing, whatever the other packs have.
    EXPECT_FALSE(hasIcon("fluent:pets"));
    EXPECT_TRUE(hasIcon("material:pets"));
    EXPECT_FALSE(hasIcon("nope:home"));
    EXPECT_FALSE(hasIcon("fluent:"));
    EXPECT_FALSE(hasIcon(":home"));
    EXPECT_TRUE(iconGlyph("nope:home").text.empty());
}

// Switching the design switches the glyph a plain name draws, between frames.
TEST_F(IconPacksTest, SwitchingTheSkinSwitchesTheIcons) {
    applyTheme("theme {}");
    const IconGlyph material = iconGlyph("check");
    applyTheme(R"(theme { design = "fluent" })");
    const IconGlyph fluent = iconGlyph("check");
    EXPECT_NE(material.font, fluent.font);
    EXPECT_EQ(material.pack, "material");
    EXPECT_EQ(fluent.pack, "fluent");
    applyTheme("theme {}");
    EXPECT_EQ(iconGlyph("check").font, material.font);
    EXPECT_EQ(iconGlyph("check").code, material.code);
}

// A name no linked pack draws: a placeholder box where the glyph would be, and with the warnings on, one warning per
// name (reportMissingIcon() is true only the first time). A control still lays its icon out (showsIcon()).
TEST(IconPacksMissing, AMissingIconDrawsAPlaceholderAndWarnsOnce) {
    int drawn = -1;
    int empty = -1;
    test::HeadlessFrame h{test::HeadlessFrame::Options{
        .builtins = true, .afterTree = [&] {
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            int before = dl->VtxBuffer.Size;
            md::drawIcon(dl, "", {100.0f, 100.0f}, 24.0f, Color{1, 0, 0, 1});
            empty = dl->VtxBuffer.Size - before;
            before = dl->VtxBuffer.Size;
            md::drawIcon(dl, "zz_no_such_icon", {100.0f, 100.0f}, 24.0f, Color{1, 0, 0, 1});
            drawn = dl->VtxBuffer.Size - before;
        }}};
    EXPECT_FALSE(hasIcon("zz_no_such_icon"));
    EXPECT_TRUE(showsIcon("zz_no_such_icon"));
    EXPECT_FALSE(showsIcon(""));
    setMissingIconWarnings(true);
    // A button with an icon no pack has keeps the icon's room, which the placeholder fills.
    ASSERT_EQ(h.run(R"(
        root = Row { Button { id = "plain", text = "OK" }, Button { id = "missing", text = "OK", icon = "zz_nope" } }
    )"),
              "");
    h.renderFrames("root", 2);
    EXPECT_EQ(empty, 0);
    EXPECT_GT(drawn, 0); // the box
    ASSERT_EQ(h.run(R"(
        local a, b = ui.rectOf("plain"), ui.rectOf("missing")
        assert(a and b, "no rects")
        assert(b.width > a.width, string.format("%g vs %g", b.width, a.width))
    )"),
              "");
    // drawIcon reported both: not again.
    EXPECT_FALSE(reportMissingIcon("zz_no_such_icon"));
    EXPECT_FALSE(reportMissingIcon("zz_nope"));
    EXPECT_TRUE(reportMissingIcon("zz_another_missing"));
    EXPECT_FALSE(reportMissingIcon("zz_another_missing"));
    EXPECT_TRUE(reportMissingIcon("nope:home")); // an unknown pack
    EXPECT_FALSE(reportMissingIcon(""));
    // Turned on again, the names may be reported again; off, none is.
    setMissingIconWarnings(true);
    EXPECT_TRUE(reportMissingIcon("zz_another_missing"));
    setMissingIconWarnings(false);
    EXPECT_FALSE(reportMissingIcon("zz_yet_another"));
    EXPECT_TRUE(luaui::errors().empty());
}

// iconPacks() and hasIcon() in Lua.
TEST_F(IconPacksTest, LuaListsThePacksAndAsksForIcons) {
    luaui::clearErrors();
    EXPECT_EQ(m_h.run(R"(
        local packs = ui.iconPacks()
        assert(packs[1] == "material" and packs[2] == "fluent", table.concat(packs, ", "))
        assert(iconPacks()[1] == "material")
        assert(hasIcon("home") and ui.hasIcon("fluent:dismiss") and hasIcon("material:pets"))
        assert(not hasIcon("zz_nope") and not hasIcon("fluent:pets") and not hasIcon("") and not hasIcon(42))
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}
