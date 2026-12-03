// The stack layout: children top to bottom, each at the stack's left edge or placed by the stack's `align`, the gap
// its `spacing` asks for, children out of view culled (Renderer::Culling). Column, ScrollView, Card, Tab, Section, the
// windows and dialogs render their content with it (Frame::renderStack) and size it with stackSize()
// (Frame::stackSize). Free functions over a Renderer: they use only its public interface (forEachChild, render, the
// culling helpers). A Frame reaches them through its RenderHost: this module installs them in the Renderer
// (Renderer::setStackLayout), which can't import it.
export module imlui.ui.stack_layout;

import std;

import lua;
import imgui;
import imlui.theme.dpi;
import imlui.lua.node;
import imlui.types.lua_convert;
import imlui.runtime.item_size;
import imlui.runtime.layout_box;
import imlui.runtime.layout_cache;
import imlui.ui.culling;
import imlui.ui.enum_names;
import imlui.types.props;
import imlui.ui.renderer;

export namespace imlui {

/// How a stack with a height of its own (a Column's `height`) distributes it, in pixels: `offset` before the
/// first child (`justify` center / end), `extraGap` added to every gap (`spaceBetween`), and `fillHeight`, the
/// height a child with a fill height (`height = -1`, fill minus) resolves against: each such child renders in a
/// layout box whose bottom is that far below it. With `fillHeight` 0 a fill height keeps the usual rule (the
/// height left below it).
struct StackFlow {
    float offset = 0.0f;
    float extraGap = 0.0f;
    float fillHeight = 0.0f;
};

/// Renders the children of `node` top-to-bottom. `spacing` (dp) overrides the gap between visible items; `align`
/// positions them horizontally in the layout box (imlui.runtime.layout_box), by their intrinsic widths or else last
/// frame's (imlui.runtime.layout_cache). Returns the right edge (screen x) of the widest visual child, or the stack's
/// left edge without one: for a container that pads its content on the right.
float renderStack(Renderer& renderer, const luaui::Node& node);
/// The same with the gap given: an element that holds its `spacing` synced (Column, ScrollView, Card) passes it, so
/// the stack doesn't read it from the table again. (`align` is read from the table: a name that isn't an Align
/// places the children at the start, while the element's property keeps the value it had.)
float renderStack(Renderer& renderer, const luaui::Node& node, std::optional<double> spacing);
/// The same, distributing a height of the stack's own (StackFlow).
float renderStack(Renderer& renderer, const luaui::Node& node, std::optional<double> spacing, const StackFlow& flow);

/// The `align` renderStack(node) places the children by, read from the table (a value or a binding): Start when
/// it is unset or not an Align name. The element's `align` property (Column's, StackAlign) reports such a name,
/// once, when its field is written: this read doesn't, as it runs every frame.
[[nodiscard]] Align stackAlign(const luaui::Node& node);

/// The size renderStack(node) takes with `maxWidth` available, composed from the visual children's intrinsic
/// sizes (and ImGui's whole-pixel line advance); {0, 0} without visual children. nullopt when a child has none,
/// or when an aligned stack is in an auto-sized window (it aligns in the widest child of the last frame).
[[nodiscard]] std::optional<ImVec2> stackSize(Renderer& renderer, const luaui::Node& node, float maxWidth);
[[nodiscard]] std::optional<ImVec2> stackSize(Renderer& renderer, const luaui::Node& node, float maxWidth,
                                              std::optional<double> spacing);

} // namespace imlui

module :private;

