// A row's text beside its trailing part, under both designs: a ListItem's headline gets the room its leading icon,
// the gap and its trailingText leave, and is cut with an ellipsis; when the room is tight the trailing text yields
// first (text::fitRowText). A navigation item's label is cut before its badge, a Section's title before its expand icon.
// The text is read back from the frame's draw lists: each glyph quad's texture coordinates name the glyph.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.draw.primitives;
import imlui.text.row_text;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// Records where it renders: a 1px item.
class Spot final : public Element {
public:
    static void declare(TypeBuilder<Spot>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{1.0f, 1.0f}; }
    void render(Frame&) override {
        m_pos = ImGui::GetCursorScreenPos();
        ImGui::Dummy({1.0f, 1.0f});
    }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }

private:
    ImVec2 m_pos{};
};

/// A glyph drawn in the frame: its code point and its quad's left and right edges.
struct Glyph {
    unsigned codepoint = 0;
    float x0 = 0, x1 = 0;
};

/// The glyphs drawn in `style` whose quads lie in [lo, hi], left to right.
std::vector<Glyph> glyphsIn(TextStyle style, ImVec2 lo, ImVec2 hi) {
    ImFont* f = font(style);
    ImFontBaked* baked = f ? f->GetFontBaked(fontPixels(style)) : nullptr;
    if (!baked) return {};
    std::map<std::pair<float, float>, unsigned> byUv;
    for (const ImFontGlyph& g : baked->Glyphs)
        if (g.Visible) byUv.emplace(std::pair{g.U0, g.V0}, g.Codepoint);
    std::vector<Glyph> out;
    for (const ImDrawList* dl : ImGui::GetDrawData()->CmdLists) {
        const auto& v = dl->VtxBuffer;
        // A glyph quad: its top-left corner at (U0, V0), the top-right one at (U1, V0) on the same row.
        for (int i = 0; i + 3 < v.Size; ++i) {
            const auto it = byUv.find({v[i].uv.x, v[i].uv.y});
            if (it == byUv.end() || v[i + 1].uv.y != v[i].uv.y || v[i + 1].pos.y != v[i].pos.y) continue;
            const ImVec2 a = v[i].pos, b = v[i + 2].pos;
            if (a.x < lo.x - 0.5f || b.x > hi.x + 0.5f || a.y < lo.y || b.y > hi.y) continue;
            out.push_back({it->second, a.x, b.x});
            i += 3;
        }
    }
    std::ranges::sort(out, {}, &Glyph::x0);
    return out;
}

/// The first code point of what cut text ends in.
unsigned ellipsisOf(TextStyle style) {
    const std::string end = draw::ellipsis(style);
    return end.front() == '.' ? unsigned{'.'} : static_cast<unsigned>(font(style)->EllipsisChar);
}

std::string textOf(const std::vector<Glyph>& glyphs) {
    std::string s;
    for (const Glyph& g : glyphs)
        s += g.codepoint < 0x80 ? static_cast<char>(g.codepoint) : '~';
    return s;
}

/// A design's styles and gaps.
struct RowDesign {
    std::string_view name;
    TextStyle headline, trailing, title;
    float gap = 0; ///< between the headline and the trailing text, pixels
};

