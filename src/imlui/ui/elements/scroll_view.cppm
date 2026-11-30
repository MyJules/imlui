// ScrollView: a scrolling child window, as a typed element. ListView (imlui.ui.elements.list_view) extends it and
// renders only the delegates in view (renderContent).
//
// The scroll position belongs to the element, not to the ImGui window: ImGui keys a child window by its ID
// path, and moving the element elsewhere in the tree (Responsive picking another layout for a size class)
// gives it a new path, so ImGui would start the new window at the top. The element remembers its scroll and
// puts it back when its window appears at another path.
//
// A touch drag on the content scrolls it, and a fast release flings it (imlui.ui.touch_scroll decides which view a
// drag belongs to): the view offers itself to a touch press over it, and moves its scroll by the gesture's delta
// before its window begins, so the content follows the finger on the same frame.
export module imlui.ui.elements.scroll_view;

import std;

import imgui;
import imlui.color;
import imlui.skin;
import imlui.widgets;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.stack_props;
import imlui.ui.layout_box;
import imlui.ui.enum_names;
import imlui.ui.props;
import imlui.ui.touch_scroll;

export namespace imlui {

/// A scrolling child region that stacks its children. It keeps its scroll position when it is rendered somewhere
/// else. ListView extends it.
///
/// Props:   padding = 0, color = unset (transparent), rounding = unset (theme shape.medium), border = false,
///          spacing = unset, align = "start"
/// Raw:     width, height, cull (default true: children out of view are skipped, Renderer::skipOutOfView)
class ScrollView : public Element {
public:
    static void declare(TypeBuilder<ScrollView>& type);

    void render(Frame& frame) final;

    [[nodiscard]] float padding() const; ///< dp inside the window
    void setPadding(float padding);
    [[nodiscard]] std::optional<Color> color() const; ///< background; unset is transparent
    void setColor(std::optional<Color> color);
    [[nodiscard]] std::optional<float> rounding() const; ///< dp; unset uses the theme's medium shape
    void setRounding(std::optional<float> rounding);
    [[nodiscard]] bool border() const;
    void setBorder(bool border);
    /// Gap between children (dp); unset uses ImGui's item spacing. Frame::renderStack() applies it.
    [[nodiscard]] std::optional<double> spacing() const;
    void setSpacing(std::optional<double> spacing);
    /// Horizontal alignment of the children. Frame::renderStack() applies it.
    [[nodiscard]] Align align() const;
    void setAlign(Align align);

    /// The scroll offset in pixels when the element was last rendered.
    [[nodiscard]] ImVec2 scroll() const;

protected:
    /// The content, inside the child window (whose ID scope and layout box are current): the children stacked with
    /// `spacing` and `align` (Frame::renderStack). Not called while the window is clipped away.
    virtual void renderContent(Frame& frame);
    /// Whether the scroll position is being put back into a new window (see render()): a subclass that moves the
    /// scroll itself leaves it alone meanwhile.
    [[nodiscard]] bool restoringScroll() const;

private:
    float m_padding = 0.0f;
    std::optional<Color> m_color;
    std::optional<float> m_rounding;
    bool m_border = false;
    std::optional<double> m_spacing;
    Align m_align = Align::Start;

