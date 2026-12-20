// text::WrapCache (imlui.text.text), the lines a wrapping Text keeps between frames: it draws and measures what a
// fresh layout does, keeps the two widths used last, and lays the text out again for other bytes, another font or
// size, a theme applied, another ImGui context; a Text keeps following its text, width, style, font, size, theme and
// zoom.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.runtime.context_key;
import imlui.runtime.layout_box;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.theme.dpi;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;

using namespace imlui;

namespace {

constexpr std::string_view paragraph =
    "The quick brown fox jumps over the lazy dog, again and again, until the line runs out of room.\n"
    "A second paragraph after a line break,   with blanks   in it, \xC3\xA9t\xC3\xA9 and \xE4\xB8\xAD\xE6\x96\x87,\n\n"
    "averyverylongwordthatfitsnolineatall and a last line.";

class WrapCacheTest : public ::testing::Test {
protected:
    void SetUp() override {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize({800.0f, 600.0f});
        ImGui::Begin("wrap cache");
    }
    void TearDown() override {
        ImGui::End();
        ImGui::Render();
    }

    /// What text::text() draws of `s` wrapped `width` pixels wide at a fixed place, and the size it takes.
    struct Drawn {
        std::vector<std::array<float, 4>> vertices; ///< position and uv
        std::vector<ImU32> colors;
        std::array<float, 2> size{};
        bool operator==(const Drawn&) const = default;
    };
    static Drawn draw(std::string_view s, float width, text::WrapCache* cache) {
        const ImVec2 at{30.0f, 40.0f};
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const int first = dl->VtxBuffer.Size;
        ImGui::SetCursorScreenPos(at);
        {
            const layout::BoxScope box{layout::boxTo(at.x + width)};
            text::text(s, TextStyle::BodyMedium, std::nullopt, true, 0.0f, cache);
        }
        Drawn d;
        for (int i = first; i < dl->VtxBuffer.Size; ++i) {
            const ImDrawVert& v = dl->VtxBuffer[i];
            d.vertices.push_back({v.pos.x, v.pos.y, v.uv.x, v.uv.y});
            d.colors.push_back(v.col);
        }
        d.size = {ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y};
        return d;
    }
    static std::vector<std::string_view> lines(std::string_view s, float width) { return text::textLines(s, width); }
    /// What the cache was laid out for is what is current.
    static void expectCurrent(const text::WrapCache::Laid& l, std::string_view s, float width) {
        EXPECT_EQ(l.data, s.data());
        EXPECT_EQ(l.bytes, s.size());
        EXPECT_EQ(l.font, ImGui::GetFont());
        EXPECT_EQ(l.size, ImGui::GetFontSize());
        EXPECT_EQ(l.wrap, width);
        EXPECT_EQ(l.theme, themeGeneration());
        EXPECT_EQ(l.context, contextKey());
        EXPECT_EQ(l.lines, lines(s, width));
        const ImVec2 size = ImGui::CalcTextSize(s.data(), s.data() + s.size(), false, width);
        EXPECT_EQ(l.extent.x, size.x);
        EXPECT_EQ(l.extent.y, size.y);
    }