namespace imlui {

using luaui::Node;
using ChildRef = Renderer::ChildRef;

namespace {

/// The width a stack aligns its children in, and how it finds it.
struct StackWidth {
    float align = 0.0f;    ///< alignFactor() of its `align`: 0 at the start
    float boxAvail = 0.0f; ///< the layout box's width
    float avail = 0.0f;    ///< the width `align` places the children in
    float x0 = 0.0f;       ///< the stack's left edge (screen x)
    /// In an auto-sized window: aligned in the widest child of the last frame.
    bool fit = false;
    /// Placed by its own width: aligned in its intrinsic width, else in the widest child of the last frame.
    bool bySize = false;
    ImGuiID widestKey = 0; ///< where the widest child's width is kept (fit, bySize), else 0
};

/// The width renderStack() aligns the children of `node` in (and the width it assumes for the stack in the layout
/// cache, when it aligns in its widest child).
StackWidth stackWidth(Renderer& renderer, const Node& node, std::optional<double> spacing) {
    StackWidth w;
    w.align = alignFactor(stackAlign(node));
    w.boxAvail = layout::availableWidth();
    w.avail = w.boxAvail;
    w.x0 = ImGui::GetCursorScreenPos().x;
    // In an auto-sized window the stack is as wide as its widest child (a fill there is only the window's minimum
    // width), so `align` places the children in that width, as measured on the last frame. Not in the window's
    // width: it would follow the window, which follows the aligned children.
    w.fit = w.align > 0.0f && layout::shrinkToFit();
    // Placed by its own width (a Row's child that doesn't fill, an aligned stack's child, layout::placedBySize): the
    // stack is as wide as its widest child, its intrinsic width, and `align` places the children in that. Not in the
    // box, which is what the parent leaves (the rest of a row): the stack would take it, and push what follows.
    // Without an intrinsic width, the widest child of the last frame.
    w.bySize = w.align > 0.0f && !w.fit && layout::placedBySize();
    w.widestKey = w.fit || w.bySize ? ImGui::GetID("##imlui.stackWidth") : 0;
    if (w.fit) {
        const float last = layout::lastSize(w.widestKey).value_or(ImVec2{}).x;
        layout::assumeWidth(w.widestKey, last);
        w.avail = std::max(w.avail, last);
    } else if (w.bySize) {
        const std::optional<ImVec2> content = stackSize(renderer, node, w.boxAvail, spacing);
        w.avail = content ? content->x : layout::lastSize(w.widestKey).value_or(ImVec2{}).x;
        layout::assumeWidth(w.widestKey, w.avail);
    }
    return w;
}

/// One renderStack() over the children, in order (child()): where each goes, and what the ones laid out so far took.
class StackPass {
public:
    StackPass(Renderer& renderer, const Node& node, std::optional<double> spacing, const StackFlow& flow,
              const StackWidth& width, Renderer::Culling& culling)
        : m_renderer{renderer}, m_state{node.state()}, m_spacing{spacing}, m_flow{flow}, m_w{width}, m_culling{culling},
          m_pins{culling.pins()}, m_cull{culling.culls()}, m_cullBelow{culling.cullsBelow()}, m_right{width.x0} {}

    /// `justify` center / end: the first child starts lower (a whole pixel, like ImGui's lines).
    void justify() const;
    /// Lays out the next child.
    void child(const ChildRef& ref);
    /// Records the widest child (when the stack aligns in it); returns the right edge of the widest visual child.
    [[nodiscard]] float finish() const;

private:
    /// Where a child goes across, by the stack's `align`.
    struct Placement {
        bool fills = false;      ///< it fills the width (asked once)
        bool unseen = false;     ///< no width known yet: it renders unseen (Renderer::renderUnseen)
        float fillOffset = 0.0f; ///< a filling child's offset, rendered in a box inset by it
    };

    /// Moves the cursor down by the gap before a child (its `spacing`, a StackFlow's extra gap).
    void gapBefore() const;
    /// The box a child with a fill height renders in, in a stack with a height of its own.
    [[nodiscard]] layout::Box fillShare() const;
    /// A child below the view, culled by its size in the layout cache (Renderer::skipOutOfView): counted, true.
    bool skipCulled(const ChildRef& ref);
    /// A child never measured below the view, past this frame's converging renders: laid out at the average height of
    /// the children so far, true.
    bool skipUnmeasured(const ChildRef& ref, const Node& c);
    /// Places a child across by the stack's `align` (`key` its ImGui ID, for its width on the last frame).
    Placement place(const ChildRef& ref, const Node& c, ImGuiID key) const;
    /// Renders a placed child; whether it rendered.
    bool renderPlaced(const ChildRef& ref, const Node& c, const Placement& at);
    /// Counts the child just rendered (the last item), or ends the cursor move when it didn't render.
    void noteRendered(bool rendered);
    /// Counts a child laid out `size` big up to the screen x `right` (rendered or culled).
    void noteLaidOut(float right, ImVec2 size);

