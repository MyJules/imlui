// ScrollView: a scrolling child window, as a typed element. ListView (imlui.ui.elements.list_view) extends it and
// renders only the delegates in view (renderContent).
//
// The scroll position belongs to the element, not to the ImGui window: ImGui keys a child window by its ID
// path, and moving the element elsewhere in the tree (Responsive picking another layout for a size class)
// gives it a new path, so ImGui would start the new window at the top. The element remembers its scroll and
// puts it back when its window appears at another path.
//
// A touch drag on the content scrolls it, and a fast release flings it (imlui.runtime.touch_scroll decides which views
// a drag belongs to, and shares it out between nested ones): the view offers itself to a touch press over it, and moves
// its scroll by the gesture's delta before its window begins, so the content follows the finger on the same frame.
// Pulled past an end, it draws the overscroll touch_scroll keeps for it by transforming what its content drew
// (imlui.runtime.draw_transform): a stretch anchored at that end, or a shift; the layout and the hit tests don't move.
//
// Zoom (`zoomable`): two fingers that landed on the view and pinch (or a trackpad's system pinch over it, unless
// something inside under the mouse takes it: a Canvas with onGesture, an inner zoomable view) change its two-way
// `zoom`, and its scroll so that the content under the fingers stays under them. So does Ctrl + the mouse wheel over
// it, about the mouse (the innermost zoomable view under the mouse takes it; the app's Shortcut on "Ctrl+WheelUp" then
// doesn't fire). The view doesn't scale anything
// itself: its content reads `zoom` (a binding) for its sizes, so it lays out and takes clicks at the zoomed size.
//
// Content wider than the view shows a horizontal scrollbar, as content taller shows a vertical one. Content that only
// fills the view (fill widths, a fixed height minus the padding) shows none, at any zoom: the padding is in whole
// pixels, as ImGui truncates the view's size and the content's, and ImGui's "stabilizer" for a horizontal scrollbar
// that toggles is kept off (see render()).
//
// The padding (Padding) is the window's: each axis's smaller side is its WindowPadding, and the rest of a side is
// padded inside it (imlui.widgets.window_padding), so the scroll range reaches the padding at both ends.
//
// Pull to refresh (`onRefresh`): the view offers itself to touch as pullable (imlui.runtime.touch_scroll), so a finger
// pulling it down past its top (the outermost such view of the drag's chain, once every view of it is at its top) pulls
// the skin's refresh indicator down from its top edge, over the content (which doesn't move), half as far as the finger
// went. Let go past refreshThresholdDp, the view writes `refreshing = true` and emits onRefresh; the indicator settles
// at the threshold and spins until the script sets `refreshing` back to false, then goes back up. Let go short of it,
// it goes back up. Only touch pulls: the mouse, the wheel and the pen never refresh (an app keeps a refresh button for
// them). The indicator is drawn over the content (a ViewOverlay: imlui.ui.view_overlay), clipped to the view and under
// the windows over it, as the overlay scroll thumb is (imlui.ui.scroll_indicator).
//
// A script reads and sets the scroll position through the two-way `contentX` / `contentY` (dp) and the methods
// scrollTo(x, y), scrollToTop(), scrollToBottom(). A position set is put through the same restore as a move (ImGui
// clamps a scroll to last frame's content, which may grow on this frame: a zoom set together with it), stops a
// fling, and is told back (`notify`) once it settled, clamped to the range. The properties read the value last told
// or set, not a target being restored, so a sync meanwhile (a bind() is read every frame) doesn't set it again.
export module imlui.ui.elements.scroll_view;

import std;

import imgui;
import lua;
import imlui.lua.node;
import imlui.color;
import imlui.controls;
import imlui.skin;
import imlui.widgets;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.scroll_indicator;
import imlui.ui.scroll_link;
import imlui.ui.scroll_region;
import imlui.ui.view_overlay;
import imlui.ui.elements.stack_props;
import imlui.runtime.layout_box;
import imlui.ui.enum_names;
import imlui.runtime.draw_transform;
import imlui.runtime.frame_request;
import imlui.runtime.owned_windows;
import imlui.input.pointer_input;
import imlui.types.props;
import imlui.types.ui_state;
import imlui.runtime.touch_scroll;

export namespace imlui {

/// A scrolling child region that stacks its children. It keeps its scroll position when it is rendered somewhere
/// else. ListView extends it.
///
/// Props:   padding = 0, paddingLeft, paddingTop, paddingRight, paddingBottom (Padding), color = unset (transparent),
///          rounding = unset (theme shape.medium), border = false,
///          spacing = unset, align = "start", overscroll = unset (the skin's), scrollbars = unset (the
///          ApplicationWindow's), scrollable = true, zoomable = false, zoom = 1,
///          minZoom = 0.5, maxZoom = 4, contentX = 0, contentY = 0, refreshing = false
/// Raw:     width, height, cull (default true: children out of view are skipped, Renderer::skipOutOfView)
/// Two-way: zoom (written by a pinch on a zoomable view; onZoomChanged), contentX, contentY (the scroll position in
///          dp, written as it scrolls; onContentXChanged, onContentYChanged), refreshing (written true by a pull)
/// Signals: onRefresh(self) (a touch pull past the threshold; its presence makes the view pullable)
/// Methods: scrollTo(x, y) (dp; nil keeps that axis), scrollToTop(), scrollToBottom()
class ScrollView : public Element, public Padding {
public:
    static void declare(TypeBuilder<ScrollView>& type);

    void render(Frame& frame) final;

