// The twemoji feature (FEATURES twemoji): in its own program (imlui_add_feature_tests), Twemoji is the first emoji font,
// before the system's; its font and license are among the program's files; the font passes checkFont() and draws its
// emoji in color, the same with system fonts off as on; and each emoji font is read only when it is first needed:
// Twemoji on the first emoji, the system's only for one Twemoji lacks (U+1FA77, Emoji 15), after the theme's fonts.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.data;
import imlui.test.headless_frame;
import imlui.theme.color_font;
import imlui.theme.font_check;
import imlui.theme.font_library;
import imlui.theme.system_fonts;
import imlui.theme.theme;
import stb_truetype;

using namespace imlui;

namespace {

constexpr std::string_view twemojiFont = "imlui:/fonts/Twemoji.Mozilla.ttf";
constexpr std::string_view segoeEmoji = "system:/fonts/seguiemj.ttf";
constexpr float glyphPixels = 40.0f;

const ImFontGlyph* glyphOf(ImFont* face, char32_t c) {
    return face->GetFontBaked(glyphPixels)->FindGlyph(static_cast<ImWchar>(c));
}

/// Whether the font file `bytes` has a glyph for `c`.
bool fontHas(const ResourceData& bytes, char32_t c) {
    stbtt::stbtt_fontinfo info{};
    return stbtt::initFont(&info, reinterpret_cast<const unsigned char*>(bytes.data()), 0) != 0 &&
           stbtt::findGlyphIndex(&info, static_cast<int>(c)) != 0;
}

} // namespace

TEST(TwemojiTest, IsTheFirstEmojiFont) {
    ASSERT_NE(linkedFeature("twemoji"), nullptr);
    EXPECT_EQ(linkedFeature("twemoji")->emojiFont, twemojiFont);
    EXPECT_EQ(emojiFonts(), (std::vector<std::string>{std::string{twemojiFont}, std::string{segoeEmoji}}));
}

// The font and its license come with the feature (resources.lua), not with the library: mounted with the library's
// embedded files and the linked add-ons', as a shipped build has them. The font unmodified.
TEST(TwemojiTest, ShipsTheFontAndItsLicense) {
    test::HeadlessFrame h{{.embedded = true}};
    const std::optional<ResourceData> font = h.resources().read(twemojiFont);
    ASSERT_TRUE(font.has_value());
    EXPECT_EQ(font->size(), 1474284u);
    EXPECT_EQ(checkFont(font->bytes()), std::nullopt);
    EXPECT_TRUE(hasColorGlyphs(font->bytes()));
    const std::optional<ResourceData> license = h.resources().read("imlui:/fonts/LICENSE-Twemoji.txt");
    ASSERT_TRUE(license.has_value());
    const std::string_view text{reinterpret_cast<const char*>(license->data()), license->size()};
    EXPECT_NE(text.find("Copyright 2019 Twitter, Inc and other contributors"), std::string_view::npos);
    EXPECT_NE(text.find("Attribution 4.0 International"), std::string_view::npos);
    EXPECT_NE(text.find("unmodified"), std::string_view::npos);
    EXPECT_FALSE(linkedFeaturePackages().empty());
}

// System fonts off, as in every UI test: the emoji come from Twemoji alone, so they draw the same on every machine.
TEST(TwemojiTest, DrawsEmojiInColorWithoutSystemFonts) {
    test::HeadlessFrame h{{.builtins = true}};
    ASSERT_EQ(h.run("root = Column { Text { text = 'Hello' }, Button { text = 'OK' } }"), "");
    h.renderFrame("root");
    EXPECT_FALSE(emojiFontRead(twemojiFont)); // no emoji yet: not read
    EXPECT_FALSE(emojiFontRead(segoeEmoji));
    for (const char32_t c : {U'\U0001F600', U'\U0001F44D', U'\u2764', U'\U0001F680', U'\U0001F970'}) {
        const ImFontGlyph* glyph = glyphOf(regularFace(), c);
        ASSERT_NE(glyph, nullptr);
        EXPECT_TRUE(glyph->Colored) << static_cast<std::uint32_t>(c);
        EXPECT_TRUE(glyphOf(mediumFace(), c)->Colored) << static_cast<std::uint32_t>(c);
    }
    EXPECT_TRUE(emojiFontRead(twemojiFont));
    EXPECT_FALSE(emojiFontRead(segoeEmoji)); // Twemoji has them all
    // Newer than Twemoji (Emoji 15): the system's emoji font is asked, which isn't there with system fonts off.
    const ImFontGlyph* newer = glyphOf(regularFace(), U'\U0001FA77'); // first: it sets the fallback glyph
    const ImFontBaked* baked = regularFace()->GetFontBaked(glyphPixels);
    EXPECT_EQ(newer, &baked->Glyphs[baked->FallbackGlyphIndex]);
    EXPECT_TRUE(emojiFontRead(segoeEmoji));
}

// With system fonts on: Segoe UI Emoji draws only what Twemoji lacks, and is read only then. Windows 11's has U+1FA77
// (Emoji 15), Windows 10's doesn't.
TEST(TwemojiTest, TheSystemsEmojiFontOnlyForWhatTwemojiLacks) {
    test::HeadlessFrame h{{.builtins = true, .systemFonts = true}};
    const std::optional<ResourceData> segoe = readSystemFont(segoeEmoji);
    if (!segoe || !fontHas(*segoe, U'\U0001FA77')) GTEST_SKIP() << "no Segoe UI Emoji with U+1FA77 on this system";
    EXPECT_TRUE(glyphOf(regularFace(), U'\U0001F600')->Colored);
    EXPECT_TRUE(emojiFontRead(twemojiFont));
    EXPECT_FALSE(emojiFontRead(segoeEmoji));
    const ImFontGlyph* newer = glyphOf(regularFace(), U'\U0001FA77');
    EXPECT_TRUE(emojiFontRead(segoeEmoji));
    ASSERT_NE(newer, nullptr);
    EXPECT_TRUE(newer->Colored);
}

// Twemoji's files hold no Lua part (LinkedFeature::luaPart false): none is looked for, so the app loads, and the
// feature is still listed.
TEST(TwemojiTest, HasNoLuaPart) {
    EXPECT_FALSE(linkedFeature("twemoji")->luaPart);
    test::HeadlessFrame h{{.builtins = true}};
    ASSERT_EQ(h.run(R"(
        local names, parts = ui.native.features()
        assert(names[1] == "twemoji" and parts.twemoji == nil)
        assert(ui.features()[1] == "twemoji")
    )"),
              "");
}

// A theme's fallback comes before both: a font with the character draws it, and no emoji font is read for it.
TEST(TwemojiTest, TheThemesFontsComeFirst) {
    test::HeadlessFrame h{{.builtins = true}};
    // Noto Sans has U+2139 (the information sign, which has an emoji form) as text; Roboto and Selawik lack it.
    ASSERT_EQ(h.run(R"(ui.theme { fonts = { fallback = { "imlui:/fonts/NotoSans-Regular.ttf" } } })"), "");
    applyPendingTheme();
    const ImFontGlyph* info = glyphOf(regularFace(), U'\u2139');
    ASSERT_NE(info, nullptr);
    EXPECT_TRUE(info->Visible);
    EXPECT_FALSE(info->Colored);
    EXPECT_FALSE(emojiFontRead(twemojiFont));
    EXPECT_TRUE(glyphOf(regularFace(), U'\U0001F600')->Colored);
    EXPECT_TRUE(emojiFontRead(twemojiFont));
    setTheme(Theme{});
    applyPendingTheme();
}
