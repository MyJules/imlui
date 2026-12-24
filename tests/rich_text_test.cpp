// A Text with parts, links and a selection (imlui.text.rich_text) through the headless frame: its size next to a
// plain Text's, what its properties take, links under the pointer and the keyboard, selecting with the mouse, the
// keyboard and a finger, what is copied, and what a change, a reload and a scroll do to a selection.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.controls;
import imlui.input.key_label;
import imlui.lua.errors;
import imlui.runtime.touch_scroll;
import imlui.skin;
import imlui.skin.material;
import imlui.test.headless_frame;
import imlui.test.scoped_skins;
import imlui.text.rich_text;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.ui.elements.text;

using namespace imlui;

namespace {

struct Look {
    const char* design;
    float scale;
};

class RichTextTest : public ::testing::Test {
protected:
    void SetUp() override { start({"material", 1.0f}); }
    void TearDown() override { stop(); }

    void start(Look look) {
        luaui::clearErrors();
        setContentScale(look.scale);
        m_h = std::make_unique<test::HeadlessFrame>(test::HeadlessFrame::Options{
            .width = 800.0f * look.scale, .height = 1000.0f * look.scale, .builtins = true});
        run(std::format("theme {{ design = '{}' }}", look.design));
        applyPendingTheme();
        reapplyTheme();
    }
    void stop() {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        setTheme(Theme{});
        applyPendingTheme();
        m_h.reset();
        touch::reset();
        setContentScale(1.0f);
    }
    /// The test under both designs and at three scales.
    void everyLook(const std::function<void()>& test) {
        for (const Look look : {Look{"material", 1.0f}, {"material", 1.5f}, {"fluent", 1.0f}, {"fluent", 2.0f}}) {
            SCOPED_TRACE(std::format("{} at {}", look.design, look.scale));
            stop();
            start(look);
            test();
        }
    }

    void run(std::string_view code) { ASSERT_EQ(m_h->run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h->run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    void frames(int n = 1) { m_h->renderFrames("root", n); }
    /// Builds `root` with the text `t` in it.
    void show(std::string_view code) {
        run(code);
        frames(3);
    }
    /// The value of a Lua expression, as a string.
    std::string read(std::string_view expression) {
        EXPECT_EQ(m_h->run(std::format("out = tostring({})", expression)), "");
        m_h->pushName("out");
        std::string value{lua::tostring(m_h->state(), -1)};
        lua::pop(m_h->state());
        return value;
    }
    std::string selected(std::string_view id = "t") { return read(std::format("ids['{}']:selectedText()", id)); }
    /// The pixel position of character `offset` of the one-line text `s` in `t`, a little down its line.
    ImVec2 at(std::string_view s, std::size_t offset, TextStyle style = TextStyle::BodyLarge) {
        const ImVec2 min = topLeft();
        const float x = font(style)->CalcTextSizeA(linePixels(style), 3.4e38f, 0.0f, s.data(), s.data() + offset).x;
        return {min.x + x + 0.5f, min.y + linePixels(style) * 0.5f};
    }
    ImVec2 topLeft(std::string_view id = "t") { return pair(std::format("rectOf(ids['{}'])", id), "x", "y"); }
    ImVec2 sizeOf(std::string_view id) { return pair(std::format("rectOf(ids['{}'])", id), "width", "height"); }
    /// Two fields of a Lua table, dp, in pixels.
    ImVec2 pair(std::string_view table, std::string_view a, std::string_view c) {
        std::istringstream in{read(std::format("(function(r) return r.{} .. ' ' .. r.{} end)({})", a, c, table))};
        float x = 0, y = 0;
        in >> x >> y;
        return {x * dpiScale(), y * dpiScale()};
    }

    void mouse(ImVec2 p, std::optional<bool> down = std::nullopt) {
        run(std::format("native.injectMouse({}, {}{})", p.x, p.y, down ? (*down ? ", true" : ", false") : ""));
        frames();
    }
    void press(ImVec2 p) {
        mouse(p);
        mouse(p, true);
    }
    void click(ImVec2 p) {
        press(p);
        mouse(p, false);
    }
    /// So that the next click isn't a double one.
    void pause() {
        m_h->advanceTime(1.0);
        frames(40);
    }
    void drag(ImVec2 from, ImVec2 to) {
        press(from);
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
        run("native.injectKey('F12', false)"); // the modifiers up
        frames();
    }
    void finger(std::string_view phase, ImVec2 p) {
        run(std::format("native.injectTouch(1, '{}', {}, {})", phase, p.x, p.y));
        frames();
    }
    [[nodiscard]] static std::string clipboard() { return test::HeadlessFrame::clipboardText(); }

    std::unique_ptr<test::HeadlessFrame> m_h;
};

constexpr std::string_view fox = "The quick brown fox jumps";

/// The keys each menu item was drawn with by the KeysSkin, by its id ("##copy").
std::map<std::string, std::string> drawnKeys;

/// Material, recording the keys of the menu items it draws.
class KeysSkin final : public MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return "keys"; }
    bool menuItem(const char* id, const MenuItemOptions& o) const override {
        drawnKeys[id] = std::string{o.keys};
        return MaterialSkin::menuItem(id, o);
    }
};

} // namespace