    [[nodiscard]] std::optional<Color> color() const; ///< background; unset is transparent
    void setColor(std::optional<Color> color);
    [[nodiscard]] std::optional<float> rounding() const; ///< dp; unset uses the skin's
    void setRounding(std::optional<float> rounding);
    [[nodiscard]] bool border() const;
    void setBorder(bool border);
    /// Gap between children (dp); unset uses ImGui's item spacing. Frame::renderStack() applies it.
    [[nodiscard]] std::optional<double> spacing() const;
    void setSpacing(std::optional<double> spacing);
    /// Horizontal alignment of the children. Frame::renderStack() applies it.
    [[nodiscard]] Align align() const;
    void setAlign(Align align);
    /// How a touch pulling the view past its end shows; unset: the skin's (Skin::overscroll).
    [[nodiscard]] std::optional<Overscroll> overscroll() const;
    void setOverscroll(std::optional<Overscroll> overscroll);
    /// How the view shows that it scrolls; unset: the ApplicationWindow's (imlui.ui.scroll_indicator).
    [[nodiscard]] std::optional<Scrollbars> scrollbars() const;
    void setScrollbars(std::optional<Scrollbars> scrollbars);
    /// Whether the view scrolls at all (false: a clipped container with no scrollbar, the wheel and touch drags going
    /// to the view it is in).
    [[nodiscard]] bool scrollable() const;
    void setScrollable(bool scrollable);
    /// Whether a pinch zooms the view (writes `zoom`).
    [[nodiscard]] bool zoomable() const;
    void setZoomable(bool zoomable);
    /// The zoom factor, two-way: a pinch writes it, within minZoom..maxZoom.
    [[nodiscard]] double zoom() const;
    void setZoom(double zoom);
    [[nodiscard]] double minZoom() const;
    void setMinZoom(double minZoom);
    [[nodiscard]] double maxZoom() const;
    void setMaxZoom(double maxZoom);

    /// The horizontal scroll position (dp), two-way: the value last told to Lua (notifyScroll) or set from it. Setting
    /// it scrolls there on the next render (clamped to the range), stopping a fling.
    [[nodiscard]] double contentX() const;
    void setContentX(double x);
    /// The vertical scroll position (dp), as contentX.
    [[nodiscard]] double contentY() const;
    void setContentY(double y);
    /// Scrolls to (x, y) dp on the next render, clamped to the range; nil leaves that axis where it is.
    void scrollTo(std::optional<double> x, std::optional<double> y);
    /// Scrolls to the top left.
    void scrollToTop();
    /// Scrolls to the bottom (the horizontal position stays). A ListView puts its last item's bottom there.
    virtual void scrollToBottom();

    /// Two-way: the refresh indicator spins (a pull set it, or the script); the script sets it false when done.
    [[nodiscard]] bool refreshing() const;
    void setRefreshing(bool refreshing);
    /// How far the refresh indicator is pulled down (pixels; 0: hidden), on the last frame.
    [[nodiscard]] float refreshPull() const;

    /// The scroll offset in pixels when the element was last rendered.
    [[nodiscard]] ImVec2 scroll() const;

    /// Its scroll offset, once it rendered (`keepUiState` over a hot reload).
    [[nodiscard]] std::optional<UiState> saveUiState() const override;
    /// Puts the scroll offset back from its first render on, as for a window that appears at another path (a position
    /// a script sets wins).
    void restoreUiState(const UiState& state) override;

protected:
    /// The content, inside the child window (whose ID scope and layout box are current): the children stacked with
    /// `spacing` and `align` (Frame::renderStack). Not called while the window is clipped away.
    virtual void renderContent(Frame& frame);
    /// Whether the scroll position is being put back into a new window (see render()): a subclass that moves the
    /// scroll itself leaves it alone meanwhile.
    [[nodiscard]] bool restoringScroll() const;
    /// A script set the position (contentX/Y, scrollTo...): a subclass drops its own pending scroll (a ListView's
    /// positionViewAtIndex), so the last request wins.
    virtual void scrollRequested() {}
    /// Whether Tab goes straight to the controls in the view (once it has any), the view no stop of its own. A ListView
    /// is one stop, which Enter goes into: Tab doesn't walk through each of its items.
    [[nodiscard]] virtual bool tabsThroughContent() const { return true; }
    /// Drops a position a script set that hasn't been applied yet (the subclass's own request came after it).
    void dropScrollRequest();

private:
    /// The two-finger pinch of this frame, before the window begins: zoom and scroll.
    void pinch();
    /// The system's pinch of this frame, after the content rendered (which may have taken it).
    void systemPinch(Frame& frame);
    /// Ctrl + the mouse wheel on this frame, after the content rendered (an inner zoomable view may have taken it).
    void wheelZoom(Frame& frame);
    /// Zooms by `factor` (clamped to the range) about a point that moves from `from` to `to` (ImGui coordinates): the
    /// content point under `from` ends up under `to`.
    void zoomBy(double factor, ImVec2 from, ImVec2 to);
    /// The pull to refresh of this frame (inside the window, once a frame): follows the pull, starts a refresh on a
    /// release past the threshold, moves the indicator toward where it rests.
    void updateRefresh(const touch::Pull& pull);
    /// Draws the refresh indicator over the content, when it shows.
    void drawRefreshIndicator() const;
    /// Asks for a scroll position (pixels per axis; nullopt leaves it), applied by the next render.
    void requestScroll(std::optional<float> x, std::optional<float> y);
    /// Tells Lua the position (contentX, contentY) where it changed since it was last told, once it isn't being
    /// restored.
    void notifyScroll();

