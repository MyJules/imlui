// The Fluent design's bundled fonts: under design "fluent" the type scale draws with Selawik (Regular and Semibold)
// and Fluent 2's type ramp, and the icons with its pack, Fluent UI System Icons, by Fluent's own names (the nearest
// of its 16, 20 and 24px designs), the other names drawing with the next linked pack (Material Icons: the tests link
// every pack). A theme's own faces win, and Material never
// uses them. Selawik's companions (Noto Sans) draw the languages it lacks.
// Plus the system font names (`system:/fonts/...`) a theme may still use.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.data;
import imlui.theme.font_check;
import imlui.theme.font_library;
import imlui.theme.glyph_boxes;
import imlui.theme.icons;
import imlui.theme.system_fonts;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.skin.base;
import imlui.skin.fluent.design;
import imlui.skin.registry;
import imlui.theme.icon_pack;
import imlui.skin.material.design;
import imlui.test.headless_frame;
import imlui.skin.material;

using namespace imlui;

namespace {

class FluentFontsTest : public ::testing::Test {
protected:
    ~FluentFontsTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST(SystemFonts, NamesAreFilesOfTheFontFolder) {
    EXPECT_TRUE(isSystemFont("system:/fonts/x.ttf"));
    EXPECT_FALSE(isSystemFont("app:/fonts/x.ttf"));
    EXPECT_FALSE(systemFont("").has_value());
    EXPECT_FALSE(systemFont("../win.ini").has_value());
    EXPECT_FALSE(systemFont("sub/x.ttf").has_value());
    EXPECT_FALSE(systemFont("no-such-font-here.ttf").has_value());
    EXPECT_FALSE(readSystemFont("app:/fonts/Roboto-Regular.ttf").has_value());
}

// Selawik's file gives "…" and "„" the box of one of their parts; ImGui draws no more of a glyph than its box.
TEST_F(FluentFontsTest, GlyphsMadeOfOthersAreDrawnWhole) {
    applyTheme(R"(ui.theme { design = "fluent" })");
    for (ImFont* face : {regularFace(), mediumFace()}) {
        ASSERT_NE(face, nullptr);
        ImFontBaked* baked = face->GetFontBaked(64.0f);
        const auto width = [&](ImWchar c) {
            const ImFontGlyph* g = baked->FindGlyph(c);
            return g->X1 - g->X0;
        };
        const float dot = width('.'), dots = width(0x2026);
        EXPECT_GT(dots, 3.0f * dot);
        EXPECT_NEAR(width(0x201E), width(0x201D), 0.15f * width(0x201D)); // „ as wide as ”
    }
}

TEST(GlyphBoxes, OnlyAFontWithWrongBoxesIsCopied) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    const auto read = [&](std::string_view name) { return h.resources().read(name).value(); };
    for (std::string_view name : {"imlui:/fonts/Selawik-Regular.ttf", "imlui:/fonts/Selawik-Semibold.ttf"}) {
        const ResourceData original = read(name);
        const auto whole = withWholeBoxes(original.bytes());
        ASSERT_TRUE(whole.has_value()) << name;
        EXPECT_EQ(whole->size(), original.size());
        EXPECT_FALSE(checkFont(*whole).has_value()) << name;
        EXPECT_FALSE(withWholeBoxes(*whole).has_value()) << name; // nothing left to correct
    }
    for (std::string_view name : {"imlui:/fonts/Roboto-Regular.ttf", "imlui:/fonts/Roboto-Medium.ttf",
                                  "imlui:/fonts/NotoSans-Regular.ttf", "imlui:/fonts/NotoSans-Semibold.ttf"})
        EXPECT_FALSE(withWholeBoxes(read(name).bytes()).has_value()) << name;
}

// Of two tables with one tag, the first is the font's, as for checkFont() and stb_truetype: a second one, unchecked,
// doesn't decide where the boxes are written.
TEST(GlyphBoxes, ASecondTableOfTheSameNameIsIgnored) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    const ResourceData data = h.resources().read("imlui:/fonts/Selawik-Regular.ttf").value();
    const std::vector<std::byte> font{data.bytes().begin(), data.bytes().end()};
    const std::vector<std::byte> whole = withWholeBoxes(font).value();
    const auto tagAt = [&](std::string_view tag) {
        for (std::size_t at = 12;; at += 16)
            if (std::ranges::equal(std::span{font}.subspan(at, 4), std::as_bytes(std::span{tag}))) return at;
    };
    const std::size_t spare = tagAt("post"), cmap = tagAt("cmap");
    for (std::string_view tag : {"loca", "glyf", "head"}) {
        ASSERT_LT(tagAt(tag), spare);
        const auto withSecond = [&](std::vector<std::byte> bytes) { // `tag` again, over the bytes of `cmap`
            std::ranges::copy(std::as_bytes(std::span{tag}), bytes.begin() + static_cast<std::ptrdiff_t>(spare));
            std::ranges::copy(std::span{font}.subspan(cmap + 4, 12),
                              bytes.begin() + static_cast<std::ptrdiff_t>(spare + 4));
            return bytes;
        };
        EXPECT_EQ(withWholeBoxes(withSecond(font)), withSecond(whole)) << tag;
    }
}

