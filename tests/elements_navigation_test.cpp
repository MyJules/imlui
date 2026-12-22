// The navigation and content built-ins as typed elements, through the headless frame harness: props reaching
// the instances and the widgets, defaults, positional text, aliases, two-way write-back, signals from injected
// mouse and key input, the NavigationScope styles, the scrolling NavigationRail and the three forms of
// ModalNavigationDrawer's `open` (plain value, bind(), function binding).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.theme.typography;
import imlui.ui.elements.text;
import imlui.ui.elements.icon;
import imlui.ui.elements.link;
import imlui.ui.elements.divider;
import imlui.ui.elements.spacer;
import imlui.ui.elements.top_app_bar;
import imlui.ui.elements.navigation_item;
import imlui.ui.elements.navigation_bar;
import imlui.ui.elements.navigation_rail;
import imlui.ui.elements.modal_navigation_drawer;
import imlui.ui.elements.menu_bar;
import imlui.ui.elements.menu;
import imlui.ui.elements.menu_item;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.controls;
import imlui.types.props;
import imlui.widgets;
import imlui.skin;
import imlui.skin.material;

using namespace imlui;

namespace {

struct Rect {
    ImVec2 min, max;
    [[nodiscard]] ImVec2 center() const { return {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f}; }
    [[nodiscard]] float width() const { return max.x - min.x; }
    [[nodiscard]] float height() const { return max.y - min.y; }
};

/// Screen rects of the last frame, by element id (Probe children and Boxes).
std::map<std::string, Rect> rects;

/// A container that renders its children in a column and records each child's rect under its `id`.
class Probe final : public Element {
public:
    static void declare(TypeBuilder<Probe>&) {}
    void render(Frame& frame) override {
        frame.forEachChild([](Frame::Child& child) {
            child.render();
            if (child.isVisual()) rects[child.node().string("id")] = {ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
        });
    }
};

/// A fixed-size visual element that records its own rect under its `id` and counts its renders.
class Box final : public Element {
public:
    static void declare(TypeBuilder<Box>& type) {
        type.property("w", &Box::w, &Box::setW).property("h", &Box::h, &Box::setH);
    }
    void render(Frame& frame) override {
        ++m_renders;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::Dummy({m_w, m_h});
        rects[frame.node().string("id")] = {p, {p.x + m_w, p.y + m_h}};
    }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }
    [[nodiscard]] int renders() const { return m_renders; }

private:
    float m_w = 40.0f;
    float m_h = 40.0f;
    int m_renders = 0;
};

/// Its constructor throws: the element has no instance, so it counts as visual but renders nothing.
class Broken final : public Element {
public:
    static void declare(TypeBuilder<Broken>&) {}
    Broken() { throw std::runtime_error("broken on purpose"); }
    void render(Frame&) override {}
};

/// Whether a script error contains `part`.
bool hasError(std::string_view part) {
    return std::ranges::any_of(luaui::errors(),
                               [&](const std::string& e) { return e.find(part) != std::string::npos; });
}

class NavigationElementsTest : public ::testing::Test {
protected:
    void SetUp() override {
        rects.clear();
        m_h.registerType<Probe>("Probe");
        m_h.registerType<Box>("Box");
        m_h.registerType<Broken>("Broken");
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    /// Asserts a Lua expression (in the script environment) is true.
    void check(std::string_view expr) { EXPECT_EQ(m_h.run("assert(" + std::string{expr} + ")"), "") << expr; }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// A left click at (x, y): move, press, release, one frame each.
    void click(ImVec2 at) { m_h.click("root", at.x, at.y); }
    void pressEscape() {
        run(R"(ui.native.injectKey("Escape", true); ui.native.injectKey("Escape", false))");
        frames(3);
    }
    void expectNoErrors() { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// ------------------------------------------------------------------ content

TEST_F(NavigationElementsTest, TextTakesItsPropsAndPositionalTextAndLabelIsAnAlias) {
    run(R"(
        s = state { t = "bound" }
        root = Probe {
            Text { id = "plain" },
            Text { id = "positional", "hello" },
            Text { id = "styled", text = function() return s.t end, style = "titleMedium", color = "#FF0000",
                   wrap = true, align = "center" },
            Text { id = "label", "a label" },
        })");
    frames();
    const Text* plain = m_h.instance<Text>("plain");
    ASSERT_NE(plain, nullptr);
    EXPECT_EQ(plain->text(), "");
    EXPECT_EQ(plain->style(), TextStyle::BodyLarge);
    EXPECT_FALSE(plain->color().has_value());
    EXPECT_FALSE(plain->wrap());
    EXPECT_EQ(plain->align(), Align::Start);

    EXPECT_EQ(m_h.instance<Text>("positional")->text(), "hello");
    const Text* styled = m_h.instance<Text>("styled");
    EXPECT_EQ(styled->text(), "bound");
    EXPECT_EQ(styled->style(), TextStyle::TitleMedium);
    ASSERT_TRUE(styled->color().has_value());
    EXPECT_EQ(*styled->color(), (Color{1.0f, 0.0f, 0.0f, 1.0f}));
    EXPECT_TRUE(styled->wrap());
    EXPECT_EQ(styled->align(), Align::Center);
    ASSERT_NE(m_h.instance<Text>("label"), nullptr);
    EXPECT_EQ(m_h.instance<Text>("label")->text(), "a label");

    run(R"(s.t = "changed")");
    frames();
    EXPECT_EQ(m_h.instance<Text>("styled")->text(), "changed");
    // A non-empty text takes space; an empty one is a zero-width line.
    EXPECT_GT(rects["positional"].width(), 0.0f);
    expectNoErrors();
}

// A style is one of the TextStyle names: a typo is reported with the names, and the text keeps its style.
TEST_F(NavigationElementsTest, TextReportsAnUnknownStyle) {
    run(R"(root = Probe { Text { id = "t", "x", style = "titleSmall" } })");
    frames();
    run(R"(t.style = "titelSmall")");
    frames();
    EXPECT_EQ(m_h.instance<Text>("t")->style(), TextStyle::TitleSmall);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(R"(Text.style: TextStyle ('displayLarge'|)"), std::string::npos)
        << luaui::errors()[0];
    EXPECT_NE(luaui::errors()[0].find(R"(|'labelSmall') expected, got string "titelSmall")"), std::string::npos)
        << luaui::errors()[0];
}

TEST_F(NavigationElementsTest, IconIsNamedByItsPositionalIcon) {
    run(R"(
        root = Probe {
            Icon { id = "byIcon", icon = "star" },
            Icon { id = "positional", "search", size = 48, color = "#00FF00" },
            Icon { id = "empty" },
        })");
    frames();
    EXPECT_EQ(m_h.instance<Icon>("byIcon")->icon(), "star");
    const Icon* positional = m_h.instance<Icon>("positional");
    EXPECT_EQ(positional->icon(), "search");
    EXPECT_FLOAT_EQ(positional->size(), 48.0f);
    EXPECT_EQ(positional->color(), (Color{0.0f, 1.0f, 0.0f, 1.0f}));
    const Icon* empty = m_h.instance<Icon>("empty");
    EXPECT_EQ(empty->icon(), "");
    EXPECT_FLOAT_EQ(empty->size(), 24.0f);
    EXPECT_FALSE(empty->color().has_value());
    expectNoErrors();
}

// draw::drawIcon skips a size below a pixel (ImGui asserts on it) and caps a huge one.
TEST_F(NavigationElementsTest, IconOfAnyNumericSizeRendersWithoutAborting) {
    run(R"(
        root = Probe {
            Icon { "star", size = 0 }, Icon { "star", size = -8 }, Icon { "star", size = 0/0 },
            Icon { "star", size = 0.01 }, Icon { "star", size = 1e9 }, Icon { "star", size = 1/0 },
        })");
    frames(2);
    expectNoErrors();
}

TEST_F(NavigationElementsTest, LinkDefaultsItsUrlToTheText) {
    run(R"(root = Probe { Link { id = "a", "https://example.com" }, Link { id = "b", text = "Docs", url = "https://x.y" } })");
    frames();
    EXPECT_EQ(m_h.instance<Link>("a")->text(), "https://example.com");
    EXPECT_FALSE(m_h.instance<Link>("a")->url().has_value());
    EXPECT_EQ(m_h.instance<Link>("b")->url(), "https://x.y");
    EXPECT_GT(rects["a"].width(), 0.0f);
    expectNoErrors();
}

// A "##" in a control's text is text: the control shows (and is as wide as) all of it, not the part before it.
TEST_F(NavigationElementsTest, AHashPairInALabelIsShown) {
    for (const char* type : {"Button", "Checkbox", "Switch", "RadioButton", "Chip", "Link"}) {
        rects.clear();
        run(std::format(R"(root = Probe {{ {0} {{ id = "cut{0}", "Issue number " }},
                                           {0} {{ id = "whole{0}", "Issue number ##42" }} }})",
                        type));
        frames(2);
        EXPECT_GT(rects[std::format("whole{}", type)].width(), rects[std::format("cut{}", type)].width() + 10.0f)
            << type;
    }
    expectNoErrors();
}

// A control's text set at run time shows from the next frame (the label it hands ImGui is kept with it, made again
// when the text is set), the control as wide as the new text, and a click still reaches it: its item is the same.
TEST_F(NavigationElementsTest, AControlsNewTextShowsAndTheControlStaysClickable) {
    struct Case {
        const char* type;
        const char* props;   ///< what tells a click reached it
        const char* clicked; ///< the Lua check that it did
    };
    const Case cases[] = {
        {"Button", "onClicked = function() s.hits = s.hits + 1 end", "s.hits == 1"},
        {"Chip", "onClicked = function() s.hits = s.hits + 1 end", "s.hits == 1"},
        {"RadioButton", "onClicked = function() s.hits = s.hits + 1 end", "s.hits == 1"},
        {"Checkbox", "checked = bind(s, 'on')", "s.on == true"},
        {"Switch", "checked = bind(s, 'on')", "s.on == true"},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.type);
        rects.clear();
        // An id of the type's own: the last case's control keeps its id until it is collected.
        const std::string id = std::format("its{}", c.type);
        run(std::format(R"(s = state {{ hits = 0, on = false }}
                           root = Probe {{ {} {{ id = "{}", "OK", {} }} }})",
                        c.type, id, c.props));
        frames(2);
        const float before = rects[id].width();
        run(std::format(R"(ids.{}.text = "A label much longer than the first one")", id));
        frames(2);
        EXPECT_GT(rects[id].width(), before + 40.0f);
        click(rects[id].center());
        check(c.clicked);
        run(std::format(R"(ids.{}.text = "OK")", id));
        frames(2);
        EXPECT_FLOAT_EQ(rects[id].width(), before);
    }
    // A RadioGroup's options: each its own label, made again with the options.
    rects.clear();
    run(R"(s = state { v = "A" }
           root = Probe { RadioGroup { id = "g", options = { "A", "B" }, value = bind(s, "v") } })");
    frames(2);
    const float before = rects["g"].width();
    run(R"(ids.g.options = { "A", "A much longer second option" })");
    frames(2);
    EXPECT_GT(rects["g"].width(), before + 40.0f);
    click({rects["g"].min.x + 20.0f, rects["g"].min.y + 60.0f}); // the second 40dp row
    check(R"(s.v == "A much longer second option")");
    expectNoErrors();
}