// ---------------------------------------------------------------- the paragraph

TEST_F(RichTextTest, PartsThatLookAlikeTakeThePlainTextsSize) {
    everyLook([&] {
        show(R"(
            local long = "A paragraph that wraps a few times, with\na line break, and (some) punctuation: 3.14, é."
            local function parts() return { long:sub(1, 13), long:sub(14, 37), { text = long:sub(38) } } end
            root = Column { width = 300,
                Text { id = "plain", long, wrap = true }, Text { id = "rich", spans = parts(), wrap = true },
                Text { id = "sel", long, wrap = true, selectable = true },
                Text { id = "plain1", long }, Text { id = "rich1", spans = parts() },
                Text { id = "plainE", "to the end", align = "end" },
                Text { id = "richE", spans = { "to the ", "end" }, align = "end" },
                Text { id = "plainB", "cut in its box", width = 60 },
                Text { id = "richB", spans = { "cut in ", "its box" }, width = 60 },
                Text { id = "plainW", long, width = 120, wrap = true },
                Text { id = "richW", spans = parts(), width = 120, wrap = true },
                Text { id = "plain0", " " }, Text { id = "rich0", " ", selectable = true },
            })");
        for (const auto& [plain, rich] :
             std::initializer_list<std::pair<const char*, const char*>>{{"plain", "rich"},
                                                                        {"plain", "sel"},
                                                                        {"plain1", "rich1"},
                                                                        {"plainE", "richE"},
                                                                        {"plainB", "richB"},
                                                                        {"plainW", "richW"},
                                                                        {"plain0", "rich0"}}) {
            const ImVec2 a = sizeOf(plain), b = sizeOf(rich);
            EXPECT_NEAR(a.x, b.x, 1.01f) << rich; // a box's rect is whole
            EXPECT_NEAR(a.y, b.y, 0.01f) << rich;
        }
    });
}

TEST_F(RichTextTest, SpansTakeStringsAndTables) {
    show(R"(
        root = Column { Text { id = "t", selectable = true, spans = {
            "plain ", 12, { " bold", bold = true }, { text = " code", code = true, size = 12 },
            { " all", font = "medium", color = "primary/0.5", background = "#ff0000", underline = true,
              strikethrough = true, link = "x" },
        } } })");
    run("ids.t:selectAll()");
    EXPECT_EQ(selected(), "plain 12 bold code all");
    check("#ids.t.spans == 5");
}

TEST_F(RichTextTest, WrongSpansAreReportedWithTheirPlace) {
    const auto error = [&](std::string_view spans) {
        luaui::clearErrors();
        show(std::format("root = Column {{ Text {{ spans = {} }} }}", spans));
        std::string out = luaui::errors().empty() ? "" : luaui::errors().front();
        luaui::clearErrors();
        return out;
    };
    EXPECT_NE(error("{ 'a', true }").find("spans[2]"), std::string::npos);
    EXPECT_NE(error("{ { bold = true } }").find("spans[1][1]"), std::string::npos);
    EXPECT_NE(error("{ { 'a', color = 'pirmary' } }").find("spans[1].color"), std::string::npos);
    EXPECT_NE(error("{ { 'a', size = 'big' } }").find("spans[1].size"), std::string::npos);
    EXPECT_NE(error("{ { 'a', bold = function() return true end } }").find("spans[1].bold"), std::string::npos);
    EXPECT_NE(error("'a'").find("spans"), std::string::npos);
    EXPECT_EQ(error("{ 'a' }"), "");
}

TEST_F(RichTextTest, ABindingChangesTheSpans) {
    show(R"(
        n = 1
        root = Column { Text { id = "t", selectable = true,
            spans = function() return { "n is ", { tostring(n), bold = true, color = n > 1 and "error" or nil } } end } })");
    const float narrow = sizeOf("t").x;
    run("n = 1000");
    frames(2);
    EXPECT_GT(sizeOf("t").x, narrow);
    run("ids.t:selectAll()");
    EXPECT_EQ(selected(), "n is 1000");
    run("ids.t.spans = nil; ids.t.text = 'plain again'");
    frames(2);
    run("ids.t:selectAll()");
    EXPECT_EQ(selected(), "plain again");
}