    Renderer& m_renderer;
    lua::State* m_state;
    std::optional<double> m_spacing;
    const StackFlow& m_flow;
    const StackWidth& m_w;
    Renderer::Culling& m_culling;
    bool m_pins;
    bool m_cull;
    bool m_cullBelow;
    float m_right;
    float m_widest = 0.0f;
    // The heights of the visual children laid out so far (rendered or culled): their average is the estimate for a
    // child never measured yet.
    float m_knownHeights = 0.0f;
    int m_known = 0;
    bool m_first = true;
};

void StackPass::justify() const {
    if (m_flow.offset > 0.0f) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos({at.x, std::floor(at.y + m_flow.offset)});
    }
}

void StackPass::child(const ChildRef& ref) {
    if (!m_culling.next(ref)) {
        m_renderer.render(ref);
        return;
    }
    if (!ref.shown()) return;
    const Node c{m_state, ref.index()};
    if (!m_first) gapBefore();
    // A fill height in a stack with a height of its own: resolved in its share (the box's bottom).
    std::optional<layout::BoxScope> share;
    if (m_flow.fillHeight > 0.0f && sizeProp(c, "height") < 0.0f) share.emplace(fillShare());
    // Every child starts at the stack's left edge, set explicitly: ImGui starts a new line at the window's
    // whole-pixel indent, which would put the children after the first a fraction of a pixel left of it in a
    // stack that starts at a fractional x (after a Text in a Row), and their sizes would no longer compose.
    ImGui::SetCursorScreenPos({m_w.x0, ImGui::GetCursorScreenPos().y});
    if (m_cullBelow && (skipCulled(ref) || skipUnmeasured(ref, c))) {
        m_first = false;
        return;
    }
    const ImGuiID key = m_pins ? m_culling.key(ref, true) : m_w.align > 0.0f ? Renderer::imguiId(ref.identity().id) : 0;
    const Placement at = place(ref, c, key);
    // A child placed by its width: an aligned stack in it aligns in its own (see StackWidth::bySize).
    std::optional<layout::BoxScope> placedBox;
    if (m_w.align > 0.0f && !m_w.fit && !at.fills && !layout::placedBySize())
        placedBox.emplace(layout::placedBySizeBox(), layout::Mirror::None);
    const cull::Watch watch = m_pins ? cull::watch() : cull::Watch{};
    const bool rendered = renderPlaced(ref, c, at);
    if (m_pins && rendered && cull::held(watch)) cull::pin(key);
    noteRendered(rendered);
    m_first = false;
}

void StackPass::gapBefore() const {
    if (!m_spacing && !(m_flow.extraGap > 0.0f)) return;
    const float gap = m_spacing ? static_cast<float>(*m_spacing) * dpiScale() - ImGui::GetStyle().ItemSpacing.y : 0.0f;
    const float y = ImGui::GetCursorPosY() + gap + m_flow.extraGap;
    ImGui::SetCursorPosY(m_flow.extraGap > 0.0f ? std::floor(y) : y);
}

layout::Box StackPass::fillShare() const {
    layout::Box b = layout::insetBox(0.0f);
    b.bottom = ImGui::GetCursorScreenPos().y + m_flow.fillHeight;
    return b;
}

bool StackPass::skipCulled(const ChildRef& ref) {
    // Out of view: only its size from the layout cache, placed where `align` would place it.
    const auto culled =
        m_renderer.skipOutOfView(m_culling.key(ref, false), ImGui::GetCursorScreenPos(), m_w.avail, m_w.align, !m_cull);
    if (!culled) return false;
    noteLaidOut(culled->at.x + culled->size.x, culled->size);
    return true;
}

bool StackPass::skipUnmeasured(const ChildRef& ref, const Node& c) {
    // Never measured (a long page's first frame), below the view, and past this frame's converging renders: laid out
    // at the average height of its siblings so far (no width: it widens nothing), and measured on a later frame
    // (asked for). Not when its subtree holds a non-visual element: that renders now, to pin it.
    const ImGuiID k = m_culling.key(ref, false);
    if (m_known > 0 && cull::belowView(ImGui::GetCursorScreenPos().y) && !cull::pinned(k) && !layout::lastSize(k) &&
        !m_renderer.takeConvergeRenders() && !m_culling.holdsNonVisual(c)) {
        ImGui::Dummy({0.0f, m_knownHeights / static_cast<float>(m_known)});
        m_renderer.noteProvisional();
        m_renderer.requestConvergeFrame();
        return true;
    }
    return false;
}

StackPass::Placement StackPass::place(const ChildRef& ref, const Node& c, ImGuiID key) const {
    Placement at;
    at.fills = m_w.align > 0.0f && ref.fillsWidth(); // asked once: it is read again by the caller
    if (!(m_w.align > 0.0f)) return at;
    const float width = ref.width();
    if (at.fills) {
        // A fill or fill-minus child's width is known up front: the box's width (less N). It is placed by it
        // and rendered in a box that starts where it does and is as wide as the stack's, so it resolves to
        // that width again: settled on its first frame, with no cached width (which, read back through its
        // own offset, would converge only geometrically).
        const float w = resolveSize(width != 0.0f ? width : -1.0f, m_w.boxAvail, 0.0f);
        at.fillOffset = std::max(0.0f, (m_w.avail - w) * m_w.align);
        ImGui::SetCursorScreenPos({m_w.x0 + at.fillOffset, ImGui::GetCursorScreenPos().y});
    } else {
        // Placed by its intrinsic width, else by its width on the last frame; render() records the one it
        // takes (another frame if it differs). On its first frame without either, it renders unseen.
        std::optional<float> w;
        if (const auto intrinsic = m_renderer.intrinsicSize(c, m_w.avail))
            w = intrinsic->x;
        else if (const auto last = layout::lastSize(key))
            w = last->x;
        at.unseen = !w;
        layout::assumeWidth(key, w.value_or(0.0f));
        ImGui::SetCursorScreenPos(
            {m_w.x0 + std::max(0.0f, (m_w.avail - w.value_or(0.0f)) * m_w.align), ImGui::GetCursorScreenPos().y});
    }
    return at;
}

bool StackPass::renderPlaced(const ChildRef& ref, const Node& c, const Placement& at) {
    if (at.unseen) return m_renderer.renderUnseen(m_state, ref.index());
    if (at.fillOffset > 0.0f) {
        const layout::BoxScope box{layout::insetBox(-at.fillOffset)};
        return m_renderer.renderShown(c, ref.identity());
    }
    return m_renderer.renderShown(c, ref.identity());
}

void StackPass::noteRendered(bool rendered) {
    if (rendered) {
        noteLaidOut(ImGui::GetItemRectMax().x, ImGui::GetItemRectSize());
    } else {
        // Not rendered after all (no instance, or past maxDepth): ImGui asserts when the cursor was moved past the
        // content and no item follows, so end the move with an empty one.
        ImGui::Dummy({0.0f, 0.0f});
    }
}

void StackPass::noteLaidOut(float right, ImVec2 size) {
    if (m_w.align > 0.0f) m_widest = std::max(m_widest, size.x);
    m_right = std::max(m_right, right);
    m_knownHeights += size.y;
    ++m_known;
}

float StackPass::finish() const {
    if (m_w.fit || m_w.bySize) layout::recordSize(m_w.widestKey, {m_widest, 0.0f});
    return m_right;
}

} // namespace