// A Divider's text and a Link's text and url set at run time are the ones shown and opened; a "##" in the new text is
// still text (the escaped copy ImGui gets is made again when the text is set).
TEST_F(NavigationElementsTest, ADividersAndALinksNewTextShows) {
    const ImU32 textColor = widgets::col(skin().separatorTextColor());
    const auto glyphVertices = [&](const Rect& r) {
        int n = 0;
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const ImDrawVert& v : list->VtxBuffer)
                if (v.col == textColor && v.pos.y >= r.min.y - 1.0f && v.pos.y <= r.max.y + 1.0f) ++n;
        return n;
    };
    run(R"(root = Probe { Divider { id = "d", "Section" }, Link { id = "l", "Docs" } })");
    frames(2);
    const int section = glyphVertices(rects["d"]);
    EXPECT_GE(section, 7 * 4); // four a glyph (and the rule's, if it is drawn in that color)
    run(R"(ids.d.text = "Hi ##42")");
    frames(2);
    EXPECT_EQ(section - glyphVertices(rects["d"]), 4); // "Hi" and "##42": one glyph fewer, the space draws none

    std::vector<std::string>& opened = test::HeadlessFrame::openedUrls();
    opened.clear();
    const float before = rects["l"].width();
    click(rects["l"].center());
    run(R"(ids.l.url = "https://x.y")");
    frames(2);
    click(rects["l"].center());
    run(R"(ids.l.text = "Documentation ##2"; ids.l.url = nil)");
    frames(2);
    EXPECT_GT(rects["l"].width(), before + 40.0f);
    click(rects["l"].center());
    EXPECT_EQ(opened, (std::vector<std::string>{"Docs", "https://x.y", "Documentation ##2"}));
    expectNoErrors();
}

TEST_F(NavigationElementsTest, DividerTakesInsetsAnOrientationAndAText) {
    run(R"(
        root = Probe {
            Divider { id = "d" },
            Divider { id = "inset", inset = 16, insetEnd = 8 },
            Divider { id = "plain", inset = 4 },
            Divider { id = "titled", "Section" },
            Divider { id = "vertical", orientation = "vertical" },
        })");
    frames();
    EXPECT_FLOAT_EQ(m_h.instance<Divider>("d")->inset(), 0.0f);
    EXPECT_FLOAT_EQ(m_h.instance<Divider>("d")->insetEnd(), 0.0f);
    EXPECT_EQ(m_h.instance<Divider>("d")->orientation(), Orientation::Horizontal);
    EXPECT_FLOAT_EQ(m_h.instance<Divider>("inset")->inset(), 16.0f);
    EXPECT_FLOAT_EQ(m_h.instance<Divider>("inset")->insetEnd(), 8.0f);
    EXPECT_FLOAT_EQ(m_h.instance<Divider>("plain")->inset(), 4.0f);
    EXPECT_EQ(m_h.instance<Divider>("plain")->text(), "");
    EXPECT_EQ(m_h.instance<Divider>("titled")->text(), "Section");
    EXPECT_EQ(m_h.instance<Divider>("vertical")->orientation(), Orientation::Vertical);
    EXPECT_FLOAT_EQ(rects["vertical"].width(), 1.0f);
    EXPECT_GT(rects["titled"].height(), rects["plain"].height()); // the heading line is taller than a rule
    expectNoErrors();
}

TEST_F(NavigationElementsTest, SpacerTakesItsSizeAndFill) {
    run(R"(root = Probe { Spacer { id = "a", width = 30, height = 12 }, Spacer { id = "b", width = "fill" },
                          Spacer { id = "c" } })");
    frames();
    EXPECT_FLOAT_EQ(rects["a"].width(), 30.0f);
    EXPECT_FLOAT_EQ(rects["a"].height(), 12.0f);
    // A fill width is the available width here (the window's), a share in a Row; unset, 1px.
    EXPECT_FLOAT_EQ(rects["b"].width(), 800.0f - 2.0f * ImGui::GetStyle().WindowPadding.x);
    EXPECT_FLOAT_EQ(rects["c"].width(), 1.0f);
    expectNoErrors();
}

// ------------------------------------------------------------------ app bar, bar, rail

TEST_F(NavigationElementsTest, TopAppBarRightAlignsActionsAndEmitsOnNavigationClicked) {
    run(R"(
        navigations = 0
        root = Probe {
            TopAppBar { id = "bar", title = "Inbox", navigationIcon = "menu", width = 500,
                        onNavigationClicked = function(self) navigations = navigations + 1; assert(self == bar) end,
                        Box { id = "a1", w = 48, h = 48 }, Box { id = "a2", w = 40, h = 30 } },
            TopAppBar { id = "large", variant = "large", title = "Large" },
        })");
    frames(2); // actions are placed by their size on the last frame
    const TopAppBar* bar = m_h.instance<TopAppBar>("bar");
    EXPECT_EQ(bar->title(), "Inbox");
    EXPECT_EQ(bar->navigationIcon(), "menu");
    EXPECT_EQ(bar->variant(), TopAppBarVariant::Small);
    EXPECT_FALSE(bar->color().has_value());

    const Rect b = rects["bar"];
    EXPECT_FLOAT_EQ(b.width(), 500.0f);
    EXPECT_FLOAT_EQ(b.height(), 64.0f);
    EXPECT_FLOAT_EQ(rects["large"].height(), 152.0f);
    EXPECT_FLOAT_EQ(rects["a2"].max.x, b.max.x - 4.0f); // right-aligned, 4dp from the edge
    EXPECT_FLOAT_EQ(rects["a1"].max.x, rects["a2"].min.x);
    EXPECT_FLOAT_EQ(rects["a1"].center().y, b.min.y + 32.0f); // centered in the 64dp row
    EXPECT_FLOAT_EQ(rects["a2"].center().y, b.min.y + 32.0f);

    click({b.min.x + 4.0f + 24.0f, b.min.y + 32.0f}); // the 48dp navigation icon button
    check("navigations == 1");
    expectNoErrors();
}

// A title longer than its room is cut with an ellipsis: in the top row it ends 8dp before the first action (it ran
// under the actions), below it (medium, large) 16dp before the bar's end; a centered title that doesn't fit between
// the navigation icon and the actions starts after the icon instead. A short centered title stays centered.
TEST_F(NavigationElementsTest, TopAppBarTitleIsCutToItsRoom) {
    const ImU32 title = widgets::col(skin().topAppBarChrome(TopAppBarVariant::Small).title);
    // The x range of the title's glyphs (right of the navigation icon's 56dp).
    const auto titleSpan = [&](const Rect& bar) {
        ImVec2 span{std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest()};
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const ImDrawVert& v : list->VtxBuffer)
                if (v.col == title && v.pos.x > bar.min.x + 54.0f && v.pos.y >= bar.min.y && v.pos.y <= bar.max.y) {
                    span.x = std::min(span.x, v.pos.x);
                    span.y = std::max(span.y, v.pos.x);
                }
        return span;
    };
    const std::string longTitle = "A title far too long for a bar this narrow, it goes on and on";
    for (const char* variant : {"small", "center", "large"}) {
        rects.clear();
        run(std::format(R"(root = Probe {{ TopAppBar {{ id = "{0}Bar", variant = "{0}", navigationIcon = "menu",
                                           width = 320, title = "{1}", Box {{ id = "{0}Action", w = 48 }} }} }})",
                        variant, longTitle));
        frames(2);
        const Rect bar = rects[std::format("{}Bar", variant)];
        const ImVec2 span = titleSpan(bar);
        ASSERT_LT(span.x, span.y) << variant << ": no title drawn";
        if (std::string_view{variant} == "large") {
            EXPECT_LE(span.y, bar.max.x - 16.0f + 0.5f) << variant;
        } else {
            EXPECT_LE(span.y, rects[std::format("{}Action", variant)].min.x - 8.0f + 0.5f) << variant;
            EXPECT_LT(span.x, bar.min.x + 56.0f + 4.0f) << variant << ": starts after the navigation icon";
        }
    }
    rects.clear();
    run(R"(root = Probe { TopAppBar { id = "shortBar", variant = "center", navigationIcon = "menu", width = 320,
                                      title = "Short", Box { w = 48 } } })");
    frames(2);
    const ImVec2 span = titleSpan(rects["shortBar"]);
    EXPECT_NEAR((span.x + span.y) * 0.5f, rects["shortBar"].center().x, 2.0f);
    expectNoErrors();
}