// Like plain text: whatever bytes come, it draws; what is copied is valid.
TEST_F(RichTextTest, AnyBytesAreText) {
    show(R"lua(
        root = Column { Text { id = "t", selectable = true, spans = { "a\xff\xe2\x82", "b\0c", "\xf0\x9f\x98\x80" } },
                        Text { id = "m", "**\xff** [\0](\xfe)", format = "markdown" } })lua");
    run("ids.t:selectAll()");
    run("ids.t:copy()");
    EXPECT_TRUE(clipboard().starts_with("a\xEF\xBF\xBD"));
    EXPECT_TRUE(clipboard().ends_with("c\xF0\x9F\x98\x80")) << clipboard();
    EXPECT_NE(clipboard().find("b\xEF\xBF\xBD"
                               "c"),
              std::string::npos);
    check("utf8.len(ids.t:selectedText()) ~= nil");
}

// ---------------------------------------------------------------- links

TEST_F(RichTextTest, ALinkReportsItsTarget) {
    everyLook([&] {
        show(R"(
            clicked = {}
            root = Column { Text { id = "t", spans = { "The ", { "quick", link = "https://a" }, " brown ",
                                                       { "fox", link = "b" } },
                                   onLinkClicked = function(self, link) clicked[#clicked + 1] = link end } })");
        click(at(fox, 1));
        check("#clicked == 0");
        click(at(fox, 6));
        check("#clicked == 1 and clicked[1] == 'https://a'");
        mouse(at(fox, 6));
        EXPECT_EQ(ImGui::GetCurrentContext()->MouseCursor, ImGuiMouseCursor_Hand);
        // A press that leaves the link is no click.
        press(at(fox, 17));
        mouse(at(fox, 1), false);
        check("#clicked == 1");
        click(at(fox, 17));
        check("clicked[2] == 'b'");
        EXPECT_TRUE(test::HeadlessFrame::openedUrls().empty()); // nothing opens by itself
    });
}

TEST_F(RichTextTest, AWrappedLinkIsOneLink) {
    show(R"(
        clicked = 0
        root = Column { width = 110,
            Text { id = "t", wrap = true, spans = { "See ", { "the ", link = "x" }, { "wrapped", link = "x", bold = true },
                                                    { " link text", link = "x" }, " ok" },
                   onLinkClicked = function(self, link) clicked = clicked + 1 end },
            Button { id = "after", "After" } })");
    const ImVec2 min = topLeft(), size = sizeOf("t");
    ASSERT_GT(size.y, dp(40));              // two lines at least
    click({min.x + dp(45), min.y + dp(8)}); // on the first line
    check("clicked == 1");
    click({min.x + dp(10), min.y + dp(32)}); // on the second
    check("clicked == 2");
    click({min.x + dp(5), min.y + dp(8)}); // "See": in the box around both, not in the link
    check("clicked == 2");
    // One stop of the keyboard, though it has three parts on two lines.
    key("Tab");
    mouse({min.x + dp(5), min.y + dp(8)});
    EXPECT_NE(ImGui::GetCurrentContext()->MouseCursor, ImGuiMouseCursor_Hand); // focused, not under the pointer
    key("Enter");
    check("clicked == 3");
    key("Space");
    check("clicked == 4");
    run("afterClicked = 0; ids.after.onClicked = function() afterClicked = afterClicked + 1 end");
    key("Tab");
    key("Space");
    check("clicked == 4 and afterClicked == 1");
}

TEST_F(RichTextTest, ADisabledTextsLinksAndSelectionAreOff) {
    show(R"(
        clicked = 0
        root = Column { Text { id = "t", enabled = false, selectable = true,
                               spans = { { "quick", link = "x" }, " brown fox" },
                               onLinkClicked = function() clicked = clicked + 1 end } })");
    click(at("quick brown fox", 2));
    drag(at("quick brown fox", 7), at("quick brown fox", 12));
    check("clicked == 0");
    EXPECT_EQ(selected(), "");
}

TEST_F(RichTextTest, OpenUrlGoesThroughThePlatform) {
    show(R"lua(root = Column { Text { id = "t", "[a](https://example.com)", format = "markdown",
                                   onLinkClicked = function(_, link) opened = ui.openUrl(link) end } })lua");
    click(at("a", 0));
    check("opened == true");
    EXPECT_EQ(test::HeadlessFrame::openedUrls(), std::vector<std::string>{"https://example.com"});
    EXPECT_NE(m_h->run("ui.openUrl(nil)"), "");
    EXPECT_NE(m_h->run("ui.openUrl('')"), "");
}

// ---------------------------------------------------------------- selecting with the mouse

TEST_F(RichTextTest, ADragSelectsAndCtrlCCopies) {
    everyLook([&] {
        show(std::format("root = Column {{ Text {{ id = 't', '{}', selectable = true }} }}", fox));
        drag(at(fox, 4), at(fox, 15));
        EXPECT_EQ(selected(), "quick brown");
        key("C", true);
        EXPECT_EQ(clipboard(), "quick brown");
        drag(at(fox, 15), at(fox, 4)); // the other way
        EXPECT_EQ(selected(), "quick brown");
        mouse(at(fox, 4));
        EXPECT_EQ(ImGui::GetCurrentContext()->MouseCursor, ImGuiMouseCursor_TextInput);
    });
}

TEST_F(RichTextTest, AClickDeselectsAndShiftClickExtends) {
    show(std::format("root = Column {{ Text {{ id = 't', '{}', selectable = true }} }}", fox));
    click(at(fox, 4));
    EXPECT_EQ(selected(), "");
    pause();
    run("native.injectKey('F12', false, false, true)"); // Shift down
    click(at(fox, 9));
    EXPECT_EQ(selected(), "quick");
    pause();
    click(at(fox, 0)); // around the same end
    EXPECT_EQ(selected(), "The ");
    run("native.injectKey('F12', false)");
    pause();
    click(at(fox, 9));
    frames(2);
    EXPECT_EQ(selected(), "");
}

TEST_F(RichTextTest, DoubleAndTripleClicksSelectWordsAndParagraphs) {
    show(R"(root = Column { width = 300, Text { id = "t", selectable = true, wrap = true,
            "don't stop_it (now): a second line of the first paragraph\nThe second paragraph" } })");
    const std::string_view line = "don't stop_it (now): a";
    click(at(line, 1));
    click(at(line, 1));
    EXPECT_EQ(selected(), "don't");
    click(at(line, 1));
    EXPECT_EQ(selected(), "don't stop_it (now): a second line of the first paragraph");
    pause();
    // Held after the second click, a drag goes by words.
    click(at(line, 8));
    press(at(line, 8));
    EXPECT_EQ(selected(), "stop_it");
    mouse(at(line, 16));
    EXPECT_EQ(selected(), "stop_it (now");
    mouse(at(line, 2));
    EXPECT_EQ(selected(), "don't stop_it");
    mouse(at(line, 2), false);
    EXPECT_EQ(selected(), "don't stop_it");
}

TEST_F(RichTextTest, AWordOfTwoPartsIsOneWord) {
    show(
        R"(root = Column { Text { id = "t", selectable = true, spans = { "one tw", { "o", bold = true }, " three" } } })");
    click(at("one two", 5));
    click(at("one two", 5));
    EXPECT_EQ(selected(), "two");
}

// The wrapping isn't in the text: what is copied has the line breaks it was given, and the blanks the lines ended at.
TEST_F(RichTextTest, WrappedLinesCopyWithoutBreaks) {
    show(R"(
        text = "Some words that wrap over a few lines,  with two blanks\n\nand an empty line."
        root = Column { width = 120, Text { id = "t", selectable = true, wrap = true, text } })");
    const ImVec2 min = topLeft(), size = sizeOf("t");
    ASSERT_GT(size.y, dp(100));
    drag({min.x + 1, min.y - 3}, {min.x + 1, min.y - 3});
    press({min.x + 1, min.y + 4});
    mouse({min.x + 30, min.y + size.y * 0.5f});
    mouse({min.x + 5, min.y + size.y + 30}); // below the text: to its end
    mouse({min.x + 5, min.y + size.y + 30}, false);
    key("C", true);
    EXPECT_EQ(clipboard(), read("text"));
}

TEST_F(RichTextTest, AClickElsewhereDeselectsAfterItsHandler) {
    show(R"(
        seen = nil
        root = Column { Text { id = "t", "The quick", selectable = true }, Text { id = "u", "Another", selectable = true },
                        Button { id = "b", "Copy", onClicked = function() seen = ids.t:selectedText(); ids.t:copy() end } })");
    run("ids.t:selectAll()");
    frames();
    const ImVec2 b = topLeft("b");
    click({b.x + 20, b.y + 10});
    check("seen == 'The quick'");
    EXPECT_EQ(clipboard(), "The quick");
    frames(3);
    EXPECT_EQ(selected(), "");
    // One text has a selection at a time.
    run("ids.t:selectAll()");
    frames();
    run("ids.u:selectAll()");
    frames(2);
    EXPECT_EQ(selected("t"), "");
    EXPECT_EQ(selected("u"), "Another");
    run("ids.u:clearSelection()");
    EXPECT_EQ(selected("u"), "");
    check("ids.u:copy() == false");
}

TEST_F(RichTextTest, ADragFromALinkSelectsInsteadOfOpening) {
    show(R"(
        clicked = 0
        root = Column { Text { id = "t", selectable = true, spans = { { "The quick", link = "x" }, " brown fox jumps" },
                               onLinkClicked = function() clicked = clicked + 1 end } })");
    drag(at(fox, 4), at(fox, 15));
    EXPECT_EQ(selected(), "quick brown");
    check("clicked == 0");
    click(at(fox, 2));
    check("clicked == 1");
}

// A click on the text of a clickable card is the card's; a drag selects and isn't a click.
TEST_F(RichTextTest, InAClickableCardAClickIsTheCards) {
    everyLook([&] {
        show(std::format(R"(
            cards = 0
            root = Column {{ Card {{ width = 400, onClicked = function() cards = cards + 1 end,
                                     Text {{ id = "t", "{}", selectable = true }} }},
                             Column {{ onClicked = function() columns = (columns or 0) + 1 end,
                                       Text {{ id = "u", "{}", selectable = true }} }} }})",
                         fox, fox));
        click(at(fox, 6));
        frames(2);
        check("cards == 1");
        EXPECT_EQ(selected(), "");
        pause();
        drag(at(fox, 4), at(fox, 15));
        EXPECT_EQ(selected(), "quick brown");
        check("cards == 1");
        const ImVec2 u = topLeft("u");
        click({u.x + dp(10), u.y + dp(8)});
        frames(2);
        check("columns == 1");
        drag({u.x + dp(1), u.y + dp(8)}, {u.x + dp(100), u.y + dp(8)});
        check("columns == 1 and #ids.u:selectedText() > 4");
    });
}

