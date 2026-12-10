// Icon packs (imlui.theme.icons, imlui.theme.linked_icons): imlui_tests chooses both skins, so it links every pack
// imlui ships, material then fluent. Names are each pack's own. An app's plain name is looked up in the theme's `icons`
// map (a skin's own icons aren't), then in the design's pack, then in the others in their order; a qualified one
// ("fluent:dismiss") is that pack's own glyph only; switching the design switches the glyphs; a name no pack draws is a
// placeholder box with a warning once per name. Programs that link one pack are checked by their own executables
// (material_only/, fluent_only/).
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
import imlui.draw.primitives;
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

// Both skins' packs, in the order they were declared, each entry its module's.
TEST(IconPacksLinked, AProgramWithBothSkinsLinksEveryPack) {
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

// A plain name: the design's pack first, by its own names, then the other packs in their order.
TEST_F(IconPacksTest, APlainNameTriesTheDesignsPackFirst) {
    applyTheme("theme {}");
    EXPECT_EQ(activeIconPack(), "material");
    EXPECT_EQ(iconGlyph("close").pack, "material");
    EXPECT_FALSE(iconGlyph("close").centered);
    EXPECT_EQ(iconGlyph("dismiss").pack, "fluent"); // Fluent's own name: Material Icons has none
    EXPECT_EQ(iconGlyph("home").pack, "material");  // both have it: the design's

    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(activeIconPack(), "fluent");
    const IconGlyph dismiss = iconGlyph("dismiss");
    EXPECT_EQ(dismiss.pack, "fluent");
    EXPECT_TRUE(dismiss.centered);
    EXPECT_EQ(dismiss.font, iconPackFont("fluent"));
    EXPECT_EQ(dismiss.code, iconPackCode("fluent", "dismiss"));
    EXPECT_EQ(iconGlyph("home").pack, "fluent");
    // No translation: Material's "close" is Material Icons' glyph under Fluent too.
    EXPECT_EQ(iconGlyph("close").pack, "material");
    EXPECT_EQ(iconGlyph("pets").pack, "material");

    // No pack first: the packs in their order.
    useIconPack("");
    EXPECT_EQ(iconGlyph("home").pack, "material");
    useIconPack("no_such_pack");
    EXPECT_EQ(iconGlyph("home").pack, "material");
    useIconPack("fluent");
    EXPECT_EQ(iconGlyph("home").pack, "fluent");
}

// A pack added at run time comes after the linked ones: a plain name reaches it when they have no glyph for it.
TEST_F(IconPacksTest, AnAddedPackComesAfterTheLinkedOnes) {
    struct Remove {
        ~Remove() { removeIconPack("test_added"); } // the next tests see the linked packs alone
    } remove;
    // Fluent's font and codepoints again, under another name: its names are its own, Fluent's.
    addIconPack({.name = "test_added",
                 .font = "imlui:/fonts/FluentSystemIcons-Regular.ttf",
                 .codepoints = "imlui:/fonts/FluentSystemIcons-Regular.codepoints",
                 .sizes = {20},
                 .centerInk = true});
    const std::vector<std::string> names = iconPackNames();
    ASSERT_TRUE(std::ranges::contains(names, std::string{"test_added"}));
    EXPECT_GT(std::ranges::find(names, "test_added") - names.begin(), 1);
    applyTheme("theme {}");
    EXPECT_EQ(iconGlyph("dismiss").pack, "fluent"); // the linked packs come first
    useIconPack("test_added");
    EXPECT_EQ(iconGlyph("dismiss").pack, "test_added"); // but the design's pack comes before them
    EXPECT_EQ(iconGlyph("dismiss").code, iconPackCode("fluent", "dismiss", 20.0f));
    // Removed: gone from the list and from lookups, the linked packs untouched.
    useIconPack("material");
    EXPECT_TRUE(removeIconPack("test_added"));
    EXPECT_EQ(iconPackNames(), (std::vector<std::string>{"material", "fluent"}));
    EXPECT_FALSE(hasIcon("test_added:dismiss"));
}

// A qualified name: that pack's own glyph, nothing else.
TEST_F(IconPacksTest, AQualifiedNameIsThatPacksOwnGlyph) {
    applyTheme("theme {}");
    const IconGlyph dismiss = iconGlyph("fluent:dismiss");
    EXPECT_EQ(dismiss.pack, "fluent");
    EXPECT_EQ(dismiss.code, iconPackCode("fluent", "dismiss"));
    EXPECT_EQ(iconGlyph("fluent:dismiss", 24.0f).code, iconPackCode("fluent", "dismiss", 24.0f));
    EXPECT_NE(iconGlyph("fluent:dismiss", 24.0f).code, dismiss.code);
    EXPECT_TRUE(hasIcon("fluent:tag"));
    EXPECT_TRUE(hasIcon("fluent:number_symbol"));
    EXPECT_FALSE(hasIcon("fluent:close")); // Material's name: Fluent has none
    EXPECT_FALSE(hasIcon("fluent:pets"));

    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(iconGlyph("material:close").pack, "material");
    EXPECT_EQ(iconGlyph("material:home").pack, "material");
    EXPECT_TRUE(hasIcon("material:pets"));
    EXPECT_FALSE(hasIcon("material:dismiss"));
    // No such pack, nothing after the colon or before it: missing, whatever the other packs have.
    EXPECT_FALSE(hasIcon("nope:home"));
    EXPECT_FALSE(hasIcon("fluent:"));
    EXPECT_FALSE(hasIcon(":home"));
    EXPECT_TRUE(iconGlyph("nope:home").text.empty());
}

// The theme's `icons` map comes first for an app's names (appIcon()): an alias draws its target, plain (the design's
// pack, then the others) or qualified; a name it doesn't list resolves as usual; a target isn't looked up in the map
// again. iconGlyph(), what a skin's own icons resolve with, doesn't use the map.
TEST_F(IconPacksTest, TheThemesIconsMapComesFirst) {
    applyTheme(R"(theme { design = "fluent", icons = { close = "dismiss", back = "material:arrow_back",
                                                       home = "fluent:home", loop = "close" } })");
    const auto app = [](std::string_view name) { return iconGlyph(appIcon(name)); };
    EXPECT_EQ(iconAlias("close"), "dismiss");
    EXPECT_EQ(appIcon("close"), "dismiss");
    EXPECT_EQ(app("close").pack, "fluent");
    EXPECT_EQ(app("close").code, iconPackCode("fluent", "dismiss"));
    EXPECT_EQ(app("back").pack, "material");
    EXPECT_EQ(app("back").code, iconPackCode("material", "arrow_back"));
    EXPECT_EQ(app("home").pack, "fluent");
    EXPECT_EQ(app("loop").pack, "material");            // "close" itself: Material Icons', not the alias
    EXPECT_EQ(app("pets").pack, "material");            // not in the map
    EXPECT_EQ(appIcon("fluent:close"), "fluent:close"); // a qualified name isn't looked up in the map
    EXPECT_EQ(app("fluent:close").font, nullptr);
    EXPECT_EQ(iconGlyph("close").pack, "material"); // without the map: Fluent's pack has no "close"
    EXPECT_EQ(iconGlyph("back").font, nullptr);
    EXPECT_TRUE(hasIcon("back"));
    EXPECT_EQ(m_h.run(R"(assert(hasIcon("back") and ui.hasIcon("close")))"), "");
    // A theme without the map has none.
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_TRUE(iconAlias("close").empty());
    EXPECT_EQ(appIcon("close"), "close");
    EXPECT_FALSE(hasIcon("back"));
    EXPECT_TRUE(luaui::errors().empty());
}

