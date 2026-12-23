// Joined emoji in rich text and in the editors, with the textshaping feature and Twemoji (and markdown): a family
// joined by zero width joiners, a flag, a skin tone, a keycap and a variation selector's emoji look are one glyph in a
// Text with spans, in Markdown, in selectable text and in a ListItem's spans; wrapping and an ellipsis never split one;
// a selection, a hit, a double click and a copy take one whole; and a TextField's and a TextArea's caret, Backspace,
// Delete and selection step over one as one character.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.features.textshaping.layout;
import imlui.features.textshaping.unicode;
import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.text.shaping;
import imlui.text.text_layout;
import imlui.theme.dpi;
import imlui.theme.font_library;
import imlui.theme.typography;

using namespace imlui;

namespace {

constexpr std::string_view richFamily = "\U0001F468\u200D\U0001F469\u200D\U0001F467";
constexpr std::string_view richFlag = "\U0001F1EB\U0001F1F7";
constexpr std::string_view richThumbsUp = "\U0001F44D\U0001F3FD";
constexpr std::string_view richKeycap = "1\uFE0F\u20E3";
constexpr std::string_view richCopyright = "\u00A9\uFE0F"; // the emoji look

struct Sequence {
    const char* name;
    std::string_view text;
};
constexpr std::array richSequences = {Sequence{"family", richFamily}, Sequence{"flag", richFlag},
                                      Sequence{"skin tone", richThumbsUp}, Sequence{"keycap", richKeycap},
                                      Sequence{"variation selector", richCopyright}};

constexpr ImU32 richRed = imgui::col32(255, 0, 0);
constexpr ImU32 richWhite = 0xFFFFFFFFu; // a color glyph's vertices: untinted, the text's alpha

/// What is drawn in a rectangle: color glyphs' quads (white), the text's (red), and the vertices at a glyph's top left
/// UV.
struct Drawn {
    int colorQuads = 0;
    int textQuads = 0;
    int atUv = 0;
};

class EmojiRichTextTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        run("root = Column {}");
        frames(2);
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void show(std::string_view code) {
        run(code);
        frames(3);
    }
    /// Sets the Lua global `name` to `s`.
    void setString(std::string_view name, std::string_view s) {
        lua::pushstring(m_h.state(), s);
        lua::setglobal(m_h.state(), std::string{name}.c_str());
    }
    std::string read(std::string_view expression) {
        EXPECT_EQ(m_h.run(std::format("out = tostring({})", expression)), "");
        m_h.pushName("out");
        std::string value{lua::tostring(m_h.state(), -1)};
        lua::pop(m_h.state());
        return value;
    }
    std::string selected(std::string_view id) { return read(std::format("ids['{}']:selectedText()", id)); }
    /// An element's rectangle in pixels.
    ImRect rectOf(std::string_view id) {
        std::istringstream in{read(std::format(
            "(function(r) return r.x .. ' ' .. r.y .. ' ' .. r.width .. ' ' .. r.height end)(rectOf(ids['{}']))", id))};
        float x = 0, y = 0, w = 0, h = 0;
        in >> x >> y >> w >> h;
        const float s = dpiScale();
        return {{x * s, y * s}, {(x + w) * s, (y + h) * s}};
    }

    void mouse(ImVec2 p, std::optional<bool> down = std::nullopt) {
        run(std::format("native.injectMouse({}, {}{})", p.x, p.y, down ? (*down ? ", true" : ", false") : ""));
        frames();
    }
    void click(ImVec2 p) {
        mouse(p);
        mouse(p, true);
        mouse(p, false);
    }
    void pause() {
        m_h.advanceTime(1.0);
        frames(40);
    }
    void drag(ImVec2 from, ImVec2 to) {
        mouse(from);
        mouse(from, true);
        mouse({(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f});
        mouse(to);
        mouse(to, false);
        frames(2);
    }
    void key(std::string_view name, bool ctrl = false, bool shift = false) {
        run(std::format("native.injectKey('{}', true, {}, {})", name, ctrl, shift));
        frames(2);
        run(std::format("native.injectKey('{}', false, {}, {})", name, ctrl, shift));
        frames();
        run("native.injectKey('F12', false)");
        frames();
    }
    /// A press and release of `keys` (modifiers first) through ImGui's io, a frame each.
    void press(std::initializer_list<ImGuiKey> keys) {
        ImGuiIO& io = ImGui::GetIO();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, true);
        frames();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, false);
        frames();
    }

    /// The top left UV of the one glyph `s` is shaped into in `face` at `size`, as the glyph font has it baked.
    static std::optional<ImVec2> shapedUv(ImFont* face, float size, std::string_view s) {
        const std::optional<textshaping::ShapedText> shaped = textshaping::shapeText(face, s, 0.0f);
        if (!shaped || shaped->lines.size() != 1 || shaped->lines[0].glyphs.size() != 1) return std::nullopt;
        ImFont* glyphs = textshaping::glyphFontOf(face);
        if (!glyphs) return std::nullopt;
        const ImFontGlyph* g = glyphs->GetFontBaked(size)->FindGlyph(shaped->lines[0].glyphs[0].code);
        if (!g) return std::nullopt;
        return ImVec2{g->U0, g->V0};
    }
    /// What the last frame drew in `r` (a few pixels around it too).
    static Drawn drawnIn(ImRect r, std::optional<ImVec2> uv = std::nullopt) {
        r.Expand(4.0f);
        Drawn d;
        int white = 0, red = 0;
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const ImDrawVert& v : list->VtxBuffer) {
                if (!r.Contains(v.pos)) continue;
                white += v.col == richWhite ? 1 : 0;
                red += v.col == richRed ? 1 : 0;
                if (uv && v.uv.x == uv->x && v.uv.y == uv->y && (v.col == richWhite || v.col == richRed)) ++d.atUv;
            }
        d.colorQuads = white / 4;
        d.textQuads = red / 4;
        return d;
    }

    test::HeadlessFrame m_h{{.builtins = true}};
    int m_ids = 0; ///< each element its own id: one replaced keeps its id until it is gone
};

} // namespace