// ---------------------------------------------------------------- the keyboard and the menu

TEST_F(RichTextTest, ShiftAndTheArrowsExtend) {
    show(R"(root = Column { Button { id = "b", "Before" },
        Text { id = "t", selectable = true, "The quick brown\nf\xc3\xb6x jumps" }, Button { "After" } })");
    const std::string_view line = "The quick brown";
    click(at(line, 4));
    key("RightArrow", false, true);
    key("RightArrow", false, true);
    EXPECT_EQ(selected(), "qu");
    key("RightArrow", true, true);
    EXPECT_EQ(selected(), "quick");
    key("End", false, true);
    EXPECT_EQ(selected(), "quick brown");
    key("DownArrow", false, true);
    EXPECT_EQ(selected(), "quick brown\nf\xC3\xB6x jumps");
    key("UpArrow", false, true);
    key("Home", false, true);
    EXPECT_EQ(selected(), "The ");
    key("End", true, true);
    EXPECT_EQ(selected(), "quick brown\nf\xC3\xB6x jumps");
    for (int i = 0; i < 7; ++i)
        key("LeftArrow", false, true);
    EXPECT_EQ(selected(), "quick brown\nf\xC3\xB6"); // a character is never cut
    key("LeftArrow", false, true);
    EXPECT_EQ(selected(), "quick brown\nf");
    key("LeftArrow", true, true);
    key("LeftArrow", true, true);
    EXPECT_EQ(selected(), "quick ");
    key("A", true);
    EXPECT_EQ(selected(), "The quick brown\nf\xC3\xB6x jumps");
}

