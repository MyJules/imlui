// A Dialog whose content is taller than the dialog may be (90% of the work area): the content scrolls between the
// title and the actions, which stay put, by a touch drag (native.injectTouch through the headless frame harness) and
// by the mouse wheel, with the app's scrollbars (bars, or the overlay thumb) and the skin's dividers; a dialog whose
// content fits renders it in its own window, sized to it, as before. In both skins (Material, Fluent).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.controls;
import imlui.lua.errors;
import imlui.input.pointer_input;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.layout_cache;
import imlui.runtime.touch_scroll;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.scroll_indicator;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// A `w` x `h` block that remembers where it was laid out and the window it was drawn in.
class Spot final : public Element {
public:
    static void declare(TypeBuilder<Spot>& type) {
        type.property("w", &Spot::w, &Spot::setW).property("h", &Spot::h, &Spot::setH);
    }
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return size(); }
    void render(Frame&) override {
        m_min = ImGui::GetCursorScreenPos();
        ImGui::Dummy(size());
        m_window = ImGui::GetCurrentWindow();
    }
    [[nodiscard]] double w() const { return m_w; }
    void setW(double w) { m_w = w; }
    [[nodiscard]] double h() const { return m_h; }
    void setH(double h) { m_h = h; }
    [[nodiscard]] ImVec2 min() const { return m_min; }
    [[nodiscard]] ImGuiWindow* window() const { return m_window; }

private:
    [[nodiscard]] ImVec2 size() const { return {static_cast<float>(m_w), static_cast<float>(m_h)}; }
    double m_w = 200.0, m_h = 20.0;
    ImVec2 m_min{};
    ImGuiWindow* m_window = nullptr;
};