    ImVec2 m_scroll{0.0f, 0.0f}; ///< what the user scrolled to
    ImGuiID m_windowId = 0;      ///< the child window's ID last frame (0: never rendered)
    ImGuiID m_childWindow = 0;   ///< the child window's own ImGuiWindow::ID last frame (its name's hash)
    int m_lastFrame = -1;        ///< ImGui frame of the last render
    int m_restoreFrames = 0;     ///< frames left to put m_scroll back into a new window
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// A new window knows its content size only after its first frame, and ImGui clamps the scroll to it, so the
/// restore is repeated for a few frames (until it sticks).
constexpr int restoreAttempts = 4;

bool near(float a, float b) { return a - b < 0.5f && b - a < 0.5f; }

/// One axis of the scroll a window takes as it begins on this frame: where a SetScrollY (or X) the content made last
/// frame asked for (a ListView's anchor correction, positionViewAtIndex, keyboard navigation scrolling to an item),
/// else where it is. As ImGui's Begin computes it from the pending target (CalcNextScrollFromScrollTargetAndClamp).
float pendingScroll(float scroll, float target, float ratio, float snapDist, float scrollMax, float size, float deco) {
    if (target >= std::numeric_limits<float>::max()) return scroll; // no target (FLT_MAX)
    if (snapDist > 0.0f) {
        // CalcScrollEdgeSnap: a target near an end goes to the end.
        const float snapMax = scrollMax + size - deco;
        if (target <= snapDist)
            target = target * ratio;
        else if (target >= snapMax - snapDist)
            target = target + (snapMax - target) * ratio;
    }
    return std::clamp(std::round(target - ratio * (size - deco)), 0.0f, std::max(0.0f, scrollMax));
}

/// The scroll the child window (`id`, its ImGuiWindow::ID; 0: none yet) takes as it begins, without a touch delta;
/// `last` when there is no such window.
ImVec2 pendingScroll(ImGuiID id, ImVec2 last) {
    const auto* w =
        id != 0 ? static_cast<const ImGuiWindow*>(ImGui::GetCurrentContext()->WindowsById.GetVoidPtr(id)) : nullptr;
    if (!w) return last;
    return {pendingScroll(w->Scroll.x, w->ScrollTarget.x, w->ScrollTargetCenterRatio.x, w->ScrollTargetEdgeSnapDist.x,
                          w->ScrollMax.x, w->SizeFull.x, w->DecoOuterSizeX1 + w->DecoInnerSizeX1 + w->DecoOuterSizeX2),
            pendingScroll(w->Scroll.y, w->ScrollTarget.y, w->ScrollTargetCenterRatio.y, w->ScrollTargetEdgeSnapDist.y,
                          w->ScrollMax.y, w->SizeFull.y, w->DecoOuterSizeY1 + w->DecoInnerSizeY1 + w->DecoOuterSizeY2)};
}

} // namespace

void ScrollView::declare(TypeBuilder<ScrollView>& type) {
    type.doc("A scrolling child region that stacks its children. It keeps its scroll position when it is rendered "
             "somewhere else (after a `Responsive` switch, say).\n"
             "Natural size: fills the available width and the remaining height (raw `width`, `height`).");
    type.fillsWidth(); // an unset width fills
    type.property("padding", &ScrollView::padding, &ScrollView::setPadding)
        .doc("The inner padding (dp), 0 by default.")
        .property("color", &ScrollView::color, &ScrollView::setColor)
        .doc("The background, also the surface color the children draw on. Unset: transparent.")
        .property("rounding", &ScrollView::rounding, &ScrollView::setRounding)
        .doc("The corner radius (dp). Unset: the theme's `shape.medium`.")
        .property("border", &ScrollView::border, &ScrollView::setBorder)
        .doc("Draws a border (`false`).")
        .property("spacing", &ScrollView::spacing, &ScrollView::setSpacing)
        .doc("The gap between visible children (dp). Unset: ImGui's item spacing.")
        .property("align", &ScrollView::align, &ScrollView::setAlign)
        .doc("Each child's horizontal position by its width: `\"start\"` (default), `\"center\"` or `\"end\"`.");
    rawCullProp(type);
}

void ScrollView::render(Frame& frame) {
    ImGuiChildFlags cf = m_border ? ImGuiChildFlags_Borders : ImGuiChildFlags_None;
    const float pad = m_padding;
    const float rounding = m_rounding ? frame.dp(*m_rounding) : skin().scrollViewRounding();
    if (pad > 0) {
        cf |= ImGuiChildFlags_AlwaysUseWindowPadding;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {frame.dp(pad), frame.dp(pad)});
    }
    if (m_color) ImGui::PushStyleColor(ImGuiCol_ChildBg, m_color->vec4());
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
        if (m_restoreFrames > 0) ImGui::SetNextWindowScroll(m_scroll);
    }
    // A touch drag or fling that this view owns: the new scroll, applied as the window begins (ImGui clamps it to the
    // range). Not while the scroll is being put back into a new window. The finger's delta adds to the scroll the
    // window would take anyway (`base`), not to last frame's: the content may have moved it since (a ListView keeping
    // its anchor row in place as rows above it are measured), and SetNextWindowScroll replaces that target.
    ImVec2 touchWanted{0.0f, 0.0f};
    ImVec2 base = m_scroll;
    if (track && m_restoreFrames == 0) {
        touchWanted = touch::scrollDelta(m_windowId);
        if (touchWanted.x != 0.0f || touchWanted.y != 0.0f) {
            base = pendingScroll(m_childWindow, m_scroll);
            // SetNextWindowScroll leaves an axis given as negative alone.
            ImGui::SetNextWindowScroll({touchWanted.x != 0.0f ? std::max(0.0f, base.x + touchWanted.x) : -1.0f,
                                        touchWanted.y != 0.0f ? std::max(0.0f, base.y + touchWanted.y) : -1.0f});
        }
    }

    // Unset: the available width (the layout box), and ImGui's default height (0: the remaining space).
    const bool visible = ImGui::BeginChild("##scroll", {frame.resolvedWidth(), frame.resolvedHeight(0.0f)}, cf);
    ImGui::PopStyleVar();
    if (m_color) ImGui::PopStyleColor();
    if (pad > 0) ImGui::PopStyleVar();

    if (track) {
        m_childWindow = ImGui::GetCurrentWindow()->ID;
        const ImVec2 now{ImGui::GetScrollX(), ImGui::GetScrollY()};
        // Measured from `base`: a content scroll isn't taken for the fling hitting an end.
        touch::scrolled(m_windowId, touchWanted, {now.x - base.x, now.y - base.y});
        touch::offer(
            m_windowId,
            ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem),
            ImGui::GetScrollMaxX() > 0.0f, ImGui::GetScrollMaxY() > 0.0f);
        touch::holdActive(m_windowId);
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
    }

    // Clipped away (scrolled out of view): the content isn't rendered, so its sizes in the layout cache stay what they
    // were, instead of the near-zero sizes items get under SkipItems.
    if (visible) {
        if (m_color) md::pushSurface(*m_color);
        {
            const layout::BoxScope box{layout::regionBox(), layout::Mirror::None};
            renderContent(frame);
        }
        if (m_color) md::popSurface();
    }
    ImGui::EndChild();
}

void ScrollView::renderContent(Frame& frame) { frame.renderStack(m_spacing); }
bool ScrollView::restoringScroll() const { return m_restoreFrames > 0; }

float ScrollView::padding() const { return m_padding; }
void ScrollView::setPadding(float padding) { m_padding = padding; }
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

} // namespace imlui