TEST_F(RichTextTest, TheContextMenuCopiesAndSelects) {
    everyLook([&] {
        show(std::format("root = Column {{ Text {{ id = 't', '{}', selectable = true }} }}", fox));
        const auto rightClick = [&](ImVec2 p) {
            mouse(p);
            ImGui::GetIO().AddMouseButtonEvent(1, true);
            frames();
            ImGui::GetIO().AddMouseButtonEvent(1, false);
            frames(20);
        };
        const ImVec2 p = at(fox, 6);
        rightClick(p);
        ASSERT_TRUE(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel));
        // With the keyboard: Copy is off without a selection, Select all is the one to choose.
        key("DownArrow");
        key("Enter");
        frames(20);
        if (selected().empty()) { // the first item had the focus already
            rightClick(p);
            key("Enter");
            frames(20);
        }
        EXPECT_EQ(selected(), fox);
        rightClick(p);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        ASSERT_GT(g.OpenPopupStack.Size, 0);
        const ImGuiWindow* menu = g.OpenPopupStack.back().Window;
        ASSERT_NE(menu, nullptr);
        EXPECT_NEAR(menu->Pos.x, p.x, dp(24)); // at the pointer
        click({menu->Pos.x + dp(30), menu->Pos.y + dp(24)});
        frames(20);
        EXPECT_EQ(clipboard(), fox);
        EXPECT_EQ(selected(), fox); // the menu's clicks keep the selection
    });
}