// The map is the app's: it changes the icons an app names (an Icon, a Button's `icon`), never the ones a skin draws
// for its controls. Under Material, aliasing "check" and "close" leaves the checkbox's check and a chip's close as
// Material Icons' own glyphs, while an Icon { "check" } draws the alias.
TEST_F(IconPacksTest, TheIconsMapLeavesTheControlsIconsAlone) {
    applyTheme(R"(theme { design = "material", icons = { check = "fluent:dismiss", close = "dismiss" } })");
    std::vector<std::string> drawn;
    setIconDrawRecorder([&](std::string_view name) { drawn.emplace_back(name); });
    ASSERT_EQ(m_h.run(R"(root = Column {
        Checkbox { text = "A", checked = true },
        Chip { text = "B", dismissible = true },
    })"),
              "");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(std::ranges::contains(drawn, std::string{"check"}));
    EXPECT_TRUE(std::ranges::contains(drawn, std::string{"close"}));
    for (const std::string& name : drawn) {
        const IconGlyph g = iconGlyph(name);
        EXPECT_EQ(g.pack, "material") << name;
        EXPECT_EQ(g.code, iconPackCode("material", name)) << name;
    }
    drawn.clear();
    ASSERT_EQ(m_h.run(R"(root = Row { Icon { "check" }, Button { text = "C", icon = "close" } })"), "");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(std::ranges::contains(drawn, std::string{"fluent:dismiss"}));
    EXPECT_TRUE(std::ranges::contains(drawn, std::string{"dismiss"}));
    EXPECT_FALSE(std::ranges::contains(drawn, std::string{"check"}));
    setIconDrawRecorder({});
    EXPECT_TRUE(luaui::errors().empty());
}