// Cut short anywhere, or with any byte of its tables wrong, a font is read inside its bytes (the ASan build checks).
TEST(GlyphBoxes, DamagedFontsAreReadInsideTheirBytes) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    const ResourceData data = h.resources().read("imlui:/fonts/Selawik-Regular.ttf").value();
    const std::vector<std::byte> font{data.bytes().begin(), data.bytes().end()};
    for (std::size_t size = 0; size < font.size(); size += size < 400 ? 1 : 97) {
        const std::vector<std::byte> cut{font.begin(), font.begin() + static_cast<std::ptrdiff_t>(size)};
        (void)withWholeBoxes(cut);
    }
    for (std::size_t at = 0; at < font.size(); at += at < 400 ? 1 : 211) {
        std::vector<std::byte> wrong = font;
        wrong[at] = std::byte{0xFF};
        (void)withWholeBoxes(wrong);
    }
}

TEST_F(FluentFontsTest, MaterialKeepsTheThemesFonts) {
    Theme t;
    t.fonts.regular = "app:/fonts/Mine.ttf";
    // The theme's face, and Material's own (Roboto, in its skin's files) for the one it leaves unset.
    EXPECT_EQ(designFonts(t).regular, "app:/fonts/Mine.ttf");
    EXPECT_EQ(designFonts(t).medium, material::mediumFont);
    EXPECT_EQ(designFonts(Theme{}).regular, material::regularFont);
    EXPECT_EQ(designFonts(Theme{}).medium, material::mediumFont);
    applyTheme("theme {}");
    EXPECT_EQ(activeIconPack(), "material");
    EXPECT_EQ(iconGlyph("home").pack, "material");
    EXPECT_FALSE(iconGlyph("home").centered);
    EXPECT_EQ(typeScale(), material::typeScale());
}