    std::optional<Color> m_color;
    std::optional<float> m_rounding;
    bool m_border = false;
    std::optional<double> m_spacing;
    Align m_align = Align::Start;
    std::optional<Overscroll> m_overscroll;
    std::optional<Scrollbars> m_scrollbars;
    bool m_scrollable = true;
    bool m_zoomable = false;
    double m_zoom = 1.0;
    double m_minZoom = 0.5;
    double m_maxZoom = 4.0;
    bool m_refreshing = false;
    float m_refreshPull = 0.0f; ///< the refresh indicator's travel down from the top, pixels (before the soft limit)

    ImVec2 m_scroll{0.0f, 0.0f}; ///< what the user scrolled to
    /// What contentX/Y read: the value last told Lua or set from it (dp), and the scroll it stands for (pixels; -1 when
    /// a value set was clamped, so the view's real position is told once it settled).
    double m_toldX = 0.0, m_toldY = 0.0;
    ImVec2 m_toldPx{0.0f, 0.0f};
    float m_toldUnit = 0.0f; ///< the pixels of a dp when they were told: a DPI or zoom change tells them again
    std::optional<float> m_requestX; ///< a position a script set (pixels), for the next render
    std::optional<float> m_requestY; ///< ... vertical
    bool m_scrollbarX = false;       ///< last frame: the window showed a horizontal scrollbar
    bool m_scrollbarY = false;       ///< ... a vertical one
    ImGuiID m_windowId = 0;          ///< the child window's ID last frame (0: never rendered)
    ImGuiID m_childWindow = 0;       ///< the child window's own ImGuiWindow::ID last frame (its name's hash)
    int m_lastFrame = -1;            ///< ImGui frame of the last render
    int m_restoreFrames = 0;         ///< frames left to put m_scroll back into a new window
    /// restoreUiState()'s content size, for its window's first frame (0, 0: none).
    ImVec2 m_restoreContent{0.0f, 0.0f};
    ImVec2 m_contentOrigin{0.0f, 0.0f};   ///< last frame: where the content's (0, 0) is, unscrolled (ImGui coordinates)
    bool m_hovered = false;               ///< last frame: the view (or a window inside it) was hovered
    ImRect m_visible{};                   ///< last frame: the part of the view in sight (ImGui coordinates)
    std::vector<std::uint64_t> m_fingers; ///< the fingers that landed on the view (pointer::Finger::press), in order
    /// The last pinch frame's fingers: their count (0: no pinch), centroid and mean distance to it.
    std::size_t m_pinchFingers = 0;
    ImVec2 m_pinchCenter{0.0f, 0.0f};
    float m_pinchSpan = 0.0f;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// A new window knows its content size only after its first frame, and ImGui clamps the scroll to it, so the
/// restore is repeated for a few frames (until it sticks).
constexpr int restoreAttempts = 4;

/// How wide the content of the window `window` (its ImGuiWindow::ID) was when it was last laid out, and the room it had
/// for it then (pixels, without the padding); nullopt when there is no such window.
struct LaidOutWidth {
    float content = 0.0f, room = 0.0f;
};
std::optional<LaidOutWidth> laidOutWidth(ImGuiID window) {
    const ImGuiWindow* w = window != 0 ? ImGui::FindWindowByID(window) : nullptr;
    if (!w) return std::nullopt;
    // As ImGui measures it when the window begins: a window that was clipped away keeps its last size.
    const bool skipped = w->Hidden && w->HiddenFramesCannotSkipItems == 0 && w->HiddenFramesCanSkipItems > 0;
    const float content = skipped ? w->ContentSize.x : std::trunc(w->DC.CursorMaxPos.x - w->DC.CursorStartPos.x);
    return LaidOutWidth{.content = content, .room = w->InnerRect.GetWidth() - 2.0f * w->WindowPadding.x};
}

bool near(float a, float b) { return a - b < 0.5f && b - a < 0.5f; }

/// Pull to refresh: the indicator's travel (dp) at which a release refreshes, where it rests while refreshing, and how
/// far it travels for a finger's (Compose's PositionalThreshold and DragMultiplier).
constexpr float refreshThresholdDp = 80.0f;
constexpr float refreshDragFactor = 0.5f;

/// Whether the element's node has an onRefresh handler.
bool hasRefreshHandler(const Frame& frame) {
    const luaui::Node& node = frame.node();
    const bool handler = node.pushRaw("onRefresh") == lua::Type::Function;
    lua::pop(node.state());
    return handler;
}

/// The farthest scroll a script can ask for (pixels): ImGui rounds a scroll target through an int.
constexpr float maxScrollRequest = 1.0e9f;

/// A scroll position a script asked for (dp, not NaN), in pixels: whole (so the restore sees it taken), within 0 and
/// maxScrollRequest. `clamped` says whether it was outside.
float requestedPixels(double dpValue, bool* clamped = nullptr) {
    const double px = std::round(dpValue * static_cast<double>(dp(1.0f)));
    const double in = std::clamp(px, 0.0, static_cast<double>(maxScrollRequest));
    if (clamped) *clamped = in != px;
    return static_cast<float>(in);
}

} // namespace

void ScrollView::declare(TypeBuilder<ScrollView>& type) {
    type.doc("A scrolling child region that stacks its children. It keeps its scroll position when it is rendered "
             "somewhere else (after a `Responsive` switch, say).\n"
             "Natural size: fills the available width and the remaining height (raw `width`, `height`).");
    type.fillsWidth(); // an unset width fills
    paddingProps(type, "0")
        .property("color", &ScrollView::color, &ScrollView::setColor)
        .doc("The background, also the surface color the children draw on. Unset: transparent.")
        .property("rounding", &ScrollView::rounding, &ScrollView::setRounding)
        .doc("The corner radius (dp). Unset: the skin's (Material: `shape.medium`; Fluent: the `overlayRadius` "
             "token).")
        .property("border", &ScrollView::border, &ScrollView::setBorder)
        .doc("Draws a border (`false`).")
        .property("spacing", &ScrollView::spacing, &ScrollView::setSpacing)
        .doc("The gap between visible children (dp). Unset: ImGui's item spacing.")
        .property("align", &ScrollView::align, &ScrollView::setAlign)
        .doc("Each child's horizontal position by its width: `\"start\"` (default), `\"center\"` or `\"end\"`.")
        .property("overscroll", &ScrollView::overscroll, &ScrollView::setOverscroll)
        .doc("How a finger pulling the view past its end shows, springing back when it lets go: `\"stretch\"` (the "
             "content stretches from that end), `\"bounce\"` (it shifts) or `\"none\"`. Unset: the skin's (Material "
             "stretches, Fluent bounces). Touch only.")
        .property("scrollbars", &ScrollView::scrollbars, &ScrollView::setScrollbars)
        .doc("How the view shows that it scrolls: `\"bars\"` (scrollbars in a gutter of their own, while the content "
             "overflows), `\"overlay\"` (no gutter; a thin thumb over the edge only while the view scrolls, fading "
             "out after it stops, as on a phone) or `\"none\"` (it still scrolls). Unset: the ApplicationWindow's "
             "`scrollbars` (bars when it has none).")
        .property("scrollable", &ScrollView::scrollable, &ScrollView::setScrollable)
        .doc("`false`: the view doesn't scroll. No scrollbars, content past its size is clipped, and the mouse wheel "
             "and touch drags over it scroll the view it is in. A clipped panel with a background (`color`, "
             "`rounding`, `padding`), such as a list row, without a Card's shadow or border.")
        .property("zoomable", &ScrollView::zoomable, &ScrollView::setZoomable)
        .doc("A two-finger pinch on the view (or a trackpad's pinch, or Ctrl + the mouse wheel, over it) zooms it: "
             "writes `zoom`, and scrolls so the content under the fingers (or the mouse) stays under them. The content "
             "reads `zoom` for its sizes.")
        .property("zoom", &ScrollView::zoom, &ScrollView::setZoom)
        .doc("**Two-way.** The zoom factor (1). A pinch (or Ctrl + wheel) on a `zoomable` view writes it, within "
             "`minZoom`..`maxZoom`; the view itself doesn't scale anything.")
        .property("minZoom", &ScrollView::minZoom, &ScrollView::setMinZoom)
        .doc("The smallest `zoom` a pinch or Ctrl + wheel sets (0.5).")
        .property("maxZoom", &ScrollView::maxZoom, &ScrollView::setMaxZoom)
        .doc("The largest `zoom` a pinch or Ctrl + wheel sets (4).")
        .property("contentX", &ScrollView::contentX, &ScrollView::setContentX)
        .doc("**Two-way.** The horizontal scroll position (dp from the content's left edge), written as the view "
             "scrolls. Setting it scrolls there on the next frame, clamped to the range, and stops a fling.")
        .property("contentY", &ScrollView::contentY, &ScrollView::setContentY)
        .doc("**Two-way.** The vertical scroll position (dp from the content's top), written as the view scrolls. "
             "Setting it scrolls there on the next frame, clamped to the range, and stops a fling.")
        .property("refreshing", &ScrollView::refreshing, &ScrollView::setRefreshing)
        .doc("**Two-way.** The pull-to-refresh indicator shows at the top and spins while `true`. A touch pull past "
             "the threshold writes `true` (then `onRefresh` runs); set it back to `false` when the refresh is done, "
             "and the indicator goes. Setting it `true` from the script shows the indicator without a pull.")
        .signal<>("onRefresh")
        .doc("Pull to refresh. Giving the view this handler lets a finger pull it down past its top (also when its "
             "content doesn't scroll): the skin's refresh indicator comes down from the top edge; let go past 80dp "
             "of the indicator's travel (160dp of the finger's), the view writes `refreshing = true` and calls the "
             "handler. Of nested views, the outermost one with a handler takes the pull. Touch only: keep a refresh "
             "button or shortcut for the mouse.")
        .method("scrollTo", &ScrollView::scrollTo, {"x", "y"})
        .doc("Scrolls to `x`, `y` (dp, as `contentX`, `contentY`) on the next frame, clamped to the range; `nil` "
             "leaves that axis. Stops a fling.")
        .method("scrollToTop", &ScrollView::scrollToTop)
        .doc("Scrolls to the top left: `scrollTo(0, 0)`.")
        .method("scrollToBottom", &ScrollView::scrollToBottom)
        .doc("Scrolls to the bottom, the end of the content (the horizontal position stays).");
    rawCullProp(type);
}

void ScrollView::render(Frame& frame) {
    ImGuiChildFlags cf = m_border ? ImGuiChildFlags_Borders : ImGuiChildFlags_None;
    // In whole pixels (truncated, as ImGui's own ScaleAllSizes does): ImGui truncates the view's size and the
    // content's, so content exactly as tall as the view less its padding (a 56dp row with 12dp padding round 32dp of
    // content) fits at a fractional scale too (at 0.8: 44 >= 25 + 2 * 9, where a 9.6 padding wanted 44.2 and showed a
    // vertical scrollbar). Each axis's smaller side is the window's padding, the rest is padded inside it.
    const Insets inset = insets(frame);
    const Insets pad{std::floor(inset.left), std::floor(inset.top), std::floor(inset.right), std::floor(inset.bottom)};
    const float rounding = m_rounding ? frame.dp(*m_rounding) : skin().scrollViewRounding();
    if (pad.any()) {
        cf |= ImGuiChildFlags_AlwaysUseWindowPadding;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, widgets::windowPadding(pad));
    }
    // This render's: a handler that runs in it (the scroll's notification, the content's) may set another.
    const std::optional<Color> color = m_color;
    if (color) ImGui::PushStyleColor(ImGuiCol_ChildBg, color->vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rounding);