// A themeState's `icons` change takes effect like its other fields.
TEST_F(IconPacksTest, AThemeStatesIconsMapFollowsItsChanges) {
    ASSERT_EQ(m_h.run(R"(
        t = themeState { design = "material", icons = { back = "arrow_back" } }
        root = Row {}
    )"),
              "");
    m_h.renderFrames("root", 2);
    applyPendingTheme();
    EXPECT_EQ(iconAlias("back"), "arrow_back");
    ASSERT_EQ(m_h.run(R"(t.icons = { back = "fluent:arrow_left" })"), "");
    m_h.renderFrames("root", 2);
    applyPendingTheme();
    EXPECT_EQ(iconAlias("back"), "fluent:arrow_left");
    EXPECT_EQ(iconGlyph(appIcon("back")).pack, "fluent");
    EXPECT_TRUE(luaui::errors().empty());
}

// The map is checked like the theme's other sections: a table of plain names to icon names.
TEST_F(IconPacksTest, TheIconsMapIsChecked) {
    const auto errorsOf = [this](std::string_view code) {
        luaui::clearErrors();
        EXPECT_EQ(m_h.run(code), "");
        std::string all;
        for (const std::string& e : luaui::errors())
            all += e + "\n";
        luaui::clearErrors();
        return all;
    };
    EXPECT_NE(errorsOf(R"(theme { icons = "dismiss" })").find("theme.icons: expected a table"), std::string::npos);
    EXPECT_NE(errorsOf(R"(theme { icons = { "dismiss" } })").find("theme.icons: keys must be icon names"),
              std::string::npos);
    EXPECT_NE(errorsOf(R"(theme { icons = { close = 42 } })").find("theme.icons.close: expected an icon name"),
              std::string::npos);
    EXPECT_NE(errorsOf(R"(theme { icons = { close = "" } })").find("theme.icons.close: '' isn't an icon name"),
              std::string::npos);
    EXPECT_NE(errorsOf(R"(theme { icons = { close = "fluent:" } })").find("isn't an icon name"), std::string::npos);
    EXPECT_NE(errorsOf(R"(theme { icons = { ["fluent:x"] = "dismiss" } })").find("isn't a plain icon name"),
              std::string::npos);
    // The good entries are kept.
    errorsOf(R"(theme { icons = { close = 42, back = "arrow_back" } })");
    applyPendingTheme();
    EXPECT_EQ(iconAlias("back"), "arrow_back");
    EXPECT_TRUE(iconAlias("close").empty());
}

// Switching the design switches the glyph a plain name draws, between frames.
TEST_F(IconPacksTest, SwitchingTheSkinSwitchesTheIcons) {
    applyTheme("theme {}");
    const IconGlyph material = iconGlyph("home");
    applyTheme(R"(theme { design = "fluent" })");
    const IconGlyph fluent = iconGlyph("home");
    EXPECT_NE(material.font, fluent.font);
    EXPECT_EQ(material.pack, "material");
    EXPECT_EQ(fluent.pack, "fluent");
    applyTheme("theme {}");
    EXPECT_EQ(iconGlyph("home").font, material.font);
    EXPECT_EQ(iconGlyph("home").code, material.code);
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
            draw::drawIcon(dl, "", {100.0f, 100.0f}, 24.0f, Color{1, 0, 0, 1});
            empty = dl->VtxBuffer.Size - before;
            before = dl->VtxBuffer.Size;
            draw::drawIcon(dl, "zz_no_such_icon", {100.0f, 100.0f}, 24.0f, Color{1, 0, 0, 1});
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
        assert(hasIcon("home") and ui.hasIcon("fluent:dismiss") and hasIcon("dismiss") and hasIcon("material:pets"))
        assert(not hasIcon("zz_nope") and not hasIcon("fluent:pets") and not hasIcon("") and not hasIcon(42))
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}