    test::HeadlessFrame m_h;
};

TEST_F(WrapCacheTest, DrawsAndMeasuresAsAFreshLayout) {
    const std::array<std::string, 4> texts{std::string{paragraph}, std::string(300, 'x'),
                                           "short words " + std::string{paragraph.substr(0, 60)}, std::string{}};
    for (const std::string& s : texts) {
        for (const float width : {1.0f, dp(40.0f), 133.5f, dp(300.0f), 1000.0f}) {
            text::WrapCache cache;
            const Drawn fresh = draw(s, width, nullptr);
            EXPECT_EQ(draw(s, width, &cache), fresh) << width << ": " << s;
            EXPECT_EQ(draw(s, width, &cache), fresh) << width << " (kept): " << s;
            const auto size = text::textSize(s, TextStyle::BodyMedium, true, 0.0f, width);
            ASSERT_TRUE(size);
            for (int pass = 0; pass < 2; ++pass) {
                const auto cached = text::textSize(s, TextStyle::BodyMedium, true, 0.0f, width, &cache);
                ASSERT_TRUE(cached);
                EXPECT_EQ(cached->x, size->x) << width << ": " << s;
                EXPECT_EQ(cached->y, size->y) << width << ": " << s;
            }
        }
    }
}

TEST_F(WrapCacheTest, KeepsTheTwoWidthsUsedLast) {
    pushFont(TextStyle::BodyMedium);
    text::WrapCache cache;
    const float a = dp(120.0f), b = dp(200.0f), c = dp(310.0f);
    const text::WrapCache::Laid* atA = &cache.lay(paragraph, a);
    const text::WrapCache::Laid* atB = &cache.lay(paragraph, b);
    EXPECT_NE(atA, atB);
    EXPECT_EQ(&cache.lay(paragraph, a), atA); // a size asked for at one width, drawn at another: both kept
    EXPECT_EQ(&cache.lay(paragraph, b), atB);
    expectCurrent(*atA, paragraph, a);
    expectCurrent(*atB, paragraph, b);
    EXPECT_EQ(&cache.lay(paragraph, a), atA);
    // A third width takes the place of the one used least recently.
    EXPECT_EQ(&cache.lay(paragraph, c), atB);
    expectCurrent(*atB, paragraph, c);
    EXPECT_EQ(&cache.lay(paragraph, a), atA);
    expectCurrent(*atA, paragraph, a);
    cache.clear();
    expectCurrent(cache.lay(paragraph, a), paragraph, a);
    ImGui::PopFont();
}

TEST_F(WrapCacheTest, LaysOutAgainForOtherBytesAnotherFontOrSize) {
    pushFont(TextStyle::BodyMedium);
    text::WrapCache cache;
    const float width = dp(180.0f);
    const std::string text{paragraph};
    expectCurrent(cache.lay(text, width), text, width);
    // The same characters elsewhere, and fewer of them at the same place.
    const std::string copy = text;
    expectCurrent(cache.lay(copy, width), copy, width);
    const std::string_view prefix = std::string_view{text}.substr(0, 70);
    expectCurrent(cache.lay(prefix, width), prefix, width);
    const std::vector<std::string_view> regular = cache.lay(text, width).lines;
    ImGui::PopFont();

    ImGui::PushFont(mediumFace(), fontSize(TextStyle::BodyMedium));
    ASSERT_NE(ImGui::GetFont(), font(TextStyle::BodyMedium));
    expectCurrent(cache.lay(text, width), text, width);
    ImGui::PopFont();

    ImGui::PushFont(font(TextStyle::BodyMedium), 2.0f * fontSize(TextStyle::BodyMedium));
    expectCurrent(cache.lay(text, width), text, width);
    EXPECT_NE(cache.lay(text, width).lines, regular); // twice as large: more lines
    ImGui::PopFont();
}

TEST_F(WrapCacheTest, LaysOutAgainForAThemeAppliedOrAnotherContext) {
    text::WrapCache cache;
    const float width = dp(180.0f);
    pushFont(TextStyle::BodyMedium);
    const text::WrapCache::Laid& before = cache.lay(paragraph, width);
    const std::uint64_t theme = before.theme;
    const std::uint64_t context = before.context;
    ImGui::PopFont();
    ImGui::End();
    ImGui::Render();

    // A theme applied between frames (its fonts may be others at the same address).
    setTheme(Theme{});
    ASSERT_TRUE(applyPendingTheme());
    ImGui::NewFrame();
    ImGui::Begin("wrap cache");
    pushFont(TextStyle::BodyMedium);
    EXPECT_NE(cache.lay(paragraph, width).theme, theme);
    expectCurrent(cache.lay(paragraph, width), paragraph, width);
    ImGui::PopFont();
    ImGui::End();
    ImGui::Render();

    // Another ImGui context drawing with the same fonts (a second window of an app, a context made again).
    ImGuiContext* first = ImGui::GetCurrentContext();
    const auto backend = ImGui::GetIO().BackendFlags;
    ImGuiContext* other = ImGui::CreateContext(ImGui::GetIO().Fonts);
    ImGui::SetCurrentContext(other);
    ImGui::GetIO().IniFilename = nullptr; // no imgui.ini written when it goes
    ImGui::GetIO().DisplaySize = {800.0f, 600.0f};
    ImGui::GetIO().BackendFlags = backend;
    ImGui::NewFrame();
    pushFont(TextStyle::BodyMedium);
    EXPECT_NE(contextKey(), context);
    expectCurrent(cache.lay(paragraph, width), paragraph, width);
    ImGui::PopFont();
    ImGui::Render();
    ImGui::DestroyContext(other);
    ImGui::SetCurrentContext(first);

    ImGui::NewFrame();
    ImGui::Begin("wrap cache");
    pushFont(TextStyle::BodyMedium);
    expectCurrent(cache.lay(paragraph, width), paragraph, width);
    ImGui::PopFont();
}

class WrapCacheTextTest : public ::testing::Test {
protected:
    WrapCacheTextTest() { m_h.registerType<test::LastItemProbe>("Probe"); }
    ~WrapCacheTextTest() override {
        setZoom(1.0f);
        reapplyTheme();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    [[nodiscard]] ImVec2 size(std::string_view id) {
        const test::LastItemProbe* p = m_h.instance<test::LastItemProbe>(id);
        EXPECT_NE(p, nullptr) << id;
        return p ? p->size() : ImVec2{};
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

// The same Text through every change, against a new one made for each (its cache empty): the same size each time.
TEST_F(WrapCacheTextTest, AWrappedTextFollowsWhatItsLinesDependOn) {
    run(R"(
        local words = "The quick brown fox jumps over the lazy dog, again and again, until the line runs out. "
        s = state { text = words:rep(4), width = 300, style = "bodyMedium", font = "", size = 0 }
        same = Text { text = function() return s.text end, wrap = true, style = function() return s.style end,
                      font = function() return s.font end, size = function() return s.size end }
        function build()
            kept = Probe { same }
            fresh = Probe { Text { text = s.text, wrap = true, style = s.style, font = s.font, size = s.size } }
            root = Column { width = s.width, kept, fresh }
        end
        build())");
    ImVec2 last{};
    const auto step = [&](std::string_view change, const std::function<void()>& between = {}) {
        if (!change.empty()) run(change);
        if (between) between();
        run("build()");
        m_h.renderFrames("root", 3);
        const ImVec2 kept = size("kept"), fresh = size("fresh");
        EXPECT_EQ(kept.x, fresh.x) << change;
        EXPECT_EQ(kept.y, fresh.y) << change;
        EXPECT_TRUE(kept.x != last.x || kept.y != last.y) << "nothing changed: " << change;
        last = kept;
    };
    step("");
    step("s.text = s.text:sub(1, 150)");
    step("s.text = s.text .. ' and many more words to wrap over one more line at the least'");
    step("s.width = 200");
    step("s.font = 'medium'");
    step("s.style = 'titleLarge'");
    step("theme { fontScale = 1.3 }", [] { applyPendingTheme(); });
    step("s.size = 23");
    step("", [] {
        setZoom(1.5f);
        reapplyTheme();
    });
    EXPECT_TRUE(luaui::errors().empty());
}

} // namespace

// As many lines as ImGui counts: a trailing '\n' starts none, nor does one followed only by characters that take no
// room (a '\r'), wrapped or not.
TEST_F(WrapCacheTest, CountsTheLinesImGuiCounts) {
    for (const std::string_view s :
         {"abc\n\r", "abc\r\n\r", "abc\n\r\r", "abc\n", "abc\n\n", "abc\n\n\r", "\r", "", "abc\n d", "abc def\r"}) {
        for (const float width : {0.0f, 1000.0f, 1.0f}) {
            const float imgui = ImGui::CalcTextSize(s.data(), s.data() + s.size(), false, width).y;
            EXPECT_EQ(static_cast<float>(lines(s, width).size()) * ImGui::GetFontSize(), imgui)
                << width << ": " << testing::PrintToString(std::string{s});
        }
    }
}