// The content under a bar is the first view after it that scrolls vertically: one whose content fits (or that scrolls
// only sideways) doesn't take the link from the scrolled page after it, which lifts the bar.
TEST_F(NavigationElementsTest, TopAppBarLiftsOverTheFirstViewThatScrolls) {
    run(R"(
        root = Probe {
            TopAppBar { id = "bar", title = "Page", width = 300, color = "#ff0000", scrolledColor = "#0000ff" },
            ScrollView { id = "fits", width = 300, height = 60, Text { "fits" } },
            ScrollView { id = "page", width = 300, height = 200, contentY = 200,
                         Column { spacing = 0, Spacer { width = 100, height = 3000 } } },
        })");
    frames(60);
    // The bar's background: the first vertex at its corner.
    const ImVec2 corner = rects["bar"].min;
    std::optional<ImU32> background;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer)
            if (!background && v.pos.x == std::round(corner.x) && v.pos.y == std::round(corner.y)) background = v.col;
    ASSERT_TRUE(background.has_value());
    const ImVec4 c = ImGui::ColorConvertU32ToFloat4(*background);
    EXPECT_LT(c.x, 0.05f) << "the bar rests: a fitting view took its link";
    EXPECT_GT(c.z, 0.95f);
    expectNoErrors();
}

// A variant is one of the TopAppBarVariant names: a typo is reported with the names, and the bar keeps its variant.
TEST_F(NavigationElementsTest, TopAppBarReportsAnUnknownVariant) {
    run(R"(root = TopAppBar { title = "T", variant = "large" })");
    frames();
    EXPECT_EQ(m_h.instance<TopAppBar>("root")->variant(), TopAppBarVariant::Large);
    run(R"(root.variant = "huge")");
    frames();
    EXPECT_EQ(m_h.instance<TopAppBar>("root")->variant(), TopAppBarVariant::Large);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(hasError(
        R"(TopAppBar.variant: TopAppBarVariant ('small'|'center'|'medium'|'large') expected, got string "huge")"))
        << luaui::errors()[0];
    run("root.variant = nil");
    frames();
    EXPECT_EQ(m_h.instance<TopAppBar>("root")->variant(), TopAppBarVariant::Small);
}