// ---------------------------------------------------------------- drawn as one glyph

// Each sequence in a part of its own and inside a part with plain text: one color glyph, the shaper's.
TEST_F(EmojiRichTextTest, ASpansTextDrawsEachSequenceAsOneGlyph) {
    ImFont* face = font(TextStyle::BodyLarge);
    const float size = linePixels(TextStyle::BodyLarge);
    for (const Sequence& s : richSequences) {
        for (const bool alone : {true, false}) {
            SCOPED_TRACE(std::format("{} {}", s.name, alone ? "in a part of its own" : "inside a part"));
            const std::string id = std::format("t{}", ++m_ids);
            setString("seq", s.text);
            show(std::format(R"(root = Column {{ Text {{ id = "{}", color = "#ff0000",
                spans = {} }} }})",
                             id,
                             alone ? "{ 'ab', seq, 'cd' }" : "{ 'ab' .. seq .. 'cd', { text = 'x', bold = true } }"));
            const std::optional<ImVec2> uv = shapedUv(face, size, s.text);
            ASSERT_TRUE(uv.has_value());
            const Drawn d = drawnIn(rectOf(id), uv);
            EXPECT_EQ(d.colorQuads, 1);
            EXPECT_EQ(d.atUv, 1) << "the glyph font's glyph";
            EXPECT_EQ(d.textQuads, alone ? 4 : 5); // a, b, c, d (and x)
        }
    }
}

// Variation selector 15 asks for the text look: the text font's glyph, in the text's color, through the shaper.
TEST_F(EmojiRichTextTest, VariationSelector15KeepsTheTextLook) {
    ImFont* face = font(TextStyle::BodyLarge);
    const float size = linePixels(TextStyle::BodyLarge);
    const std::string textLook = "\u00A9\uFE0E";
    setString("seq", textLook);
    show(R"(root = Column { Text { id = "t", color = "#ff0000", spans = { "a", seq } } })");
    const std::optional<ImVec2> uv = shapedUv(face, size, textLook);
    ASSERT_TRUE(uv.has_value());
    const Drawn d = drawnIn(rectOf("t"), uv);
    EXPECT_EQ(d.colorQuads, 0);
    EXPECT_EQ(d.textQuads, 2);
    EXPECT_EQ(d.atUv, 1);
}

// Markdown's parts: a bold one (the medium face) and a plain one.
TEST_F(EmojiRichTextTest, AMarkdownTextDrawsEachSequenceAsOneGlyph) {
    for (const Sequence& s : richSequences) {
        SCOPED_TRACE(s.name);
        const std::string id = std::format("m{}", ++m_ids);
        setString("seq", s.text);
        show(std::format(R"(root = Column {{ Text {{ id = "{}", color = "#ff0000", format = "markdown",
            "**b" .. seq .. "** and " .. seq }} }})",
                         id));
        const Drawn d = drawnIn(rectOf(id));
        EXPECT_EQ(d.colorQuads, 2);
        EXPECT_EQ(d.textQuads, 4); // b, a, n, d
    }
}