TEST_F(FluentFontsTest, FluentDrawsWithSelawik) {
    // The atlas font of each Selawik face, as a Material theme that names them loads it (the library keeps one atlas
    // font per resource name).
    applyTheme(R"(theme { fonts = { regular = "imlui:/fonts/Selawik-Regular.ttf",
                                    medium = "imlui:/fonts/Selawik-Semibold.ttf" } })");
    EXPECT_TRUE(luaui::errors().empty());
    ImFont* selawik = regularFace();
    ImFont* selawikSemibold = mediumFace();
    applyTheme("theme {}");
    ImFont* roboto = regularFace();
    ImFont* robotoMedium = mediumFace();
    ASSERT_NE(roboto, nullptr);
    ASSERT_NE(selawik, nullptr);
    EXPECT_NE(selawik, roboto);
    EXPECT_NE(selawikSemibold, selawik);

    Theme fluentTheme;
    fluentTheme.design = "fluent";
    const FontSet set = designFonts(fluentTheme);
    EXPECT_EQ(set.regular, "imlui:/fonts/Selawik-Regular.ttf");
    EXPECT_EQ(set.medium, "imlui:/fonts/Selawik-Semibold.ttf");

    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(regularFace(), selawik);
    EXPECT_EQ(mediumFace(), selawikSemibold);
    // Fluent 2's type ramp: subtitle1 20 for titleLarge, body1 14, caption1 12, caption2Strong 10.
    EXPECT_EQ(typeScale(), fluent::typeScale());
    EXPECT_FLOAT_EQ(fontSize(TextStyle::TitleLarge), 20.0f);
    EXPECT_FLOAT_EQ(fontSize(TextStyle::BodyMedium), 14.0f);
    EXPECT_FLOAT_EQ(fontSize(TextStyle::BodySmall), 12.0f);
    EXPECT_FLOAT_EQ(fontSize(TextStyle::LabelSmall), 10.0f);
    EXPECT_EQ(textStyleInfo(TextStyle::HeadlineSmall).weight, Weight::Medium);
    EXPECT_FLOAT_EQ(textStyleInfo(TextStyle::TitleLarge, material::typeScale()).size, 22.0f);
    // A frame draws with them without errors.
    run(R"(root = Column { Button { "OK", icon = "home" }, Text { "Text" }, Icon { "settings" } })");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(luaui::errors().empty());

    // The theme's own face wins; the other one stays Selawik.
    applyTheme(R"(theme { design = "fluent", fonts = { regular = "imlui:/fonts/Roboto-Regular.ttf" } })");
    EXPECT_EQ(regularFace(), roboto);
    EXPECT_EQ(mediumFace(), selawikSemibold);

    // Back to Material: Roboto, Material's type scale and Material Icons again.
    applyTheme("theme {}");
    EXPECT_EQ(regularFace(), roboto);
    EXPECT_EQ(mediumFace(), robotoMedium);
    EXPECT_EQ(typeScale(), material::typeScale());
    EXPECT_FLOAT_EQ(fontSize(TextStyle::TitleLarge), 22.0f);
    EXPECT_EQ(activeIconPack(), "material");
}

// Selawik has Latin alone: its companions, merged into each weight, draw the other languages.
TEST_F(FluentFontsTest, FluentDrawsOtherLanguages) {
    const auto width = [](ImFont* face, const char* text) {
        return face->CalcTextSizeA(100.0f, 3.4e38f, 0.0f, text, text + std::string_view{text}.size()).x;
    };
    applyTheme(R"(theme { design = "fluent" })");
    ImFont* regular = regularFace();
    ImFont* medium = mediumFace();
    ASSERT_NE(regular, nullptr);
    ASSERT_NE(medium, nullptr);
    // Ukrainian, Russian, Serbian, Kazakh, Greek, Vietnamese, Romanian, African Latin, and the hryvnia, ruble and
    // numero signs; the letter apostrophes of Ukrainian and Uzbek.
    for (const char32_t c : std::u32string_view{U"ІіЇїЄєҐґʼʻЩщЁёЫыЂђЉљӘәҚқΑαΩωΆάςẠạẾếỰựȘșȚțƁɓ₴₽№"}) {
        EXPECT_TRUE(regular->IsGlyphInFont(static_cast<ImWchar>(c))) << std::hex << static_cast<std::uint32_t>(c);
        EXPECT_TRUE(medium->IsGlyphInFont(static_cast<ImWchar>(c))) << std::hex << static_cast<std::uint32_t>(c);
    }
    // Each weight from a companion of its own weight.
    const float companionWidth = width(regular, "Привіт");
    EXPECT_GT(width(medium, "Привіт"), companionWidth + 1.0f);

    // A theme's own fallback goes before the companion, which still draws what the fallback lacks.
    applyTheme(R"(theme { design = "fluent", fonts = { fallback = "imlui:/fonts/Roboto-Regular.ttf" } })");
    ImFont* withFallback = regularFace();
    ASSERT_NE(withFallback, nullptr);
    const float latin = width(withFallback, "WWWWmmmm"), cyrillic = width(withFallback, "Привіт");
    EXPECT_TRUE(luaui::errors().empty());
    applyTheme("theme {}");
    EXPECT_NEAR(width(regularFace(), "Привіт"), cyrillic, 0.5f);
    EXPECT_GT(std::abs(width(regularFace(), "WWWWmmmm") - latin), 0.5f);
    EXPECT_GT(std::abs(companionWidth - cyrillic), 0.5f);
}