// An action that doesn't render (its constructor threw) submits no item: the bar read the previous action's rect as
// its width and moved the ones after it past the bar's edge. It takes no width now.
TEST_F(NavigationElementsTest, TopAppBarActionThatFailsToRenderTakesNoWidth) {
    run(R"(
        root = Probe {
            TopAppBar { id = "bar", title = "Inbox", width = 500,
                        Box { id = "a1", w = 48, h = 48 }, Broken {}, Box { id = "a2", w = 40, h = 30 } },
        })");
    frames(2);
    EXPECT_TRUE(hasError("broken on purpose"));
    EXPECT_FLOAT_EQ(rects["a2"].max.x, rects["bar"].max.x - 4.0f);
    EXPECT_FLOAT_EQ(rects["a1"].max.x, rects["a2"].min.x);
}

TEST_F(NavigationElementsTest, NavigationBarSharesItsWidthAndItemsEmitOnClicked) {
    run(R"(
        s = state { selected = 1 }
        local function item(i, name) return NavigationItem { id = name, icon = "home", text = name,
            selected = function() return s.selected == i end, onClicked = function() s.selected = i end } end
        root = Probe {
            NavigationBar { id = "bar", width = 400, item(1, "One"), item(2, "Two"), Box { visible = false },
                            item(3, "Three"), item(4, "Four") },
        })");
    frames();
    const Rect b = rects["bar"];
    EXPECT_FLOAT_EQ(b.width(), 400.0f);
    EXPECT_FLOAT_EQ(b.height(), 80.0f);
    EXPECT_TRUE(m_h.instance<NavigationItem>("One")->selected());
    EXPECT_EQ(m_h.instance<NavigationItem>("Two")->text(), "Two");
    EXPECT_FALSE(m_h.instance<NavigationBar>("bar")->color().has_value());

    click({b.min.x + 250.0f, b.min.y + 40.0f}); // the third 100px cell (the hidden Box takes none)
    check("s.selected == 3");
    EXPECT_TRUE(m_h.instance<NavigationItem>("Three")->selected());
    EXPECT_FALSE(m_h.instance<NavigationItem>("One")->selected());
    expectNoErrors();
}