Align stackAlign(const Node& node) {
    lua::State* state = node.state();
    node.push("align");
    const Align align = LuaConvert<Align>::get(state, -1); // Start when it isn't a name
    lua::pop(state);
    return align;
}

float renderStack(Renderer& renderer, const Node& node) { return renderStack(renderer, node, node.number("spacing")); }

float renderStack(Renderer& renderer, const Node& node, std::optional<double> spacing) {
    return renderStack(renderer, node, spacing, StackFlow{});
}

float renderStack(Renderer& renderer, const Node& node, std::optional<double> spacing, const StackFlow& flow) {
    const StackWidth width = stackWidth(renderer, node, spacing);
    // Culled children keep the sizes they had at the width they last rendered in: on a frame the stack's width
    // changed (a window resize), every child renders, and those whose size changed with it until they settle.
    // Pins are recorded whenever the stack may cull (`pins`), also on such a frame, for the next.
    Renderer::Culling culling{renderer, node, width.boxAvail};
    StackPass pass{renderer, node, spacing, flow, width, culling};
    pass.justify();
    renderer.forEachChild(node, Renderer::Memo::Reuse, [&](const ChildRef& ref) { pass.child(ref); });
    return pass.finish();
}

std::optional<ImVec2> stackSize(Renderer& renderer, const Node& node, float maxWidth) {
    return stackSize(renderer, node, maxWidth, node.number("spacing"));
}