// The default menu's keys are the chords the text handles, labelled as keyLabel() labels them where the app runs (a
// MenuItem's are): a window's keycaps, a terminal's.
TEST_F(RichTextTest, TheContextMenusKeysAreLabelledWhereTheAppRuns) {
    const test::ScopedSkins skins;
    registerSkin("keys", [] { return std::make_unique<KeysSkin>(); });
    run("theme { design = 'keys' }");
    applyPendingTheme();
    for (const bool characters : {false, true}) {
        SCOPED_TRACE(characters ? "in a terminal" : "in a window");
        drawnKeys.clear();
        m_h->renderer().setCharacters(characters);
        show(std::format("root = Column {{ Text {{ id = 't{}', '{}', selectable = true }} }}", characters, fox));
        const ImVec2 t = topLeft(std::format("t{}", characters));
        mouse({t.x + dp(10), t.y + dp(8)});
        ImGui::GetIO().AddMouseButtonEvent(1, true);
        frames();
        ImGui::GetIO().AddMouseButtonEvent(1, false);
        frames(5);
        const KeyLabelOptions options = currentKeyLabelOptions(characters);
        EXPECT_EQ(drawnKeys["##copy"], keyLabel({.chord = text::RichText::copyChord}, options));
        EXPECT_EQ(drawnKeys["##all"], keyLabel({.chord = text::RichText::selectAllChord}, options));
        EXPECT_EQ(drawnKeys["##all"], "Ctrl+A"); // the same in both: Ctrl with a letter is a keycap in a terminal too
        key("Escape");
    }
    m_h->renderer().setCharacters(false);
    setTheme(Theme{});
    applyPendingTheme();
}

TEST_F(RichTextTest, AMenuOfTheAppsOwnReplacesIt) {
    show(R"(
        root = Column { Text { id = "t", "The quick", selectable = true, menu = Menu {
                            MenuItem { "Kopieren", onClicked = function() ids.t:selectAll(); ids.t:copy() end } } },
                        Text { id = "none", "Without", selectable = true, menu = false } })");
    const auto rightClick = [&](ImVec2 p) {
        mouse(p);
        ImGui::GetIO().AddMouseButtonEvent(1, true);
        frames();
        ImGui::GetIO().AddMouseButtonEvent(1, false);
        frames(20);
    };
    const ImVec2 none = topLeft("none");
    rightClick({none.x + 5, none.y + 5});
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    EXPECT_EQ(g.OpenPopupStack.Size, 0);
    rightClick(at("The quick", 2));
    ASSERT_EQ(g.OpenPopupStack.Size, 1);
    const ImGuiWindow* menu = g.OpenPopupStack.back().Window;
    click({menu->Pos.x + dp(30), menu->Pos.y + dp(24)});
    frames(20);
    EXPECT_EQ(clipboard(), "The quick");
    EXPECT_EQ(g.OpenPopupStack.Size, 0);
}

// ---------------------------------------------------------------- scrolling and fingers

TEST_F(RichTextTest, ADragPastTheViewScrollsIt) {
    show(R"(
        lines = {}
        for i = 1, 200 do lines[i] = "line " .. i end
        root = Column { ScrollView { id = "view", width = 300, height = 200, contentY = 0,
                                     Text { id = "t", table.concat(lines, "\n"), selectable = true } } })");
    const ImVec2 view = topLeft("view");
    press({view.x + 40, view.y + 20});
    mouse({view.x + 40, view.y + 260});
    frames(30);
    check("ids.view.contentY > 100");
    const std::string some = selected();
    EXPECT_TRUE(some.ends_with("line") || some.contains("line 12")) << some;
    frames(30);
    EXPECT_GT(selected().size(), some.size());
    mouse({view.x + 40, view.y + 260}, false);
    const std::string done = selected();
    frames(10);
    EXPECT_EQ(selected(), done);
    // Scrolled out of sight, it stays, and the wheel doesn't change it.
    run("ids.view.contentY = 0");
    frames(5);
    EXPECT_EQ(selected(), done);
}