TEST_F(NavigationElementsTest, NavigationItemDrawsAsADrawerItemOutsideNavigationContainers) {
    run(R"(
        clicks = 0
        root = Probe {
            NavigationItem { id = "wide", icon = "home", "Home", badge = "3", onClicked = function() clicks = clicks + 1 end },
            NavigationItem { id = "narrow", icon = "home", "Home", width = 200 },
        })");
    frames();
    EXPECT_EQ(m_h.instance<NavigationItem>("wide")->badge(), "3");
    EXPECT_FLOAT_EQ(rects["wide"].height(), 56.0f);
    EXPECT_GT(rects["wide"].width(), 600.0f); // fills the 800px window by default
    EXPECT_FLOAT_EQ(rects["narrow"].width(), 200.0f);
    click(rects["wide"].center());
    check("clicks == 1");
    expectNoErrors();
}

TEST_F(NavigationElementsTest, NavigationRailStacksDestinationsBelowItsHeader) {
    run(R"(
        s = state { selected = 1 }
        local function item(i) return NavigationItem { icon = "home", text = "D" .. i,
            selected = function() return s.selected == i end, onClicked = function() s.selected = i end } end
        root = Probe {
            NavigationRail { id = "rail", height = 500, header = Box { id = "header", w = 56, h = 56 },
                             item(1), item(2), item(3) },
        })");
    frames(2);
    const NavigationRail* rail = m_h.instance<NavigationRail>("rail");
    EXPECT_FLOAT_EQ(rail->spacing(), 12.0f);
    EXPECT_EQ(rail->align(), Align::Start);
    const Rect r = rects["rail"];
    EXPECT_FLOAT_EQ(r.width(), 80.0f);
    EXPECT_FLOAT_EQ(r.height(), 500.0f);
    EXPECT_FLOAT_EQ(rects["header"].min.y, r.min.y + 12.0f);
    EXPECT_FLOAT_EQ(rects["header"].center().x, r.min.x + 40.0f); // centered

    // Destinations start 28dp below the header: 56dp each, 12dp apart.
    const float firstTop = r.min.y + 12.0f + 56.0f + 28.0f;
    click({r.min.x + 40.0f, firstTop + 56.0f + 12.0f + 28.0f}); // the second one
    check("s.selected == 2");
    expectNoErrors();
}

// A destination's label set at run time: one that fits is drawn whole on one line, centered; a rail's longer one wraps
// to a second line, the bar's is cut on its one, both inside the destination's 4dp insets; short again, it is drawn as
// at first. (The label is measured once and wrapped once a frame, for the size and the drawing.)
TEST_F(NavigationElementsTest, ADestinationsNewLabelFitsOrWraps) {
    const ImU32 labelColor = widgets::col(widgets::scheme().onSurfaceVariant); // and the icon's: both unselected
    // What is drawn in that color inside `r`: the icon above the label.
    const auto drawnIn = [&](const Rect& r) {
        constexpr float far = std::numeric_limits<float>::max();
        Rect span{{far, far}, {-far, -far}};
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const ImDrawVert& v : list->VtxBuffer)
                if (v.col == labelColor && v.pos.x >= r.min.x && v.pos.x <= r.max.x && v.pos.y >= r.min.y &&
                    v.pos.y <= r.max.y) {
                    span.min = {std::min(span.min.x, v.pos.x), std::min(span.min.y, v.pos.y)};
                    span.max = {std::max(span.max.x, v.pos.x), std::max(span.max.y, v.pos.y)};
                }
        return span;
    };
    const std::string longLabel = "Notifications and all the settings";

    run(R"(root = Probe { NavigationRail { id = "rail", height = 400, NavigationItem { id = "n", icon = "home",
                                                                                     text = "Mail" } } })");
    frames(2);
    const Rect rail = rects["rail"];
    const Rect first = drawnIn(rail);
    ASSERT_LT(first.min.x, first.max.x);
    EXPECT_NEAR(first.center().x, rail.center().x, 1.5f);
    run(std::format(R"(ids.n.text = "{}")", longLabel));
    frames(2);
    const Rect wrapped = drawnIn(rail);
    EXPECT_GT(wrapped.height(), first.height() + 10.0f); // a second line
    EXPECT_GT(wrapped.width(), first.width());
    EXPECT_GE(wrapped.min.x, rail.min.x + 4.0f - 1.0f);
    EXPECT_LE(wrapped.max.x, rail.max.x - 4.0f + 1.0f);
    run(R"(ids.n.text = "Mail")");
    frames(2);
    const Rect again = drawnIn(rail);
    EXPECT_FLOAT_EQ(again.height(), first.height());
    EXPECT_FLOAT_EQ(again.width(), first.width());

    rects.clear();
    run(R"(root = Probe { NavigationBar { id = "bar", width = 160, NavigationItem { id = "a", icon = "home", text = "Mail" },
                                          NavigationItem { id = "b", icon = "home", text = "Chat" } } })");
    frames(2);
    const Rect bar = rects["bar"];
    const Rect cell{bar.min, {bar.min.x + 80.0f, bar.max.y}}; // the first destination's
    const Rect barFirst = drawnIn(cell);
    EXPECT_NEAR(barFirst.center().x, cell.center().x, 1.5f);
    run(std::format(R"(ids.a.text = "{}")", longLabel));
    frames(2);
    const Rect cut = drawnIn(cell);
    EXPECT_NEAR(cut.height(), barFirst.height(), 3.0f); // one line still (the glyphs' own heights differ)
    EXPECT_GT(cut.width(), barFirst.width());
    EXPECT_GE(cut.min.x, cell.min.x + 4.0f - 1.0f);
    EXPECT_LE(cut.max.x, cell.max.x - 4.0f + 1.0f);
    expectNoErrors();
}