    // Scroll tracking. Only the first render in a frame counts: the same element shown twice in one frame
    // has two windows, and restoring between them would never settle.
    const int frameNo = ImGui::GetFrameCount();
    const bool track = frameNo != m_lastFrame;
    if (track) {
        const ImGuiID id = ImGui::GetID("##scroll"); // what BeginChild names the window
        if (m_windowId != 0 && id != m_windowId) m_restoreFrames = restoreAttempts;
        m_windowId = id;
        m_lastFrame = frameNo;
        if (m_zoomable) pinch();
        if (m_requestX || m_requestY) {
            // A position a script set: through the restore (the content may change size on this frame: a zoom set
            // with it), and the fling it interrupts stops.
            const ImVec2 base = scroll_region::pendingScroll(m_childWindow, m_scroll);
            m_scroll = {m_requestX.value_or(base.x), m_requestY.value_or(base.y)};
            m_requestX.reset();
            m_requestY.reset();
            m_restoreFrames = restoreAttempts;
            touch::stopFling(id);
        }
        if (m_restoreFrames > 0) ImGui::SetNextWindowScroll(m_scroll);
    }
    // A touch drag or fling that this view owns: the new scroll, applied as the window begins (ImGui clamps it to the
    // range; scroll_region::applyTouch). Not while the scroll is being put back into a new window.
    if (track && m_restoreFrames == 0) scroll_region::applyTouch(m_windowId, m_childWindow, m_scroll);