/// The skin a test runs in: its `theme { design = ... }`.
class DialogScrollTest : public ::testing::TestWithParam<const char*> {
protected:
    DialogScrollTest() { m_h.registerType<Spot>("Spot"); }
    ~DialogScrollTest() override {
        setDefaultScrollbars(Scrollbars::Bars);
        setClockSource({});
        pointer::reset();
        touch::reset();
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override {
        pointer::reset();
        touch::reset();
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    [[nodiscard]] Spot& spot(const char* id) {
        Spot* s = m_h.instance<Spot>(id);
        EXPECT_NE(s, nullptr) << id;
        return *s;
    }
    /// The dialog's own (popup) window: the actions' window.
    [[nodiscard]] ImGuiWindow* dialogWindow() { return spot("act").window(); }
    /// Finger 1 down at (x, y), moved by dy a frame for `steps` frames, lifted where it ended (with no speed left: it
    /// is held still for a few frames first, so it doesn't fling).
    void drag(float x, float y, float dy, int steps) {
        run(std::format("native.injectTouch(1, 'down', {}, {})", x, y));
        frames(2); // the touch moves ImGui's mouse there on one frame, presses on the next
        for (int i = 1; i <= steps; ++i) {
            run(std::format("native.injectTouch(1, 'move', {}, {})", x, y + dy * static_cast<float>(i)));
            frames();
        }
        frames(10);
        run(std::format("native.injectTouch(1, 'up', {}, {})", x, y + dy * static_cast<float>(steps)));
        frames(30);
    }
    void wheel(float x, float y, float notches) {
        run(std::format("native.injectMouse({}, {})", x, y));
        frames();
        run(std::format("native.injectMouse({}, {}, nil, {})", x, y, notches));
        frames(3);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// A dialog over 30 rows of 30 (900 px of content in a 600 px high display: 540 at most; the 7th is "mid"), and an
/// action.
constexpr std::string_view tall = R"(
    rows = { Spot { id = "first", h = 30 } }
    for i = 1, 28 do rows[#rows + 1] = Spot { id = i == 6 and "mid" or nil, h = 30 } end
    rows[#rows + 1] = Spot { id = "last", h = 30 }
    rows.title = "A long dialog"
    rows.open = true
    rows.spacing = 0
    rows.actions = { Spot { id = "act", w = 80, h = 40 } }
    root = Column { Dialog(rows) })";

} // namespace

// The content scrolls in a region of its own between the title and the actions: the dialog is as tall as it may be,
// shows no ImGui scrollbar of its own, and a finger dragging the content up scrolls it, the dialog, its title and its
// actions staying where they are.
TEST_P(DialogScrollTest, TallContentScrollsByTouchBetweenTitleAndActions) {
    run(std::string{tall});
    frames(30);
    ImGuiWindow* dialog = dialogWindow();
    ASSERT_NE(dialog, nullptr);
    EXPECT_NEAR(dialog->Size.y, 540.0f, 1.0f); // 90% of the work area
    EXPECT_FALSE(dialog->ScrollbarY);
    ImGuiWindow* content = spot("first").window();
    ASSERT_NE(content, dialog); // in a region of its own
    EXPECT_EQ(content->ParentWindow, dialog);
    EXPECT_GT(content->ScrollMax.y, 0.0f);
    // The region spans the dialog's width, below the title, above the actions.
    EXPECT_FLOAT_EQ(content->Pos.x, dialog->Pos.x);
    EXPECT_FLOAT_EQ(content->Size.x, dialog->Size.x);
    EXPECT_GT(content->Pos.y, dialog->Pos.y + 24.0f);
    EXPECT_LE(content->Pos.y + content->Size.y, spot("act").min().y);

    const ImVec2 dialogPos = dialog->Pos, dialogSize = dialog->Size, act = spot("act").min(), mid = spot("mid").min(),
                 regionPos = content->Pos;
    drag(dialogPos.x + dialogSize.x * 0.5f, regionPos.y + 200.0f, -10.0f, 10);
    EXPECT_GT(content->Scroll.y, 50.0f);
    EXPECT_NEAR(spot("mid").min().y, mid.y - content->Scroll.y, 0.5f);
    EXPECT_EQ(dialog->Pos.x, dialogPos.x);
    EXPECT_EQ(dialog->Pos.y, dialogPos.y);
    EXPECT_EQ(dialog->Size.y, dialogSize.y);
    EXPECT_EQ(spot("act").min().x, act.x);
    EXPECT_EQ(spot("act").min().y, act.y);
    EXPECT_EQ(content->Pos.y, regionPos.y); // the title above it hasn't moved either
    EXPECT_TRUE(luaui::errors().empty());
}

// The layout settles: once the content scrolls, a frame places everything by the sizes it has (no stale layout, which
// would ask for the next frame, and after a few in a row log that a size keeps changing).
TEST_P(DialogScrollTest, TallContentSettles) {
    run(std::string{tall});
    frames(30);
    const std::uint64_t stale = layout::staleCount();
    frames(3);
    EXPECT_EQ(layout::staleCount(), stale);
    EXPECT_FALSE(frameRequested());
}

// A finger pulling the content down at its top overscrolls it (the skin's stretch or bounce), and it springs back.
TEST_P(DialogScrollTest, TallContentOverscrollsAtItsTop) {
    run(std::string{tall});
    frames(30);
    ImGuiWindow* content = spot("first").window();
    const float x = content->Pos.x + content->Size.x * 0.5f, y = content->Pos.y + 100.0f;
    run(std::format("native.injectTouch(1, 'down', {}, {})", x, y));
    frames(2);
    for (int i = 1; i <= 8; ++i) {
        run(std::format("native.injectTouch(1, 'move', {}, {})", x, y + 10.0f * static_cast<float>(i)));
        frames();
    }
    const ImGuiID owner = touch::owner();
    ASSERT_NE(owner, 0u);
    EXPECT_LT(touch::overscroll(owner).y, 0.0f);
    EXPECT_FLOAT_EQ(content->Scroll.y, 0.0f);
    run(std::format("native.injectTouch(1, 'up', {}, {})", x, y + 80.0f));
    frames(60);
    EXPECT_FLOAT_EQ(touch::overscroll(owner).y, 0.0f);
}

// The mouse wheel over the content scrolls it; the actions stay.
TEST_P(DialogScrollTest, TallContentScrollsByTheWheel) {
    run(std::string{tall});
    frames(30);
    ImGuiWindow* content = spot("first").window();
    const ImVec2 act = spot("act").min();
    wheel(content->Pos.x + content->Size.x * 0.5f, content->Pos.y + 100.0f, -2.0f);
    EXPECT_GT(content->Scroll.y, 0.0f);
    EXPECT_EQ(spot("act").min().y, act.y);
    // Scrolled to the end, the last row is in view above the actions.
    wheel(content->Pos.x + content->Size.x * 0.5f, content->Pos.y + 100.0f, -100.0f);
    EXPECT_FLOAT_EQ(content->Scroll.y, content->ScrollMax.y);
    EXPECT_LE(spot("last").min().y + 30.0f, content->Pos.y + content->Size.y + 0.5f);
}

// The scrollbars are the app's: ImGui's scrollbar in the region by default (bars), none with an overlay thumb that
// shows while the content scrolls when the app says "overlay" (a phone).
TEST_P(DialogScrollTest, TallContentShowsTheAppsScrollbars) {
    run(std::string{tall});
    frames(30);
    EXPECT_TRUE(spot("first").window()->ScrollbarY);

    double now = 100.0;
    setClockSource([&] { return now; });
    setDefaultScrollbars(Scrollbars::Overlay);
    frames(3);
    ImGuiWindow* content = spot("first").window();
    EXPECT_FALSE(content->ScrollbarY);
    EXPECT_FALSE(dialogWindow()->ScrollbarY);
    // The thumb is drawn on the region's overlay (imlui.ui.view_overlay): a child window of it, under what opens over
    // the dialog.
    const auto thumb = [] {
        int n = 0;
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && std::string_view{w->Name}.find("##viewOverlay") != std::string_view::npos)
                n += w->DrawList->VtxBuffer.Size;
        return n;
    };
    const auto foreground = [] { return ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->VtxBuffer.Size; };
    EXPECT_EQ(thumb(), 0); // at rest: no thumb
    wheel(content->Pos.x + content->Size.x * 0.5f, content->Pos.y + 100.0f, -2.0f);
    EXPECT_GT(content->Scroll.y, 0.0f);
    EXPECT_GT(thumb(), 0); // scrolling: the thumb
    EXPECT_EQ(foreground(), 0);
    now += 2.0;
    frames(2);
    EXPECT_EQ(thumb(), 0); // faded out
}

// Material draws a divider under the title while the content is scrolled down and one over the actions while there
// is more below; Fluent (v9's DialogBody) none.
TEST_P(DialogScrollTest, DividersFollowTheScroll) {
    run(std::string{tall});
    frames(30);
    ImGuiWindow* content = spot("first").window();
    const auto vertices = [&] { return dialogWindow()->DrawList->VtxBuffer.Size; };
    const int atTop = vertices(); // the divider over the actions
    wheel(content->Pos.x + content->Size.x * 0.5f, content->Pos.y + 100.0f, -2.0f);
    ASSERT_GT(content->Scroll.y, 0.0f);
    ASSERT_LT(content->Scroll.y, content->ScrollMax.y);
    const int middle = vertices(); // both
    wheel(content->Pos.x + content->Size.x * 0.5f, content->Pos.y + 100.0f, -100.0f);
    ASSERT_FLOAT_EQ(content->Scroll.y, content->ScrollMax.y);
    const int atEnd = vertices(); // the divider under the title
    if (std::string_view{GetParam()} == "fluent") {
        EXPECT_EQ(middle, atTop);
        EXPECT_EQ(atEnd, atTop);
    } else {
        EXPECT_EQ(middle, atTop + 4); // a rectangle more
        EXPECT_EQ(atEnd, atTop);
    }
}

// Content that fits renders in the dialog's own window, which fits it exactly; content that grows past the limit
// scrolls, and the dialog is as it was once the content fits again.
TEST_P(DialogScrollTest, ContentThatFitsIsUnchanged) {
    run(R"(
        s = state { rows = 3 }
        root = Column { Dialog { open = true, title = "Short", spacing = 0,
            Spot { id = "first", h = 30 },
            Repeater { model = function() return s.rows end,
                       delegate = function() return Spot { h = 30 } end },
            actions = { Spot { id = "act", w = 80, h = 40 } } } })");
    frames(30);
    ImGuiWindow* dialog = dialogWindow();
    EXPECT_EQ(spot("first").window(), dialog);
    const ImVec2 size = dialog->Size, act = spot("act").min();
    EXPECT_LT(size.y, 400.0f);

    run("s.rows = 30");
    frames(30);
    EXPECT_NE(spot("first").window(), dialog);
    EXPECT_NEAR(dialog->Size.y, 540.0f, 1.0f);

    run("s.rows = 3");
    frames(30);
    EXPECT_EQ(spot("first").window(), dialog);
    EXPECT_EQ(dialog->Size.x, size.x);
    EXPECT_EQ(dialog->Size.y, size.y);
    EXPECT_EQ(spot("act").min().y, act.y);
    EXPECT_TRUE(luaui::errors().empty());
}

INSTANTIATE_TEST_SUITE_P(Skins, DialogScrollTest, ::testing::Values("material", "fluent"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });
