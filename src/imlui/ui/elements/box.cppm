// Box: children layered over each other, each placed by its own `anchor` and margins, as a typed element.
//
// The children share the box's area instead of stacking: each is placed in it by its `anchor` (a corner, an edge's
// middle, or the center) inset by its margins, at the size it will render at (its intrinsic size, else last frame's,
// like a Row's children). Later children draw over earlier ones and take the mouse first.
//
// Layers: the first visual child renders inline, in the box's window (it holds that place while hidden, so the others
// keep theirs). Every later one renders in a child window of its own (transparent, as large as the child), because
// ImGui draws a window's child windows after the window's own content: a badge drawn inline after a Card (a child
// window) would show under the card. Sibling child windows draw in the order they were begun, and ImGui sends the mouse
// to the topmost window under it, so a layer is above the ones before it for drawing and input alike. Inside a
// layer's window the box's ID seed is pushed again, so the child's ImGui IDs (and its key in the layout cache) are the
// ones it would have inline.
//
// A child whose size isn't known yet (its first frame, without an intrinsic size) renders unseen, inline, and the
// next frame (requested) places it.
//
// A child that doesn't fill the width is placed by its own width, so its layout box is placed by size
// (layout::Box::placedBySize): an aligned stack in it aligns its children in its widest child, where the anchor put
// it, not in the area from there to the box's right edge.
//
// A negative margin moves a child past the box's edge, as in CSS (a badge overhanging a card's corner). The overhang
// doesn't count for layout: the box is as large as it would be without it, and the window's content doesn't grow
// past the box for it. It is cut by the clip rect of the window the box is in (a Card's, a ScrollView's, the
// window's inner rect, half its padding in from its edge), like anything drawn there: it shows where that window has
// room around the box.
//
// A child larger than the box makes the box as large (childrenArea()): the others are anchored in that size, and a fill
// fills it. What doesn't fill is laid out in the size the box asks for all the same (a text wraps there), so no size
// that makes the box comes from the size it makes, and the box is its own size again when the larger child goes.
//
// Padding (Padding): the children's area is the box less its padding; their anchors and margins place them in it. The
// box's own size (its width, a fixed or fill height, or the tallest child with its margins) includes the padding.
export module imlui.ui.elements.box;

import std;

import imgui;
import imlui.controls;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.props;
import imlui.types.type_builder;
import imlui.runtime.draw_transform;
import imlui.runtime.item_size;
import imlui.runtime.layout_box;
import imlui.runtime.layout_cache;
import imlui.runtime.owned_windows;
import imlui.ui.elements.stack_props;
import imlui.ui.renderer;

export namespace imlui {

/// Where a Box child sits in the box: a corner, the middle of an edge, or the center.
enum class Anchor { TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight };

/// A Box child's anchor and margins, read from its own table (`anchor`, `margin`, `marginLeft`, ...).
struct BoxPlacement {
    Anchor anchor = Anchor::TopLeft;
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f; ///< pixels

    /// A negative margin: what of the child is past the box doesn't count for the box's size.
    [[nodiscard]] bool overhangs() const { return left < 0.0f || top < 0.0f || right < 0.0f || bottom < 0.0f; }
};

/// Children layered over each other, each placed by its `anchor` and margins.
///
/// Props:   padding = 0, paddingLeft, paddingTop, paddingRight, paddingBottom (Padding: the children's area is the box
///          less it)
/// Raw:     width (unset: fills the available width), height (fixed; -1 fills the height left below; unset: the
///          tallest child with its margins), both padding included
/// Child:   anchor = "topLeft" ("top", "topRight", "left", "center", "right", "bottomLeft", "bottom",
///          "bottomRight"), margin = 0 (dp on every side), marginLeft, marginTop, marginRight, marginBottom (each
///          overrides `margin` on its side; negative: past the box's edge)
class Box final : public Element, public Padding {
public:
    static void declare(TypeBuilder<Box>& type);

    void render(Frame& frame) override;
    /// Its width (the available width unless set), and its height: fixed, or the tallest child with its margins when
    /// every visual child has an intrinsic size; as large as a child that is larger. None for a fill height.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

private:
};

} // namespace imlui

module :private;

namespace imlui {

/// The anchor named `name` ("topLeft", "center", ...), or nullopt.
[[nodiscard]] std::optional<Anchor> anchorNamed(std::string_view name);

namespace {

constexpr std::pair<Anchor, std::string_view> anchorNames[] = {
    {Anchor::TopLeft, "topLeft"},       {Anchor::Top, "top"},       {Anchor::TopRight, "topRight"},
    {Anchor::Left, "left"},             {Anchor::Center, "center"}, {Anchor::Right, "right"},
    {Anchor::BottomLeft, "bottomLeft"}, {Anchor::Bottom, "bottom"}, {Anchor::BottomRight, "bottomRight"},
};

/// The share of the free space before the child, across (x) and down (y): 0, 0.5 or 1.
ImVec2 anchorFactors(Anchor a) {
    const auto i = static_cast<int>(a);
    return {static_cast<float>(i % 3) * 0.5f, static_cast<float>(i / 3) * 0.5f};
}

BoxPlacement placementOf(const Frame& frame, const luaui::Node& child) {
    BoxPlacement p;
    if (child.has("anchor")) {
        const std::string name = child.string("anchor");
        if (const std::optional<Anchor> a = anchorNamed(name))
            p.anchor = *a;
        else
            luaui::reportError("Box: unknown anchor '" + name +
                               "' (topLeft, top, topRight, left, center, right, bottomLeft, bottom, bottomRight)");
    }
    const float all = child.numf("margin", 0.0f);
    // Negative: past the box's edge (see the top of this file).
    const auto side = [&](const char* key) { return frame.dp(child.has(key) ? child.numf(key, 0.0f) : all); };
    p.left = side("marginLeft");
    p.top = side("marginTop");
    p.right = side("marginRight");
    p.bottom = side("marginBottom");
    return p;
}

/// Where the window's content reached before it is where it reaches after. For a layer with a negative margin, so its
/// overhang (and its child window's item) doesn't widen the window's content or the box's group (the box's Dummy gives
/// the box's own extent); and for a layer's child window, which is rounded up to whole pixels.
class ContentExtentGuard {
public:
    explicit ContentExtentGuard(bool active)
        : m_window{active ? ImGui::GetCurrentWindow() : nullptr}, m_max{m_window ? m_window->DC.CursorMaxPos : ImVec2{}} {}
    ~ContentExtentGuard() {
        if (m_window) m_window->DC.CursorMaxPos = m_max;
    }
    ContentExtentGuard(const ContentExtentGuard&) = delete;
    ContentExtentGuard& operator=(const ContentExtentGuard&) = delete;
    ContentExtentGuard(ContentExtentGuard&&) = delete;
    ContentExtentGuard& operator=(ContentExtentGuard&&) = delete;

private:
    ImGuiWindow* m_window;
    ImVec2 m_max;
};

/// The box's height prop in pixels: > 0 fixed, < 0 a fill, 0 automatic.
float heightProp(const Frame& frame) { return frame.size("height"); }

/// Whether the child fills the height left for it.
bool fillsHeight(const Frame::Child& child) { return sizeProp(child.node(), "height") < 0.0f; }

/// Less than this past the box is a sum's rounding, not a larger child.
constexpr float roundingSlack = 0.01f;

/// The children's area: the box less its padding.
struct ChildrenArea {
    ImVec2 size;
    bool known = true; ///< every child's size was
};

/// `declared`, or as large as a child that is larger and doesn't overhang. `autoHeight`: as high as the tallest child
/// with its margins. `sizeOf(child, width)`: a child's size in that width, when it is known.
template <class SizeOf>
ChildrenArea childrenArea(const Frame& frame, const Insets& in, ImVec2 declared, bool autoHeight, SizeOf&& sizeOf) {
    ChildrenArea out{.size = declared};
    ImVec2& area = out.size;
    const auto reach = [](float& side, float end) {
        if (end > side + roundingSlack) side = end;
    };
    const auto measure = [&](float fillWidth) {
        area.y = declared.y;
        frame.forEachChild([&](Frame::Child& c) {
            if (!c.isVisual()) return;
            const BoxPlacement p = placementOf(frame, c.node());
            const bool fills = c.fillsWidth();
            const float width = std::max(0.0f, (fills ? fillWidth : declared.x) - p.left - p.right);
            const std::optional<ImVec2> size = sizeOf(c, width);
            if (!size) out.known = false;
            // A fill's last size is the box's own: only one that says it needs more makes the box larger.
            const std::optional<ImVec2> wide = fills ? c.intrinsicSize(width) : size;
            if (wide && !p.overhangs()) reach(area.x, p.left + wide->x - in.right);
            if (!size) return;
            if (autoHeight)
                area.y = std::max(area.y, size->y + p.top + p.bottom);
            else if (!p.overhangs() && !fillsHeight(c))
                reach(area.y, p.top + size->y - in.bottom);
        });
    };
    measure(declared.x);
    // The fills are as wide as that, and another height maybe.
    if (const float width = area.x; width > declared.x) {
        measure(width);
        area.x = width;
    }
    return out;
}

} // namespace

std::optional<Anchor> anchorNamed(std::string_view name) {
    for (const auto& [anchor, n] : anchorNames)
        if (n == name) return anchor;
    return std::nullopt;
}

void Box::declare(TypeBuilder<Box>& type) {
    type.doc(
            "Children layered over each other instead of stacked: each is placed in the box by its own `anchor` "
            "(`\"topLeft\"` by default, `\"center\"`, `\"bottomRight\"`, ...) and margins (`margin`, `marginLeft`, "
            "`marginTop`, `marginRight`, `marginBottom`, in dp). Later children draw over earlier ones and take the "
            "mouse first.\n"
            "Raw `width`: unset, the box fills the available width. Raw `height`: fixed, `-1` for the height left "
            "below, or unset for the tallest child with its margins. Both include the padding: the children are placed "
            "in the box less it.\n"
            "`Box { height = \"fill\", Text { \"Hello\", anchor = \"center\" } }` centers the text in what is left of "
            "the window.")
        .fillsWidth();
    paddingProps(type, "0");
}

void Box::render(Frame& frame) {
    // The box's own top-left and size, padding included; its children's area (`start`, `boxW`, `boxH`) is inside it.
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const Insets in = insets(frame);
    const std::optional<float> fillBottom = paddedBottom(in);
    const ImVec2 start{corner.x + in.left, in.top > 0.0f ? std::trunc(corner.y + in.top) : corner.y};
    const float top = start.y - corner.y; // the top padding, to a whole pixel
    // The type fills by default: unset is the available width.
    const float boxW = std::max(0.0f, frame.resolvedWidth(0.0f) - in.left - in.right);
    const float hp = heightProp(frame);
    const bool autoHeight = hp == 0.0f;

    // The height: fixed, a fill, or the tallest child's with its margins; then what a larger child makes of both.
    // (Expected sizes, read before rendering: the layout cache gets another frame when one was stale.)
    const float boxH = autoHeight ? 0.0f : std::max(0.0f, frame.resolvedHeight(0.0f) - top - in.bottom);
    const ImVec2 area = childrenArea(frame, in, {boxW, boxH}, autoHeight, [&](Frame::Child& c, float width) {
                            const std::optional<ImVec2> size = c.expectedSize(width);
                            if (!size) return size;
                            const bool measured = !c.intrinsicSize(width);
                            if (measured && !c.fillsWidth()) layout::assumeWidth(c.id(), size->x);
                            if (autoHeight || (measured && !fillsHeight(c))) layout::assumeHeight(c.id(), size->y);
                            return size;
                        }).size;

    const ImGuiChildFlags childFlags = ImGuiChildFlags_NavFlattened;
    const ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                                         ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings;
    // The inline layer is the first visual child's, hidden or not: a child keeps its layer (inline or its own window,
    // where ImGui keeps its state: an open tree, a scroll position) when an earlier sibling is shown or hidden.
    bool inlineFree = true;
    frame.renderer().forEachChild(frame.node(), [&](const Renderer::ChildRef& ref) {
        if (!ref.shown()) {
            if (ref.kind() == Renderer::Types::Kind::Visual) inlineFree = false;
            return;
        }
        Frame::Child c{frame, ref};
        if (!c.isVisual()) {
            c.render();
            return;
        }
        const bool inlineLayer = std::exchange(inlineFree, false);
        const BoxPlacement p = placementOf(frame, c.node());
        const ContentExtentGuard keepExtent{p.overhangs()};
        const ImVec2 f = anchorFactors(p.anchor);
        const float areaX = start.x + p.left, areaY = start.y + p.top;
        const float areaW = std::max(0.0f, area.x - p.left - p.right);
        const float areaH = std::max(0.0f, area.y - p.top - p.bottom);
        // Where a larger child made the box larger, one that doesn't fill has the room it would have without that, at
        // its anchor.
        const float childW = c.fillsWidth() ? areaW : std::max(0.0f, boxW - p.left - p.right);
        const float childH = fillsHeight(c) ? areaH : std::max(0.0f, boxH - p.top - p.bottom);

        const std::optional<ImVec2> size = c.expectedSize(childW);
        layout::Box room = layout::boxTo(areaX + childW + (areaW - childW) * f.x);
        // Without a height of its own, the area has no bottom: a fill height inside reaches the window's (less the
        // box's bottom padding).
        room.bottom = autoHeight ? fillBottom : std::optional<float>{areaY + childH + (areaH - childH) * f.y};
        // Placed by its own width unless it fills: an aligned stack aligns in its widest child (see the top).
        room.placedBySize = !c.fillsWidth();
        if (!size) {
            // Its first frame: measured unseen at the area's top-left, placed on the next (requested) frame.
            ImGui::SetCursorScreenPos({areaX, areaY});
            const layout::BoxScope box{room};
            c.renderUnseen();
            return;
        }
        // Its anchor and a later layer's window and extent go by that size: another frame when it renders at another
        // (a fill in a box that got lower would reach out of it, and push what comes after the box away).
        if (!inlineLayer || f.x > 0.0f) layout::assumeWidth(c.id(), size->x);
        if (!inlineLayer || f.y > 0.0f) layout::assumeHeight(c.id(), size->y);
        const ImVec2 pos{areaX + std::floor(std::max(0.0f, areaW - size->x) * f.x),
                         areaY + std::floor(std::max(0.0f, areaH - size->y) * f.y)};
        ImGui::SetCursorScreenPos(pos);
        if (inlineLayer) {
            const layout::BoxScope box{room};
            if (!c.render()) ImGui::Dummy({0.0f, 0.0f});
            return;
        }
        // A later layer: in a child window of its own, as large as the child, so it draws (and is hovered) above
        // the layers before it, child windows among them. The box's ID seed inside keeps the child's IDs.
        const ImGuiID seed = imgui::currentIdSeed();
        ImGui::PushOverrideID(c.id());
        const ImGuiID windowId = ImGui::GetID("##imlui.box.layer");
        ImGui::PopID();
        // What the child draws past its rect (an outline stroked across its fractional edge: ImGui truncates a child
        // window's size; a focus ring, a shadow) isn't cut at the window's edge: its clip rect reaches `bleed` further,
        // within the box window's own clip. The window itself stays as large as the child, as it takes the mouse.
        const ImDrawList* outer = ImGui::GetWindowDrawList();
        const ImVec2 outerMin = outer->GetClipRectMin(), outerMax = outer->GetClipRectMax();
        const float bleed = frame.dp(16.0f);
        const ImVec2 windowSize{std::max(1.0f, std::ceil(size->x)), std::max(1.0f, std::ceil(size->y))};
        {
            // The window's item, rounded up to whole pixels, isn't the layer's place in the layout: see below.
            const ContentExtentGuard keepRounding{true};
            const bool shown = ImGui::BeginChild(windowId, windowSize, childFlags, windowFlags);
            windows::note();
            if (shown) {
                ImGui::PushClipRect({std::max(outerMin.x, pos.x - bleed), std::max(outerMin.y, pos.y - bleed)},
                                    {std::min(outerMax.x, pos.x + windowSize.x + bleed),
                                     std::min(outerMax.y, pos.y + windowSize.y + bleed)},
                                    false);
                ImGui::PushOverrideID(seed);
                // Moved or scaled by its visual props, the child is cut to the box window's clip rect, as the first
                // layer is, not to this one, about its own rect: moved past it, it would show only where the two
                // overlap.
                draw::setLayerBound(c.id(), {outerMin.x, outerMin.y, outerMax.x, outerMax.y});
                {
                    const layout::BoxScope box{room};
                    if (!c.render()) ImGui::Dummy({0.0f, 0.0f});
                }
                draw::setLayerBound(0, {});
                ImGui::PopID();
                ImGui::PopClipRect();
            }
            ImGui::EndChild();
        }
        // The layer's extent is its own size: the rounding made a box that a layer fills up to a pixel larger.
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy(*size);
    });

    // The box's extent: the layers overlap, so the cursor goes back to its top-left.
    ImGui::SetCursorScreenPos(corner);
    ImGui::Dummy({std::max(1.0f, in.left + area.x + in.right), std::max(1.0f, top + area.y + in.bottom)});
}

std::optional<ImVec2> Box::intrinsicSize(const Frame& frame, float maxWidth) {
    const float hp = heightProp(frame);
    if (hp < 0.0f) return std::nullopt; // a fill height depends on where it renders
    // render() in numbers: the children's area less the padding (the top one to a whole pixel), then the padding.
    const Insets in = insets(frame);
    const float top = std::trunc(in.top);
    const float boxW = std::max(0.0f, frame.widthIn(maxWidth, 0.0f) - in.left - in.right);
    const float boxH = std::max(0.0f, hp - top - in.bottom);
    const ChildrenArea area = childrenArea(frame, in, {boxW, boxH}, hp == 0.0f,
                                           [](const Frame::Child& c, float width) { return c.intrinsicSize(width); });
    if (hp == 0.0f && !area.known) return std::nullopt; // only a box as tall as its children needs them all
    return ImVec2{std::max(1.0f, in.left + area.size.x + in.right), std::max(1.0f, top + area.size.y + in.bottom)};
}

} // namespace imlui