TEST_F(NavigationElementsTest, NavigationRailAlignsDestinations) {
    run(R"(
        root = Probe {
            NavigationRail { id = "rail", height = 400, align = "end", Box { id = "d1", w = 56, h = 50 },
                             Box { id = "d2", w = 56, h = 50 } },
        })");
    frames(2); // aligned by the total height of the last frame
    const Rect r = rects["rail"];
    EXPECT_FLOAT_EQ(rects["d2"].max.y, r.max.y - 12.0f);
    EXPECT_FLOAT_EQ(rects["d1"].max.y + 12.0f, rects["d2"].min.y);
    expectNoErrors();
}

// A destination that doesn't render (its constructor threw) took the previous one's height: the ones after it moved
// down by that. It takes its gap and no height now.
TEST_F(NavigationElementsTest, NavigationRailDestinationThatFailsToRenderTakesNoHeight) {
    run(R"(
        root = Probe {
            NavigationRail { id = "rail", height = 400, spacing = 10, Box { id = "d1", w = 56, h = 50 }, Broken {},
                             Box { id = "d2", w = 56, h = 50 } },
        })");
    frames(2);
    EXPECT_TRUE(hasError("broken on purpose"));
    EXPECT_FLOAT_EQ(rects["d2"].min.y - rects["d1"].max.y, 10.0f + 10.0f);
}

TEST_F(NavigationElementsTest, NavigationRailScrollsDestinationsThatDoNotFitAndKeepsTheHeaderFixed) {
    run(R"(
        root = Probe {
            NavigationRail { id = "rail", height = 300, spacing = 10, header = Box { id = "header", w = 56, h = 40 },
                             Box { id = "d1", w = 56, h = 56 }, Box { id = "d2", w = 56, h = 56 },
                             Box { id = "d3", w = 56, h = 56 }, Box { id = "d4", w = 56, h = 56 },
                             Box { id = "d5", w = 56, h = 56 } },
        })");
    frames(2);
    const Rect r = rects["rail"];
    EXPECT_FLOAT_EQ(r.height(), 300.0f); // the rail keeps its size
    const float headerTop = rects["header"].min.y;
    const float d1Top = rects["d1"].min.y;
    EXPECT_FLOAT_EQ(d1Top, r.min.y + 12.0f + 40.0f + 28.0f);
    EXPECT_FLOAT_EQ(rects["d1"].center().x, r.min.x + 40.0f); // centered, the scrollbar doesn't move them

    // Wheel down over the destinations: they scroll, the header stays.
    run("ui.native.injectMouse(" + std::to_string(r.min.x + 40.0f) + ", " + std::to_string(d1Top + 20.0f) +
        ", false, -5)");
    frames(3);
    EXPECT_FLOAT_EQ(rects["header"].min.y, headerTop);
    EXPECT_LT(rects["d1"].min.y, d1Top);
    // Scrolled to the end, the last destination ends 12dp above the rail's bottom edge.
    EXPECT_FLOAT_EQ(rects["d5"].max.y, r.max.y - 12.0f);
    expectNoErrors();
}

TEST_F(NavigationElementsTest, NavigationRailThatFitsDoesNotScroll) {
    run(R"(
        root = Probe {
            NavigationRail { id = "rail", height = 400, Box { id = "d1", w = 56, h = 56 },
                             Box { id = "d2", w = 56, h = 56 } },
        })");
    frames(2);
    const float d1Top = rects["d1"].min.y;
    const Rect r = rects["rail"];
    run("ui.native.injectMouse(" + std::to_string(r.min.x + 40.0f) + ", " + std::to_string(d1Top + 20.0f) +
        ", false, -5)");
    frames(3);
    EXPECT_FLOAT_EQ(rects["d1"].min.y, d1Top);
    expectNoErrors();
}

// ------------------------------------------------------------------ modal navigation drawer