TEST_F(RichTextTest, AFingerScrollsTapsAndSelectsWithALongPress) {
    everyLook([&] {
        show(R"(
            root = Column { ScrollView { id = "view", width = 300, height = 200, contentY = 0,
                Text { id = "t", "The quick brown fox jumps", selectable = true }, Column { height = 800 } } })");
        // A drag scrolls and selects nothing.
        const ImVec2 p = at(fox, 6);
        const float d = dp(1);
        finger("down", p);
        for (int i = 1; i <= 8; ++i)
            finger("move", {p.x, p.y - static_cast<float>(i) * 6 * d});
        finger("up", {p.x, p.y - 48 * d});
        check("ids.view.contentY > 10");
        EXPECT_EQ(selected(), "");
        m_h->advanceTime(3.0);
        frames(120);
        run("ids.view.contentY = 0");
        frames(3);

        // A long press selects the word, and a drag then goes on by words.
        finger("down", p);
        frames(20);
        EXPECT_EQ(selected(), "");
        frames(20);
        EXPECT_EQ(selected(), "quick");
        finger("move", at(fox, 12));
        finger("move", at(fox, 13));
        EXPECT_EQ(selected(), "quick brown");
        finger("up", at(fox, 13));
        check("ids.view.contentY == 0");
        frames(20);
        EXPECT_GT(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0); // Copy: there are no keys
        EXPECT_EQ(selected(), "quick brown");
    });
}

// ---------------------------------------------------------------- changes under a selection

TEST_F(RichTextTest, AChangeKeepsASelectionOfWhatStaysTheSame) {
    show(
        R"(log = "first line"; root = Column { Text { id = "t", selectable = true, text = function() return log end } })");
    run("ids.t:selectAll()");
    run("log = log .. '\\nsecond line'");
    frames(2);
    EXPECT_EQ(selected(), "first line");
    run("log = 'other'");
    frames(2);
    EXPECT_EQ(selected(), "");
    // While it is dragged.
    press(at("other", 1));
    mouse(at("other", 4));
    EXPECT_EQ(selected(), "the");
    run("log = ''");
    frames(2);
    EXPECT_EQ(selected(), "");
    mouse(at("", 0));
    mouse(at("", 0), false);
    frames(2);
    EXPECT_EQ(ImGui::GetCurrentContext()->ActiveId, 0u);
    run("log = 'x'");
    frames(2);
    run("ids.t.selectable = false");
    frames(2);
    run("ids.t:selectAll()");
    EXPECT_EQ(selected(), "");
}

TEST_F(RichTextTest, AReloadWhileSelectingStartsOver) {
    const std::string app = std::format("root = Column {{ Text {{ id = 't', '{}', selectable = true }} }}", fox);
    ASSERT_EQ(m_h->reload(app), "");
    frames(3);
    press(at(fox, 4));
    mouse(at(fox, 12));
    EXPECT_FALSE(selected().empty());
    ASSERT_EQ(m_h->reload(app), "");
    frames(2);
    mouse(at(fox, 15));
    mouse(at(fox, 15), false);
    frames(2);
    EXPECT_EQ(ImGui::GetCurrentContext()->ActiveId, 0u);
    pause();
    drag(at(fox, 4), at(fox, 9));
    EXPECT_EQ(selected(), "quick");
}

// A hundred thousand characters, wrapped: a frame draws the lines in view, not the text.
TEST_F(RichTextTest, ALongTextDrawsItsVisibleLines) {
    show(R"(
        words = {}
        for i = 1, 20000 do words[i] = "word" .. (i % 10) end
        root = Column { ScrollView { id = "view", width = 400, height = 200, contentY = 0,
                                     Text { id = "t", table.concat(words, " "), wrap = true, selectable = true } } })");
    run("ids.t:selectAll()");
    run("ids.view.contentY = 5000");
    frames(3);
    int vertices = 0;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        vertices += list->VtxBuffer.Size;
    EXPECT_LT(vertices, 10000);
    EXPECT_EQ(selected().size(), 20000u * 6 - 1);
    // Without a wrap, one line far wider than the view.
    run("ids.t.wrap = false; ids.view.contentY = 0");
    frames(3);
    vertices = 0;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        vertices += list->VtxBuffer.Size;
    EXPECT_LT(vertices, 10000);
}