TEST_F(EmojiRichTextTest, AListItemsSpansDrawEachSequenceAsOneGlyph) {
    for (const Sequence& s : richSequences) {
        SCOPED_TRACE(s.name);
        const std::string id = std::format("l{}", ++m_ids);
        setString("seq", s.text);
        show(std::format(R"(root = Column {{ width = 300, ListItem {{ id = "{}",
            spans = {{ "Head", {{ text = seq, color = "#ff0000" }} }},
            supportingSpans = {{ {{ text = "x" .. seq, color = "#ff0000" }} }} }} }})",
                         id));
        const Drawn d = drawnIn(rectOf(id));
        EXPECT_EQ(d.colorQuads, 2);
        EXPECT_EQ(d.textQuads, 1); // the x
    }
}

// ---------------------------------------------------------------- wrapping and the ellipsis

// Families in a row too long for a line wrap between them, each drawn whole, in wrapped text and in a box's cut.
TEST_F(EmojiRichTextTest, WrappingAndAnEllipsisNeverSplitASequence) {
    ImFont* face = font(TextStyle::BodyLarge);
    const float size = linePixels(TextStyle::BodyLarge);
    std::string row;
    for (int i = 0; i < 8; ++i)
        row += richFamily;
    setString("row", row);
    const float one = text::textExtent(face, size, richFamily).x / dpiScale();
    show(std::format(R"(root = Column {{ spacing = 40,
        Text {{ id = "w", color = "#ff0000", spans = {{ "x", row }}, wrap = true, width = {} }},
        Text {{ id = "b", color = "#ff0000", spans = {{ "x", row }}, width = {} }},
        ListItem {{ id = "l", width = {}, spans = {{ {{ text = row, color = "#ff0000" }} }} }} }})",
                     one * 3.5f, one * 3.5f, one * 5.0f));
    const std::optional<ImVec2> uv = shapedUv(face, size, richFamily);
    ASSERT_TRUE(uv.has_value());
    const ImRect wrapped = rectOf("w");
    EXPECT_GT(wrapped.GetHeight(), 2.0f * size) << "on several lines";
    Drawn d = drawnIn(wrapped, uv);
    EXPECT_EQ(d.colorQuads, 8);
    EXPECT_EQ(d.atUv, 8) << "every one a whole family";
    d = drawnIn(rectOf("b"), uv);
    EXPECT_GE(d.colorQuads, 1);
    EXPECT_LE(d.colorQuads, 3);
    EXPECT_EQ(d.atUv, d.colorQuads);
    d = drawnIn(rectOf("l"));
    EXPECT_GE(d.colorQuads, 1);
    EXPECT_LT(d.colorQuads, 8) << "cut";

    // The layout's lines start and end between clusters, and every hit is a cluster's start.
    text::TextRun base;
    base.font = face;
    base.size = size;
    base.ascent = text::textAscent(face, size);
    base.advance = lineAdvance(TextStyle::BodyLarge);
    const std::string s = "ab " + row + " cd";
    text::TextRun first = base, second = base;
    first.end = 3;
    second.begin = 3;
    second.end = static_cast<std::uint32_t>(s.size());
    text::TextLayout l;
    l.build(s, {first, second}, base, one * dpiScale() * 2.5f);
    EXPECT_TRUE(l.shaped(1));
    EXPECT_FALSE(l.shaped(0));
    ASSERT_GT(l.lines().size(), 3u);
    for (std::size_t i = 0; i < l.lines().size(); ++i) {
        const text::TextLayout::Line& line = l.lines()[i];
        EXPECT_EQ(textshaping::clusterStartIn(s, line.begin), line.begin) << i;
        if (line.end < s.size()) EXPECT_EQ(textshaping::clusterStartIn(s, line.end), line.end) << i;
        for (float x = -2.0f; x < line.x + line.width + 2.0f; x += 1.0f) {
            const std::uint32_t hit = l.offsetAt(s, i, x);
            EXPECT_TRUE(hit >= s.size() || textshaping::clusterStartIn(s, hit) == hit) << i << " " << x;
        }
    }
}

// ---------------------------------------------------------------- selecting