TEST_F(NavigationElementsTest, DrawerWithAPlainOpenValueWritesFalseBackWhenClosed) {
    run(R"(
        closed = 0
        root = Column {
            ModalNavigationDrawer { id = "drawer", open = false, onOpenChanged = function() closed = closed + 1 end,
                                    Box { id = "content" } },
        })");
    frames(3);
    const ModalNavigationDrawer* drawer = m_h.instance<ModalNavigationDrawer>("drawer");
    EXPECT_FALSE(drawer->open());
    EXPECT_FLOAT_EQ(drawer->width(), 360.0f);
    EXPECT_EQ(m_h.instance<Box>("content")->renders(), 0);

    for (int round = 1; round <= 2; ++round) { // it opens again after closing itself
        run("drawer.open = true");
        frames(30); // the sheet slides in
        EXPECT_TRUE(m_h.instance<ModalNavigationDrawer>("drawer")->shown());
        EXPECT_GT(m_h.instance<Box>("content")->renders(), 0);
        pressEscape();
        check("drawer.open == false"); // written back to the element's own field
        check("closed == " + std::to_string(round));
        EXPECT_FALSE(m_h.instance<ModalNavigationDrawer>("drawer")->open());
    }
    frames(30); // slid out: the contents are no longer rendered
    const int renders = m_h.instance<Box>("content")->renders();
    frames(3);
    EXPECT_EQ(m_h.instance<Box>("content")->renders(), renders);
    expectNoErrors();
}

TEST_F(NavigationElementsTest, DrawerWithBindWritesTheStateAndClosesOnAScrimClick) {
    run(R"(
        s = state { open = true }
        closed = 0
        root = Column {
            ModalNavigationDrawer { id = "drawer", open = bind(s, "open"), width = 300,
                                    onOpenChanged = function() closed = closed + 1 end,
                                    NavigationItem { id = "item", icon = "home", "Home" } },
        })");
    frames(30);
    EXPECT_FLOAT_EQ(m_h.instance<ModalNavigationDrawer>("drawer")->width(), 300.0f);
    check("s.open == true and closed == 0");
    click({600.0f, 300.0f}); // the scrim right of the 300dp sheet
    check("s.open == false");
    check("closed == 1");
    check("rawget(drawer, 'open') ~= false"); // the bind() itself stays
    run("s.open = true");
    frames(30);
    EXPECT_TRUE(m_h.instance<ModalNavigationDrawer>("drawer")->shown());
    expectNoErrors();
}

TEST_F(NavigationElementsTest, DrawerWithAFunctionBindingHidesUntilTheBindingTurnsFalse) {
    run(R"(
        s = state { open = true }
        closed = 0
        root = Column {
            ModalNavigationDrawer { id = "drawer", open = function() return s.open end,
                                    onOpenChanged = function() closed = closed + 1 end, Box { id = "content" } },
        })");
    frames(30);
    EXPECT_TRUE(m_h.instance<ModalNavigationDrawer>("drawer")->shown());
    pressEscape();
    check("closed == 1");
    check("s.open == true"); // the drawer can't change what the function returns
    check("type(rawget(drawer, 'open')) == 'function'");
    EXPECT_TRUE(m_h.instance<ModalNavigationDrawer>("drawer")->open());
    EXPECT_FALSE(m_h.instance<ModalNavigationDrawer>("drawer")->shown()); // but it closes visibly
    frames(30);
    const int renders = m_h.instance<Box>("content")->renders();
    frames(3);
    EXPECT_EQ(m_h.instance<Box>("content")->renders(), renders); // slid out, stays hidden

    // Once the function returns false, true opens it again.
    run("s.open = false");
    frames();
    run("s.open = true");
    frames(30);
    EXPECT_TRUE(m_h.instance<ModalNavigationDrawer>("drawer")->shown());
    EXPECT_GT(m_h.instance<Box>("content")->renders(), renders);
    expectNoErrors();
}

TEST_F(NavigationElementsTest, DrawerWithAFunctionBindingWhoseHandlerClosesTheStateReopens) {
    run(R"(
        s = state { open = true }
        root = Column {
            ModalNavigationDrawer { id = "drawer", open = function() return s.open end,
                                    onOpenChanged = function() s.open = false end, Box { id = "content" } },
        })");
    frames(30);
    pressEscape();
    check("s.open == false");
    EXPECT_FALSE(m_h.instance<ModalNavigationDrawer>("drawer")->shown());
    run("s.open = true");
    frames(30);
    EXPECT_TRUE(m_h.instance<ModalNavigationDrawer>("drawer")->shown());
    expectNoErrors();
}

TEST_F(NavigationElementsTest, DrawerItemsUseTheDrawerStyleInsideARail) {
    // The drawer opens a default (drawer) NavigationScope, even when declared inside a rail.
    run(R"(
        clicked = false
        root = Probe {
            NavigationRail { id = "rail", height = 300,
                ModalNavigationDrawer { open = true,
                    NavigationItem { icon = "home", "Home", onClicked = function() clicked = true end } } },
        })");
    frames(30);
    click({200.0f, 12.0f + 28.0f}); // a drawer pill spans the sheet (12dp padding); a rail item would not
    check("clicked");
    expectNoErrors();
}

// ------------------------------------------------------------------ menus