TEST_F(RichTextTest, PlainTextHasNoneOfIt) {
    show("root = Column { Text { id = 't', 'plain' }, Text { id = 'u', 'x', spans = {}, format = 'plain' } }");
    check("ids.t.selectable == nil or ids.t.selectable == false");
    run("ids.t:selectAll()");
    EXPECT_EQ(selected(), "");
    check("ids.t:copy() == false");
}

namespace {

constexpr ImU32 inkRed = imgui::col32(255, 0, 0), inkGreen = imgui::col32(0, 255, 0);

/// The box of what the last frame drew in `color` between the heights `top` and `bottom` (pixels).
ImRect inked(ImU32 color, float top = -1.0e9f, float bottom = 1.0e9f) {
    ImRect r{{1.0e9f, 1.0e9f}, {-1.0e9f, -1.0e9f}};
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer)
            if (v.col == color && v.pos.y >= top && v.pos.y <= bottom) r.Add(v.pos);
    return r;
}

} // namespace

// Wrapped text keeps its `align` on every line, plain and in parts: a short line and a long one end at the same x
// ("end"), or have the same middle, the middle of the width ("center").
TEST_F(RichTextTest, AWrappedTextKeepsItsAlignOnEveryLine) {
    int texts = 0; // each its own id: an element replaced keeps its id until it is gone
    everyLook([&] {
        for (const std::string_view align : {"end", "center"})
            for (const std::string_view content :
                 {"'Short line\\nA much longer second line here'",
                  "spans = { 'Short ', 'line\\nA much', ' longer second line here' }"}) {
                SCOPED_TRACE(std::format("{} {}", align, content));
                const std::string id = std::format("t{}", ++texts);
                show(std::format(R"(root = Column {{ width = 400,
                    Text {{ id = "{}", {}, wrap = true, align = "{}", color = "#ff0000" }} }})",
                                 id, content, align));
                const ImVec2 min = topLeft(id), size = sizeOf(id);
                const float middle = min.y + size.y * 0.5f;
                const ImRect first = inked(inkRed, min.y - 10.0f, middle);
                const ImRect second = inked(inkRed, middle, min.y + size.y + 10.0f);
                ASSERT_LT(first.Min.x, first.Max.x);
                ASSERT_LT(second.Min.x, second.Max.x);
                EXPECT_LT(first.GetWidth() + dp(40), second.GetWidth()); // two lines of different widths
                if (align == "end") {
                    EXPECT_NEAR(first.Max.x, second.Max.x, 1.01f);
                    EXPECT_NEAR(second.Max.x, min.x + dp(400), dp(3));
                } else {
                    EXPECT_NEAR(first.GetCenter().x, second.GetCenter().x, dp(3));
                    EXPECT_NEAR(second.GetCenter().x, min.x + dp(200), dp(3));
                }
            }
    });
}

// A ListItem's headline and supporting text in parts, as a Text's, in every design: the parts in their colors, each on
// its line of the row, the row as high as with plain text, and a long headline cut at the row's end.
TEST_F(RichTextTest, AListItemTakesSpans) {
    everyLook([&] {
        show(R"(root = Column { width = 300, spacing = 0,
            ListItem { id = "plain", "Headline", supportingText = "Supporting" },
            ListItem { id = "t", spans = { "Head", { "line", color = "#ff0000" } },
                       supportingSpans = { "Supp", { "orting", color = "#00ff00" } } },
            ListItem { id = "long", width = 160,
                       spans = { { "A headline far too long for the row it is in", color = "#ff0000" } } } })");
        const ImVec2 min = topLeft(), size = sizeOf("t");
        EXPECT_EQ(size.y, sizeOf("plain").y);
        const float middle = min.y + size.y * 0.5f;
        const ImRect head = inked(inkRed, min.y, min.y + size.y), supporting = inked(inkGreen);
        ASSERT_LT(head.Min.x, head.Max.x);
        ASSERT_LT(supporting.Min.x, supporting.Max.x);
        EXPECT_LT(head.Max.y, middle + dp(4));
        EXPECT_GT(supporting.Min.y, middle - dp(4));
        EXPECT_LT(supporting.Max.y, min.y + size.y);
        EXPECT_GT(head.Min.x, min.x + dp(8)); // after "Head", at the row's padding
        const ImVec2 longMin = topLeft("long"), longSize = sizeOf("long");
        const ImRect cut = inked(inkRed, longMin.y, longMin.y + longSize.y);
        ASSERT_LT(cut.Min.x, cut.Max.x);
        EXPECT_LT(cut.Max.x, longMin.x + longSize.x);
    });
}