    // Unset: the available width (the layout box), and ImGui's default height (0: the remaining space). Content wider
    // than the view shows a horizontal scrollbar, as content taller shows a vertical one.
    // Not scrollable: no scrollbars, and the wheel goes to the view it is in.
    // `scrollbars` other than bars: no ImGui scrollbars (an overlay thumb is drawn instead, drawScrollIndicator).
    ImGuiWindowFlags wf = m_scrollable ? ImGuiWindowFlags_HorizontalScrollbar | scrollbarFlags(m_scrollbars)
                                       : ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    // ImGui compares the content's width of last frame with the room of this one, which may be less (a vertical
    // scrollbar appears, the view gets narrower): content that fills the width would show a horizontal scrollbar for a
    // frame. So content that fit gets none yet, and is laid out in the new room first (the frame requested below).
    const std::optional<LaidOutWidth> before = track ? laidOutWidth(m_childWindow) : std::nullopt;
    const bool fitted = m_scrollable && before && before->content <= before->room;
    if (fitted) wf &= ~ImGuiWindowFlags_HorizontalScrollbar;
    // A view with controls in it (last frame) isn't a stop of its own: Tab and the arrows go straight to its controls,
    // and on past them, and ImGui scrolls the view to the one with the focus. One without is a stop, which Enter goes
    // into, so the keys scroll it (ImGui's child window navigation; a view without a control can be scrolled no
    // other way by the keyboard).
    if (const ImGuiWindow* last = m_childWindow != 0 ? ImGui::FindWindowByID(m_childWindow) : nullptr;
        last && last->DC.NavLayersActiveMask != 0 && tabsThroughContent())
        cf |= ImGuiChildFlags_NavFlattened;
    if (m_restoreContent.x > 0.0f || m_restoreContent.y > 0.0f) {
        // A view restoreUiState() gave a scroll: its new window starts with the content size its predecessor had,
        // so the scroll isn't clamped to nothing on its first frame (once: ImGui measures it from then on).
        ImGui::SetNextWindowContentSize(m_restoreContent);
        m_restoreContent = {0.0f, 0.0f};
    }
    const bool visible = ImGui::BeginChild("##scroll", {frame.resolvedWidth(), frame.resolvedHeight(0.0f)}, cf, wf);
    windows::note();
    ImGui::PopStyleVar();
    if (color) ImGui::PopStyleColor();
    if (pad.any()) ImGui::PopStyleVar();
    // ImGui keeps a horizontal scrollbar that toggled 4 times in 8 frames on for good ("stabilized", against layouts
    // that feed back into it), and then counts every frame the content fits as a toggle, so it never leaves. Here it
    // toggles legitimately: for a frame after each zoom step (last frame's content measured against the new padding),
    // or a vertical scrollbar appearing (the content still last frame's width), each followed by a frame laid out
    // again (requested below), so a few quick zoom steps had every row of a list keep both scrollbars (the horizontal
    // one takes height). The content's width doesn't depend on the horizontal scrollbar (fills take the visible width,
    // the rest is fixed), so there is no loop to stabilize: forget the history.
    ImGui::GetCurrentWindow()->ScrollbarXStabilizeToggledHistory = 0;