// A drag from before the text ends at a cluster boundary wherever it is, Shift + the arrows step over a family, a
// double click selects it whole, and what is copied is whole.
TEST_F(EmojiRichTextTest, ASelectionTakesASequenceWhole) {
    ImFont* face = font(TextStyle::BodyLarge);
    const float size = linePixels(TextStyle::BodyLarge);
    const std::string s = "a " + std::string{richFamily} + " b";
    const std::uint32_t at = 2, after = 2 + static_cast<std::uint32_t>(richFamily.size());
    setString("seq", s);
    show(R"(root = Column { Text { id = "t", seq, selectable = true } })");
    const ImRect r = rectOf("t");
    const float y = r.Min.y + size * 0.5f;
    const auto xOf = [&](std::uint32_t offset) {
        return r.Min.x + text::caretX(face, size, s, offset, text::Shaping::Always);
    };
    ASSERT_GT(xOf(after), xOf(at) + 4.0f);
    const std::set<std::string> whole = {
        "", "a", "a ", "a " + std::string{richFamily}, "a " + std::string{richFamily} + " ", s};
    for (float x = xOf(at) - 1.0f; x < xOf(after) + 1.0f; x += (xOf(after) - xOf(at)) / 7.0f) {
        drag({r.Min.x + 0.5f, y}, {x, y});
        const std::string got = selected("t");
        EXPECT_TRUE(whole.contains(got)) << x << ": " << got.size() << " bytes";
        pause();
    }

    click({xOf(at) + 0.5f, y});
    pause();
    key("RightArrow", false, true);
    EXPECT_EQ(selected("t"), richFamily);
    // The selection's highlight covers the family.
    const ImU32 highlight = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
    ImRect lit{{1e9f, 1e9f}, {-1e9f, -1e9f}};
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer)
            if (v.col == highlight) lit.Add(v.pos);
    EXPECT_NEAR(lit.Min.x, std::round(xOf(at)), 1.0f);
    EXPECT_NEAR(lit.Max.x, std::round(xOf(after)), 1.0f);
    key("C", true);
    EXPECT_EQ(test::HeadlessFrame::clipboardText(), richFamily);
    key("RightArrow", false, true);
    EXPECT_EQ(selected("t"), std::string{richFamily} + " ");
    key("LeftArrow", false, true);
    key("LeftArrow", false, true);
    EXPECT_EQ(selected("t"), "");
    key("LeftArrow", false, true);
    EXPECT_EQ(selected("t"), " ");
    pause();

    // A double click on it: the family, not a piece of it up to a joiner.
    const ImVec2 middle{xOf(at) + (xOf(after) - xOf(at)) * 0.4f, y};
    click(middle);
    click(middle);
    EXPECT_EQ(selected("t"), richFamily);
    pause();
}

// Every sequence: Shift + Right from before it selects all of it.
TEST_F(EmojiRichTextTest, ShiftRightSelectsEverySequenceWhole) {
    ImFont* face = font(TextStyle::BodyLarge);
    const float size = linePixels(TextStyle::BodyLarge);
    for (const Sequence& seq : richSequences) {
        SCOPED_TRACE(seq.name);
        const std::string id = std::format("s{}", ++m_ids);
        const std::string s = "a" + std::string{seq.text} + "b";
        setString("seq", s);
        show(std::format(R"(root = Column {{ Text {{ id = "{}", spans = {{ seq }}, selectable = true }} }})", id));
        const ImRect r = rectOf(id);
        click({r.Min.x + text::caretX(face, size, s, 1, text::Shaping::Always) + 0.5f, r.Min.y + size * 0.5f});
        key("RightArrow", false, true);
        EXPECT_EQ(selected(id), seq.text);
        pause();
    }
}

// ---------------------------------------------------------------- the editors

// In a TextField and a TextArea the caret steps over each sequence at once, Shift + Left selects it whole, and
// Backspace and Delete erase it whole.
TEST_F(EmojiRichTextTest, TheEditorsTakeASequenceAsOneCharacter) {
    for (const bool area : {false, true})
        for (const Sequence& seq : richSequences) {
            SCOPED_TRACE(std::format("{} in a {}", seq.name, area ? "TextArea" : "TextField"));
            const std::string id = std::format("f{}", ++m_ids);
            const std::string s = "a" + std::string{seq.text} + "b";
            const auto after = static_cast<int>(1 + seq.text.size());
            setString("seq", s);
            show(std::format(R"(root = Column {{ {} {{ id = "{}", text = seq }} }})", area ? "TextArea" : "TextField",
                             id));
            run(id + ":focus()");
            frames(3);
            press({ImGuiMod_Ctrl, ImGuiKey_Home});
            press({ImGuiKey_RightArrow});
            EXPECT_EQ(read(id + ".selectionStart"), "2"); // the caret after the a (1-based)
            press({ImGuiKey_RightArrow});
            EXPECT_EQ(read(id + ".selectionStart"), std::to_string(after + 1)) << "past all of it";
            press({ImGuiMod_Shift, ImGuiKey_LeftArrow});
            EXPECT_EQ(read(std::format("{0}.text:sub({0}.selectionStart, {0}.selectionEnd)", id)), seq.text);
            press({ImGuiKey_RightArrow});
            press({ImGuiKey_Backspace});
            EXPECT_EQ(read(id + ".text"), "ab");
            press({ImGuiMod_Ctrl, ImGuiKey_Z});
            EXPECT_EQ(read(id + ".text"), s);
            press({ImGuiMod_Ctrl, ImGuiKey_Home});
            press({ImGuiKey_RightArrow});
            press({ImGuiKey_Delete});
            EXPECT_EQ(read(id + ".text"), "ab");
            press({ImGuiKey_Escape});
        }
}