// Both designs draw the arrows of Inter, all of them from it, in each weight: the keys' names (↑↓←→) look alike.
TEST_F(FluentFontsTest, BothDesignsDrawTheArrows) {
    for (const char* theme : {"theme {}", R"(theme { design = "fluent" })"}) {
        applyTheme(theme);
        for (ImFont* face : {regularFace(), mediumFace()}) {
            ASSERT_NE(face, nullptr);
            ImFontBaked* baked = face->GetFontBaked(64.0f);
            for (const char32_t c : std::u32string_view{U"←↑→↓↔↕↖↗↘↙↩↪↰↱↳↴↵↺↻⇐⇒⇔⇞⇟⇤⇥⇧⇪"})
                EXPECT_TRUE(face->IsGlyphInFont(static_cast<ImWchar>(c)))
                    << theme << ' ' << std::hex << static_cast<std::uint32_t>(c);
            const auto box = [&](ImWchar c) {
                const ImFontGlyph* g = baked->FindGlyph(c);
                return ImVec2{g->X1 - g->X0, g->Y1 - g->Y0};
            };
            const ImVec2 left = box(0x2190), right = box(0x2192), up = box(0x2191), down = box(0x2193);
            EXPECT_NEAR(left.x, right.x, 1.0f) << theme;
            EXPECT_NEAR(up.y, down.y, 1.0f) << theme;
            EXPECT_NEAR(up.x, right.y, 2.5f) << theme; // Roboto's own up is half as wide
        }
    }
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentFontsTest, FluentDrawsFluentSystemIcons) {
    applyTheme(R"(theme { design = "fluent" })");
    ASSERT_NE(iconPackFont("fluent"), nullptr);
    // A mapped name draws the Fluent glyph, at the design size nearest the pixels drawn.
    const IconGlyph home = iconGlyph("home");
    EXPECT_TRUE(home.centered);
    EXPECT_EQ(home.pack, "fluent");
    EXPECT_EQ(home.font, iconPackFont("fluent"));
    EXPECT_EQ(home.code, iconPackCode("fluent", "home"));
    EXPECT_TRUE(iconPackFont("fluent")->IsGlyphInFont(static_cast<ImWchar>(home.code)));
    const unsigned small = iconPackCode("fluent", "home", 16.0f), medium = iconPackCode("fluent", "home", 20.0f),
                   large = iconPackCode("fluent", "home", 24.0f);
    EXPECT_NE(small, medium);
    EXPECT_NE(medium, large);
    EXPECT_EQ(iconPackCode("fluent", "home", 12.0f), small);
    EXPECT_EQ(iconPackCode("fluent", "home", 48.0f), large);
    EXPECT_EQ(iconGlyph("home", 24.0f).code, large);
    // Names are each pack's own: Fluent's "dismiss" is Fluent's, Material's "close" stays Material's.
    EXPECT_EQ(iconGlyph("dismiss").pack, "fluent");
    EXPECT_EQ(iconGlyph("close").pack, "material");
    // A name only Material Icons has draws from it.
    const IconGlyph pets = iconGlyph("pets");
    EXPECT_FALSE(pets.centered);
    EXPECT_EQ(pets.pack, "material");
    EXPECT_EQ(pets.font, iconPackFont("material"));
    EXPECT_FALSE(pets.text.empty());
    EXPECT_TRUE(luaui::errors().empty());
}