    ImVec2 pulled{0.0f, 0.0f}; // how far a touch pulls it past its ends
    if (track) {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        m_childWindow = window->ID;
        const ImVec2 now{ImGui::GetScrollX(), ImGui::GetScrollY()};
        // The content's (0, 0) is past the padding padded inside the window too (zoomBy keeps a point of it in place).
        const ImVec2 outer = widgets::windowPadding(pad);
        m_contentOrigin = {window->DC.CursorStartPos.x + now.x + pad.left - outer.x,
                           window->DC.CursorStartPos.y + now.y + pad.top - outer.y};
        m_visible = window->InnerClipRect;
        m_hovered =
            ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        // The content below a TopAppBar tells it whether it is scrolled (its on-scroll color, imlui.ui.scroll_link).
        // Only a view that scrolls vertically is that content: one whose content fits, or that only scrolls sideways
        // (a row of chips), would take the link from the page after it. Nor is one that doesn't scroll.
        if (m_scrollable && ImGui::GetScrollMaxY() > 0.0f) scroll_link::report(now.y >= 1.0f);
        // Not scrollable: touch drags aren't this view's (an enclosing one takes them), nor is the wheel. With
        // onRefresh (and not refreshing already) it is pullable: it takes a vertical drag even when its content fits.
        const bool refreshable = m_scrollable && hasRefreshHandler(frame);
        pulled = scroll_region::track(m_windowId, m_hovered, m_scrollable && ImGui::GetScrollMaxX() > 0.0f,
                                      m_scrollable && ImGui::GetScrollMaxY() > 0.0f, m_zoomable,
                                      refreshable && !m_refreshing, m_scrollable);
        if (refreshable || m_refreshing || m_refreshPull > 0.0f) updateRefresh(touch::pull(m_windowId));
        if (m_restoreFrames > 0) {
            // Restoring: keep m_scroll until the window took it (or the content got too short for it).
            --m_restoreFrames;
            if (near(now.x, m_scroll.x) && near(now.y, m_scroll.y))
                m_restoreFrames = 0;
            else if (m_restoreFrames > 0)
                frame.requestFrame(); // frames are on demand: the next attempt needs one
            else
                m_scroll = now;
        } else {
            m_scroll = now;
        }
        notifyScroll();
        // A scrollbar that came or went changes the room the content has: lay it out again (frames are on demand). So
        // does content that fit and doesn't now: the next frame shows whether it needs a horizontal scrollbar.
        if (window->ScrollbarX != m_scrollbarX || window->ScrollbarY != m_scrollbarY) frame.requestFrame();
        if (fitted && window->InnerRect.GetWidth() - 2.0f * window->WindowPadding.x < before->content)
            frame.requestFrame();
        m_scrollbarX = window->ScrollbarX;
        m_scrollbarY = window->ScrollbarY;
    }