std::optional<ImVec2> stackSize(Renderer& renderer, const Node& node, float maxWidth, std::optional<double> spacing) {
    const float align = alignFactor(stackAlign(node));
    if (align > 0.0f && layout::shrinkToFit()) return std::nullopt; // aligned in last frame's widest child
    lua::State* state = node.state();
    const float lineGap = ImGui::GetStyle().ItemSpacing.y;
    // The width aligned in `maxWidth` (in a box, renderStack aligns the children in its width), and the widest child.
    float width = 0.0f, widest = 0.0f, bottom = 0.0f, y = 0.0f;
    bool first = true, known = true, fills = false;
    renderer.forEachChild(node, [&](const ChildRef& ref) {
        if (!known || ref.kind() != Renderer::Types::Kind::Visual || !ref.shown()) return;
        const int idx = ref.index();
        const Node c{state, idx};
        if (!first && spacing) y += static_cast<float>(*spacing) * dpiScale() - lineGap;
        const std::optional<ImVec2> size = renderer.intrinsicSize(c, maxWidth);
        if (!size) {
            known = false;
            return;
        }
        float offset = 0.0f;
        if (align > 0.0f) {
            // Placed like renderStack places it: a fill by the box's width (less N), anything else by its own.
            const float w = ref.width();
            const bool fill = ref.fillsWidth();
            fills = fills || fill;
            const float placed = fill ? resolveSize(w != 0.0f ? w : -1.0f, maxWidth, 0.0f) : size->x;
            offset = std::max(0.0f, (maxWidth - placed) * align);
        }
        width = std::max(width, offset + size->x);
        widest = std::max(widest, size->x);
        bottom = std::max(bottom, y + size->y);
        // ImGui's next line starts on a whole pixel (ItemSize truncates the cursor), from a stack that starts on one.
        y = std::trunc(y + size->y + lineGap);
        first = false;
    });
    if (!known) return std::nullopt;
    // An aligned stack holding no fill is as wide as its widest child: what a parent placing it by its width (a Row, an
    // aligned stack) gives it, aligning the children in that (renderStack's bySize). A stack holding a fill fills
    // (Column::contentFillsWidth), and aligns them in the box.
    return ImVec2{fills ? width : widest, bottom};
}

namespace {

float renderStackOf(Renderer& renderer, const Node& node, std::optional<double> spacing) {
    return renderStack(renderer, node, spacing);
}

std::optional<ImVec2> stackSizeOf(Renderer& renderer, const Node& node, float maxWidth, std::optional<double> spacing) {
    return stackSize(renderer, node, maxWidth, spacing);
}

/// The stack layout in the Renderer, for Frame::renderStack and Frame::stackSize (RenderHost::renderStack, stackSize),
/// before main() runs: this module is linked wherever a Column, a ScrollView or a Card is.
const bool installed = (Renderer::setStackLayout({.render = &renderStackOf, .size = &stackSizeOf}), true);

} // namespace

} // namespace imlui