class RowTextTest : public ::testing::TestWithParam<std::string_view> {
protected:
    RowTextTest() { m_h.registerType<Spot>("Spot"); }
    ~RowTextTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override {
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    [[nodiscard]] const Spot& spot(std::string_view name) { return *m_h.instance<Spot>(name); }
    [[nodiscard]] RowDesign design() const {
        if (GetParam() == "fluent") {
            const fluent::Look l = dynamic_cast<const FluentSkin&>(skin()).look();
            return {"fluent", fluent::bodyStyle, fluent::captionStyle, fluent::bodyStyle, fluent::gap(l)};
        }
        return {"material", TextStyle::BodyLarge, TextStyle::LabelSmall, TextStyle::TitleMedium, dp(16)};
    }

    /// Lays out `row` between the spots a and b in a Column `width` wide, followed by an IconButton (the repro's
    /// row), and returns the rect between the spots (t above the row, c under it: a Row centers a and b).
    std::pair<ImVec2, ImVec2> layOut(std::string_view row, float width) {
        run(std::format(R"(
            t, a, b, c = Spot {{}}, Spot {{}}, Spot {{}}, Spot {{}}
            root = Column {{ width = {}, spacing = 0, t,
                Row {{ spacing = 0, a, {}, b, IconButton {{ icon = "visibility" }} }}, c }})",
                        width, row));
        m_h.renderFrames("root", 3);
        return {{spot("a").pos().x + 1.0f, spot("t").pos().y + 1.0f}, {spot("b").pos().x, spot("c").pos().y}};
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// The split itself: both whole when they fit; the trailing text cut to leave the text its share; dropped (and the gap
// with it) when that would leave it less than minTrailingWidth.
TEST(FitRowText, TheTrailingTextYieldsFirst) {
    const float keep = dp(text::minRowTextWidth), gap = 10.0f;
    EXPECT_EQ(text::fitRowText(300.0f, 100.0f, 40.0f, gap).trailing, 40.0f);
    EXPECT_EQ(text::fitRowText(300.0f, 100.0f, 40.0f, gap).text, 250.0f);
    EXPECT_EQ(text::fitRowText(300.0f, 100.0f, 0.0f, gap).text, 300.0f);
    // The headline is cut first, down to its share.
    const text::RowTextFit tight = text::fitRowText(keep + gap + 40.0f, 200.0f, 40.0f, gap);
    EXPECT_EQ(tight.trailing, 40.0f);
    EXPECT_EQ(tight.text, keep);
    // Then the trailing text is cut.
    const text::RowTextFit cut = text::fitRowText(keep + gap + dp(text::minTrailingWidth) + 1.0f, 200.0f, 200.0f, gap);
    EXPECT_EQ(cut.text, keep);
    EXPECT_EQ(cut.trailing, dp(text::minTrailingWidth) + 1.0f);
    // Then dropped: the text takes everything.
    const text::RowTextFit dropped = text::fitRowText(keep + gap + 4.0f, 200.0f, 200.0f, gap);
    EXPECT_EQ(dropped.trailing, 0.0f);
    EXPECT_EQ(dropped.text, keep + gap + 4.0f);
    // A short text keeps only its own width.
    EXPECT_EQ(text::fitRowText(100.0f, 20.0f, 60.0f, gap).trailing, 60.0f);
    EXPECT_EQ(text::fitRowText(-5.0f, 20.0f, 60.0f, gap).text, 0.0f);
}

// The repro: a ListItem with an icon and trailingText beside an IconButton, at a few widths. The headline never
// overlaps the trailing text, stays at least the gap from it, ends in an ellipsis when cut, and doesn't vanish.
TEST_P(RowTextTest, ListItemHeadlineYieldsToNothingButEllipsizes) {
    const RowDesign d = design();
    for (const float width : {160.0f, 200.0f, 240.0f, 320.0f, 480.0f}) {
        SCOPED_TRACE(std::format("{} at {}dp", d.name, width));
        const auto [lo, hi] =
            layOut(R"(ListItem { "Microphone", icon = "input", trailingText = "Source" })", dp(width));
        const std::vector<Glyph> head = glyphsIn(d.headline, lo, hi);
        const std::vector<Glyph> trail = glyphsIn(d.trailing, lo, hi);
        ASSERT_GE(head.size(), 2u) << "the headline vanished";
        const bool cut = textOf(head) != "Microphone";
        if (cut) {
            EXPECT_EQ(head.back().codepoint, ellipsisOf(d.headline)) << textOf(head);
            EXPECT_TRUE(textOf(head).starts_with("Mic")) << textOf(head);
        }
        if (!trail.empty()) {
            EXPECT_GE(trail.front().x0 - head.back().x1, d.gap - 1.0f) << textOf(head) << " | " << textOf(trail);
            // Whole, or where the headline has no more than its share left (text::minRowTextWidth), cut.
            if (textOf(trail) != "Source") {
                EXPECT_LT(width, 240.0f) << "the trailing text was cut with room for it";
                EXPECT_EQ(trail.back().codepoint, ellipsisOf(d.trailing)) << textOf(trail);
            }
        } else {
            EXPECT_LT(width, 240.0f) << "the trailing text was dropped with room for it";
        }
        if (width >= 320.0f) EXPECT_FALSE(cut) << textOf(head);
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// A long trailing text is cut too, the headline keeping its share.
TEST_P(RowTextTest, LongTrailingTextIsCut) {
    const RowDesign d = design();
    const auto [lo, hi] =
        layOut(R"(ListItem { "Microphone", trailingText = "A rather long source name here" })", dp(260));
    const std::vector<Glyph> head = glyphsIn(d.headline, lo, hi);
    const std::vector<Glyph> trail = glyphsIn(d.trailing, lo, hi);
    ASSERT_FALSE(head.empty());
    ASSERT_FALSE(trail.empty());
    EXPECT_EQ(trail.back().codepoint, ellipsisOf(d.trailing)) << textOf(trail);
    EXPECT_GE(trail.front().x0 - head.back().x1, d.gap - 1.0f);
    EXPECT_GE(head.back().x1 - head.front().x0, dp(40)) << textOf(head);
}

// Three dots show at the end of cut text, whatever the font's ellipsis glyph: Selawik's (Fluent) has a box as wide as
// one dot, and ImGui draws no more than that. A Text with a width ends the same way.
TEST_P(RowTextTest, CutTextEndsInThreeDots) {
    const RowDesign d = design();
    EXPECT_EQ(draw::ellipsis(d.headline) == "...", GetParam() == "fluent");
    const auto [lo, hi] = layOut(R"(Text { "A long name that has no room here", width = 100 })", 300);
    const auto glyphs = glyphsIn(TextStyle::BodyLarge, lo, hi);
    ASSERT_GT(glyphs.size(), 4u);
    const std::string shown = textOf(glyphs);
    if (GetParam() == "fluent")
        EXPECT_TRUE(shown.ends_with("...") && !shown.ends_with("....")) << shown;
    else
        EXPECT_EQ(glyphs.back().codepoint, ellipsisOf(TextStyle::BodyLarge)) << shown;
    EXPECT_LE(glyphs.back().x1, lo.x + 100.5f);
}

// A NavigationItem's label ends before its badge, cut with an ellipsis; a Section's title before its expand icon (or
// its end padding).
TEST_P(RowTextTest, NavigationLabelsAndSectionTitlesAreCut) {
    const RowDesign d = design();
    {
        const auto [lo, hi] = layOut(
            R"(NavigationItem { "Notifications and alerts", icon = "notifications", badge = "12", width = 180 })",
            dp(400));
        const TextStyle style = d.name == "fluent" ? fluent::bodyStyle : TextStyle::LabelLarge;
        std::vector<Glyph> label = glyphsIn(style, lo, hi);
        auto e = std::ranges::find(label, ellipsisOf(style), &Glyph::codepoint);
        ASSERT_NE(e, label.end()) << textOf(label);
        while (e + 1 != label.end() && (e + 1)->codepoint == '.')
            ++e; // three periods: the last one
        EXPECT_GE(e - label.begin(), 3) << textOf(label);
        // Material's badge is text in the label's style: it starts at least 12dp after the ellipsis.
        if (e + 1 != label.end()) EXPECT_GE((e + 1)->x0 - e->x1, dp(12) - 1.0f) << textOf(label);
        EXPECT_LT(e->x1, hi.x);
    }
    {
        const auto [lo, hi] = layOut(R"(Section { "A section title that is long", width = 180 })", dp(400));
        const std::vector<Glyph> title = glyphsIn(d.title, lo, hi);
        ASSERT_GE(title.size(), 3u);
        EXPECT_EQ(title.back().codepoint, ellipsisOf(d.title)) << textOf(title);
        const float end = d.name == "fluent" ? lo.x + dp(180) - dp(12) : lo.x + dp(180) - dp(16) - dp(24) - dp(16);
        EXPECT_LE(title.back().x1, end + 0.5f);
    }
    EXPECT_TRUE(luaui::errors().empty());
}

INSTANTIATE_TEST_SUITE_P(Designs, RowTextTest, ::testing::Values("material", "fluent"),
                         [](const auto& info) { return std::string{info.param}; });