    // Clipped away (scrolled out of view): the content isn't rendered, so its sizes in the layout cache stay what they
    // were, instead of the near-zero sizes items get under SkipItems.
    if (visible) {
        // Pulled past an end: what the content draws is stretched from that end, or shifted.
        const Overscroll effect = m_overscroll.value_or(skin().overscroll());
        const bool overscrolled = effect != Overscroll::None && (pulled.x != 0.0f || pulled.y != 0.0f);
        const draw::DrawMark mark = overscrolled ? draw::mark(0, true, nullptr) : draw::DrawMark{};
        if (color) widgets::pushSurface(*color);
        widgets::beginWindowPadding(pad);
        {
            const layout::BoxScope box{layout::regionBox(), layout::Mirror::None};
            renderContent(frame);
        }
        widgets::endWindowPadding(pad);
        if (color) widgets::popSurface();
        if (overscrolled)
            draw::transform(mark,
                            scroll_region::overscrollTransform(effect, pulled, ImGui::GetCurrentWindow()->InnerRect));
    }
    if (track && m_scrollable) drawScrollIndicator(m_scrollbars);
    if (track && visible) drawRefreshIndicator();
    if (track && m_zoomable) {
        systemPinch(frame);
        wheelZoom(frame);
    }
    ImGui::EndChild();
    if (widgets::focusVisible())
        skin().scrollFocus(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void ScrollView::pinch() {
    // The fingers that land on the view (in the part of it in sight last frame) are its own until they lift; a finger
    // elsewhere on the screen isn't part of its pinch.
    for (const pointer::TouchSample& t : pointer::touchSamples()) {
        const auto it = std::ranges::find(m_fingers, t.press);
        if (t.phase == pointer::TouchPhase::Down) {
            if (it == m_fingers.end() && m_visible.Contains(pointer::toImGui(t.x, t.y))) m_fingers.push_back(t.press);
        } else if ((t.phase == pointer::TouchPhase::Up || t.phase == pointer::TouchPhase::Cancel) &&
                   it != m_fingers.end()) {
            m_fingers.erase(it);
        }
    }
    const std::span<const pointer::Finger> down = pointer::fingers();
    std::erase_if(m_fingers, [&](std::uint64_t press) {
        return std::ranges::find(down, press, &pointer::Finger::press) == down.end();
    });
    // Two of them or more, on a press that landed on this view (the innermost zoomable one under it): their spread
    // zooms, their center pans.
    if (m_fingers.size() >= 2 && touch::zoomView() == m_windowId) {
        touch::takePress(m_windowId);
        std::vector<ImVec2> at;
        at.reserve(m_fingers.size());
        for (const std::uint64_t press : m_fingers) {
            const auto f = std::ranges::find(down, press, &pointer::Finger::press);
            at.push_back(pointer::toImGui(f->x, f->y));
        }
        ImVec2 center{0.0f, 0.0f};
        for (const ImVec2& a : at)
            center = {center.x + a.x, center.y + a.y};
        const float count = static_cast<float>(at.size());
        center = {center.x / count, center.y / count};
        float span = 0.0f;
        for (const ImVec2& a : at)
            span += std::hypot(a.x - center.x, a.y - center.y);
        span /= count;
        // The same fingers as last frame: the change since. A finger more or less starts over from here.
        if (m_pinchFingers == at.size() && m_pinchSpan > 0.0f && span > 0.0f)
            zoomBy(static_cast<double>(span / m_pinchSpan), m_pinchCenter, center);
        m_pinchFingers = at.size();
        m_pinchCenter = center;
        m_pinchSpan = span;
    } else {
        m_pinchFingers = 0;
    }
}

void ScrollView::systemPinch(Frame& frame) {
    // A trackpad's pinch over the view, about the mouse, unless something inside under the mouse took it (a Canvas
    // with onGesture, an inner zoomable view: they render first). The scroll follows on the next frame.
    const float scale = pointer::pinchScale();
    if (scale == 1.0f || !m_hovered || touch::pinchClaimed()) return;
    touch::claimPinch();
    const ImVec2 m = ImGui::GetMousePos();
    zoomBy(static_cast<double>(scale), m, m);
    frame.requestFrame();
}

void ScrollView::wheelZoom(Frame& frame) {
    // About the mouse, as a trackpad's pinch; ImGui doesn't scroll with Ctrl held, so the wheel only zooms.
    const float factor = touch::wheelZoom();
    if (factor == 1.0f || !m_hovered || touch::wheelZoomClaimed()) return;
    touch::claimWheelZoom();
    const ImVec2 m = ImGui::GetMousePos();
    zoomBy(static_cast<double>(factor), m, m);
    frame.requestFrame();
}

void ScrollView::zoomBy(double factor, ImVec2 from, ImVec2 to) {
    const double lo = std::min(m_minZoom, m_maxZoom), hi = std::max(m_minZoom, m_maxZoom);
    if (!std::isfinite(factor) || !(factor > 0.0) || !std::isfinite(lo) || !std::isfinite(hi) || !(lo > 0.0)) return;
    const double current = std::isfinite(m_zoom) && m_zoom > 0.0 ? m_zoom : 1.0;
    const double zoom = std::clamp(current * factor, lo, hi);
    const auto k = static_cast<float>(zoom / current);
    // The content point under `from` (unscrolled content coordinates), scaled by k, goes under `to`.
    const ImVec2 target{std::max(0.0f, (m_scroll.x + from.x - m_contentOrigin.x) * k - (to.x - m_contentOrigin.x)),
                        std::max(0.0f, (m_scroll.y + from.y - m_contentOrigin.y) * k - (to.y - m_contentOrigin.y))};
    if (zoom != m_zoom) {
        m_zoom = zoom;
        notify("zoom");
    }
    if (near(target.x, m_scroll.x) && near(target.y, m_scroll.y)) return;
    // Put through the restore: the content grows (or shrinks) to the new zoom on this frame, and ImGui clamps the
    // scroll to the last frame's range, so it is set again until it sticks.
    m_scroll = target;
    m_restoreFrames = restoreAttempts;
}

void ScrollView::updateRefresh(const touch::Pull& pull) {
    const float threshold = dp(refreshThresholdDp);
    const ImGuiID key = ImGui::GetID("##refreshPull");
    if (pull.held) {
        m_refreshPull = pull.distance * refreshDragFactor;
        motion::jumpTo(key, m_refreshPull); // let go, it moves on from here
        return;
    }
    if (pull.released && !m_refreshing && pull.distance * refreshDragFactor >= threshold) {
        m_refreshing = true;
        notify("refreshing");
        emit("onRefresh");
    }
    // animate() asks for frames until it settles; it starts where the indicator is (a script's `refreshing = true`
    // brings it down from the top).
    if (!motion::hasValue(key)) motion::jumpTo(key, m_refreshPull);
    m_refreshPull = motion::animate(key, m_refreshing ? threshold : 0.0f, 12.0f, 0.25f);
    if (!m_refreshing && m_refreshPull < 0.5f) {
        m_refreshPull = 0.0f;
        motion::forget(key);
    }
}

void ScrollView::drawRefreshIndicator() const {
    if (m_refreshPull <= 0.0f) return;
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const float threshold = dp(refreshThresholdDp);
    // Past the threshold the indicator follows at half the pace, up to half the threshold further.
    const float travel = m_refreshPull <= threshold
                             ? m_refreshPull
                             : threshold + std::min((m_refreshPull - threshold) * 0.5f, threshold * 0.5f);
    const float size = skin().refreshIndicatorSize();
    const ImRect inner = window->InnerRect;
    const ImVec2 center{std::floor((inner.Min.x + inner.Max.x) * 0.5f), inner.Min.y + travel - size * 0.5f};
    // Over the content, child windows (cards, inner views) included, and under the windows over the view (a dialog, a
    // menu): a ViewOverlay, clipped to the view.
    const ViewOverlay overlay;
    if (ImDrawList* dl = overlay.drawList())
        skin().refreshIndicator(dl, center, m_refreshPull / threshold, m_refreshing);
}

bool ScrollView::refreshing() const { return m_refreshing; }
void ScrollView::setRefreshing(bool refreshing) { m_refreshing = refreshing; }
float ScrollView::refreshPull() const { return m_refreshPull; }

void ScrollView::requestScroll(std::optional<float> x, std::optional<float> y) {
    if (!x && !y) return;
    if (x) m_requestX = x;
    if (y) m_requestY = y;
    scrollRequested();
    requestFrame();
}

void ScrollView::notifyScroll() {
    if (m_restoreFrames > 0) return; // a target, not where it is yet
    // The same pixels are other dp after a DPI or app zoom change (the content is laid out again at the new scale): a
    // value that changed with it is told too.
    const float unitPx = dp(1.0f);
    const bool rescaled = unitPx != m_toldUnit;
    m_toldUnit = unitPx;
    const auto unit = static_cast<double>(unitPx);
    if (const double x = static_cast<double>(m_scroll.x) / unit;
        m_scroll.x != m_toldPx.x || (rescaled && x != m_toldX)) {
        m_toldPx.x = m_scroll.x;
        m_toldX = x;
        notify("contentX");
    }
    if (const double y = static_cast<double>(m_scroll.y) / unit;
        m_scroll.y != m_toldPx.y || (rescaled && y != m_toldY)) {
        m_toldPx.y = m_scroll.y;
        m_toldY = y;
        notify("contentY");
    }
}

// The setters keep the value set as what the getters read, so the sync, which calls a setter when the Lua value differs
// from the getter's, doesn't set it again on every frame while it lands (a bind() is read each frame). NaN is ignored.
double ScrollView::contentX() const { return m_toldX; }
void ScrollView::setContentX(double x) {
    if (std::isnan(x)) return;
    bool clamped = false;
    const float px = requestedPixels(x, &clamped);
    m_toldX = x;
    m_toldPx.x = clamped ? -1.0f : px;
    requestScroll(px, std::nullopt);
}
double ScrollView::contentY() const { return m_toldY; }
void ScrollView::setContentY(double y) {
    if (std::isnan(y)) return;
    bool clamped = false;
    const float px = requestedPixels(y, &clamped);
    m_toldY = y;
    m_toldPx.y = clamped ? -1.0f : px;
    requestScroll(std::nullopt, px);
}
void ScrollView::scrollTo(std::optional<double> x, std::optional<double> y) {
    if (x && std::isnan(*x)) x.reset();
    if (y && std::isnan(*y)) y.reset();
    requestScroll(x ? std::optional{requestedPixels(*x)} : std::nullopt,
                  y ? std::optional{requestedPixels(*y)} : std::nullopt);
}
void ScrollView::scrollToTop() { requestScroll(0.0f, 0.0f); }
void ScrollView::scrollToBottom() { requestScroll(std::nullopt, maxScrollRequest); }
void ScrollView::dropScrollRequest() {
    m_requestX.reset();
    m_requestY.reset();
}

void ScrollView::renderContent(Frame& frame) { frame.renderStack(m_spacing); }
bool ScrollView::restoringScroll() const { return m_restoreFrames > 0; }

std::optional<Color> ScrollView::color() const { return m_color; }
void ScrollView::setColor(std::optional<Color> color) { m_color = color; }
std::optional<float> ScrollView::rounding() const { return m_rounding; }
void ScrollView::setRounding(std::optional<float> rounding) { m_rounding = rounding; }
bool ScrollView::border() const { return m_border; }
void ScrollView::setBorder(bool border) { m_border = border; }
std::optional<double> ScrollView::spacing() const { return m_spacing; }
void ScrollView::setSpacing(std::optional<double> spacing) { m_spacing = spacing; }
Align ScrollView::align() const { return m_align; }
void ScrollView::setAlign(Align align) { m_align = align; }
ImVec2 ScrollView::scroll() const { return m_scroll; }

std::optional<UiState> ScrollView::saveUiState() const {
    if (m_lastFrame < 0) return std::nullopt; // never rendered: nothing to keep
    UiState state;
    state.scroll = m_scroll;
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (const auto* w = ctx && m_childWindow != 0
                            ? static_cast<const ImGuiWindow*>(ctx->WindowsById.GetVoidPtr(m_childWindow))
                            : nullptr)
        state.contentSize = w->ContentSize;
    return state;
}

void ScrollView::restoreUiState(const UiState& state) {
    if (!state.scroll) return;
    m_scroll = *state.scroll;
    m_restoreContent = state.contentSize;
    // ImGui clamps a scroll to the content its window measured last frame, which a new window hasn't: its first frame
    // takes the old content's size (m_restoreContent), and the restore is retried until it sticks.
    m_restoreFrames = restoreAttempts;
}
std::optional<Overscroll> ScrollView::overscroll() const { return m_overscroll; }
void ScrollView::setOverscroll(std::optional<Overscroll> overscroll) { m_overscroll = overscroll; }
std::optional<Scrollbars> ScrollView::scrollbars() const { return m_scrollbars; }
void ScrollView::setScrollbars(std::optional<Scrollbars> scrollbars) { m_scrollbars = scrollbars; }
bool ScrollView::scrollable() const { return m_scrollable; }
void ScrollView::setScrollable(bool scrollable) { m_scrollable = scrollable; }
bool ScrollView::zoomable() const { return m_zoomable; }
void ScrollView::setZoomable(bool zoomable) { m_zoomable = zoomable; }
double ScrollView::zoom() const { return m_zoom; }
void ScrollView::setZoom(double zoom) { m_zoom = zoom; }
double ScrollView::minZoom() const { return m_minZoom; }
void ScrollView::setMinZoom(double minZoom) { m_minZoom = minZoom; }
double ScrollView::maxZoom() const { return m_maxZoom; }
void ScrollView::setMaxZoom(double maxZoom) { m_maxZoom = maxZoom; }

} // namespace imlui