namespace {

/// Renders its children inside an always-open popup at (100, 100), recording their rects like Probe.
class PopupProbe final : public Element {
public:
    static void declare(TypeBuilder<PopupProbe>&) {}
    void render(Frame& frame) override {
        if (!ImGui::IsPopupOpen("##probe")) ImGui::OpenPopup("##probe");
        ImGui::SetNextWindowPos({100.0f, 100.0f});
        if (ImGui::BeginPopup("##probe")) {
            frame.forEachChild([](Frame::Child& child) {
                child.render();
                if (child.isVisual())
                    rects[child.node().string("id")] = {ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
            });
            ImGui::EndPopup();
        }
    }
};

} // namespace

// A MenuItem's `keys` is a chord shown as keyLabel() labels it where the app runs: a window's keycaps, a terminal's
// typed character. It binds nothing; a chord it can't read is reported and shows nothing.
TEST_F(NavigationElementsTest, MenuItemKeysAreLabelledAsTheUserPressesThem) {
    m_h.registerType<PopupProbe>("PopupProbe");
    run(R"(
        pressed = 0
        root = PopupProbe {
            MenuItem { id = "help", "Help", keys = "Shift+Slash" },
            MenuItem { id = "redo", "Redo", keys = "Shift+R", onClicked = function() pressed = pressed + 1 end },
            MenuItem { id = "none", "None" },
        })");
    frames(2);
    EXPECT_EQ(m_h.instance<MenuItem>("help")->shownKeys(), "?");
    EXPECT_EQ(m_h.instance<MenuItem>("redo")->shownKeys(), "Shift+R");
    EXPECT_EQ(m_h.instance<MenuItem>("none")->shownKeys(), "");
    run(R"(ui.native.injectKey("LeftShift", true); ui.native.injectKey("R", true))");
    run(R"(ui.native.injectKey("R", false); ui.native.injectKey("LeftShift", false))");
    frames(3);
    check("pressed == 0"); // display only
    m_h.renderer().setCharacters(true);
    frames(1);
    EXPECT_EQ(m_h.instance<MenuItem>("redo")->shownKeys(), "R");
    m_h.renderer().setCharacters(false);
    expectNoErrors();

    run(R"(root = PopupProbe { MenuItem { id = "bad", "Bad", keys = "Ctrl+Nope" } })");
    frames(2);
    EXPECT_EQ(m_h.instance<MenuItem>("bad")->shownKeys(), "");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("MenuItem.keys: 'Ctrl+Nope': unknown key 'Nope'"), std::string::npos)
        << luaui::errors()[0];
    luaui::clearErrors();
}

TEST_F(NavigationElementsTest, MenuItemClicksAndTogglesCheckedTwoWay) {
    m_h.registerType<PopupProbe>("PopupProbe");
    run(R"(
        s = state { checked = false }
        clicks = 0
        root = PopupProbe {
            MenuItem { id = "check", text = "Wrap lines", checked = bind(s, "checked"),
                       onClicked = function() clicks = clicks + 1 end },
            MenuItem { id = "plain", "Plain", keys = "Ctrl+P",
                       onClicked = function() clicks = clicks + 10 end },
        })");
    frames(2);
    const MenuItem* plain = m_h.instance<MenuItem>("plain");
    EXPECT_EQ(plain->text(), "Plain");
    EXPECT_EQ(plain->keys(), "Ctrl+P");
    EXPECT_EQ(plain->shownKeys(), "Ctrl+P");
    EXPECT_EQ(plain->icon(), "");
    EXPECT_FALSE(plain->checked());

    click(rects["check"].center());
    check("s.checked == true");
    check("clicks == 1");
    EXPECT_TRUE(m_h.instance<MenuItem>("check")->checked());
    click(rects["check"].center()); // a checkable item keeps the menu open
    check("s.checked == false");
    check("clicks == 2");

    click(rects["plain"].center());
    check("clicks == 12");
    expectNoErrors();
}

// A MenuItem with a `group` is a radio item: choosing it sets `checked` (never back to false) and unchecks the rest of
// its group, MenuItems and RadioButtons alike; the menu stays open. `supportingText` reaches the instance and grows the
// row by Material's supporting line (48dp to 64dp).
TEST_F(NavigationElementsTest, MenuItemRadioGroupAndSupportingText) {
    m_h.registerType<PopupProbe>("PopupProbe");
    run(R"(
        s = state { small = true, large = false, radio = false }
        root = PopupProbe {
            MenuItem { id = "small", "Small", group = "size", checked = bind(s, "small") },
            MenuItem { id = "large", "Large", group = "size", checked = bind(s, "large"),
                       supportingText = "Fits more" },
            RadioButton { id = "radio", "Other", group = "size", checked = bind(s, "radio") },
        })");
    frames(2);
    EXPECT_EQ(m_h.instance<MenuItem>("large")->supportingText(), "Fits more");
    EXPECT_FLOAT_EQ(rects["large"].height() - rects["small"].height(), md::controlHeight(24) - md::controlHeight(8));

    click(rects["large"].center());
    check("s.large == true and s.small == false and s.radio == false");
    click(rects["large"].center()); // a radio item stays checked, and keeps the menu open
    check("s.large == true and s.small == false");
    click(rects["radio"].center());
    check("s.radio == true and s.large == false and s.small == false");
    click(rects["small"].center());
    check("s.small == true and s.radio == false");
    expectNoErrors();
}

// A Menu with `split` inside a menu: its row's chevron part (after the divider) opens the submenu, its label part runs
// onClicked.
TEST_F(NavigationElementsTest, SplitMenuClicksOrOpensItsSubmenu) {
    m_h.registerType<PopupProbe>("PopupProbe");
    run(R"(
        s = state { opened = 0 }
        root = PopupProbe {
            Menu { id = "split", title = "Open", split = true, onClicked = function() s.opened = s.opened + 1 end,
                   Box { id = "inner" } },
        })");
    frames(2);
    EXPECT_TRUE(m_h.instance<Menu>("split")->split());
    const Rect row = rects["split"];
    EXPECT_FLOAT_EQ(row.height(), md::controlHeight(8));

    click({row.max.x - 10.0f, row.center().y}); // the chevron part, at the right
    frames(3);
    EXPECT_TRUE(rects.contains("inner"));
    check("s.opened == 0");

    click({row.min.x + 20.0f, row.center().y});
    check("s.opened == 1");
    expectNoErrors();
}

TEST_F(NavigationElementsTest, MenuBarAndMenuTakeTheirTitle) {
    run(R"(root = Probe { MenuBar { Menu { id = "file", title = "File", MenuItem { "Open" } } } })");
    frames(2);
    EXPECT_EQ(m_h.instance<Menu>("file")->title(), "File");
    expectNoErrors();
}