// Every name the Fluent skin draws (Skin::iconNames()) has a design at each of the pack's sizes, read from its codes
// table itself ("<name>_<px>"): iconPackCode() takes the next nearest size for a missing one. The skin test kit only
// notes such a gap (a skin may live with one); here the known ones are listed, and one that gets a design fails until
// it's dropped from the list.
TEST_F(FluentFontsTest, TheSkinsIconsHaveEveryDesignSize) {
    applyTheme(R"(theme { design = "fluent" })");
    const IconPack* pack = findIconPack("fluent");
    ASSERT_NE(pack, nullptr);
    ASSERT_FALSE(pack->sizes.empty());
    std::set<std::string, std::less<>> codes;
    {
        const std::optional<std::string> table = m_h.resources().readText(pack->codepoints);
        ASSERT_TRUE(table) << pack->codepoints;
        std::istringstream in{*table};
        std::string key, hex;
        while (in >> key >> hex)
            codes.insert(key);
    }
    // Fluent UI System Icons has no 16px image_off (at the pinned commit, only 20, 24, 28, 32 and 48): a broken image
    // drawn small (Fluent's brokenImage(), in a tiny Image) takes the 20px design scaled down.
    const std::set<std::string, std::less<>> noDesign{"image_off_16"};
    for (const std::string_view name : skin().iconNames())
        for (const int px : pack->sizes) {
            const std::string key = std::format("{}_{}", name, px);
            if (noDesign.contains(key))
                EXPECT_FALSE(codes.contains(key)) << key << " has a design now: drop it from noDesign";
            else
                EXPECT_TRUE(codes.contains(key)) << key << " isn't in the codes table";
        }
}

// The bundled subset has the icons the Fluent skin draws and a set of common ones, by Fluent's own names, at every
// design size.
TEST_F(FluentFontsTest, BundlesTheCommonFluentIcons) {
    applyTheme(R"(theme { design = "fluent" })");
    ASSERT_NE(iconPackFont("fluent"), nullptr);
    for (const char* name : {"add",
                             "checkmark",
                             "dismiss",
                             "chevron_down",
                             "chevron_up",
                             "chevron_left",
                             "chevron_right",
                             "home",
                             "search",
                             "settings",
                             "navigation",
                             "delete",
                             "edit",
                             "info",
                             "warning",
                             "error_circle",
                             "heart",
                             "star",
                             "person",
                             "folder",
                             "mail",
                             "calendar_ltr",
                             "eye",
                             "copy",
                             "arrow_left",
                             "arrow_right",
                             "more_vertical",
                             "more_horizontal",
                             "arrow_clockwise",
                             "arrow_download",
                             "arrow_upload",
                             "share",
                             "lock_closed",
                             "alert",
                             "question_circle",
                             "image_off",
                             "mic",
                             "mic_off"})
        for (const float px : {16.0f, 20.0f, 24.0f}) {
            const unsigned code = iconPackCode("fluent", name, px);
            EXPECT_NE(code, 0u) << name << " " << px;
            EXPECT_TRUE(iconPackFont("fluent")->IsGlyphInFont(static_cast<ImWchar>(code))) << name << " " << px;
            EXPECT_TRUE(hasIcon(std::string{"fluent:"} + name)) << name;
        }
    EXPECT_EQ(iconPackCode("fluent", "pets"), 0u);
    EXPECT_EQ(iconPackCode("fluent", "close"), 0u); // Material's name: no translation
    EXPECT_EQ(iconPackCode("fluent", ""), 0u);
    EXPECT_EQ(iconPackCode("fluent", "zzz"), 0u);
}
