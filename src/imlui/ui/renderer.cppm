// Renderer: walks the Lua element tree every frame and draws it with ImGui
// (through the Material widgets in imlui.widgets).
//
// Every element type ("Button", "Column", ...) is a typed Element registered with the TypeRegistry, which the
// Renderer reaches through the RenderHost::Types interface (the registry implements it). It is a RenderHost
// (imlui.types.render_host): the children walk, the elements' identities and the nesting count are there, so that the
// Frames of the type layer render children through it without importing this module. render() wraps each element
// (visible, enabled, layout group, the visual props, tooltip, ID scope) and lets the registry sync and render its
// instance.
export module imlui.ui.renderer;

import std;

import lua;
import imgui;
import imlui.input.text_edit_state;
import imlui.runtime.context_key;
import imlui.theme.dpi;
import imlui.widgets;
import imlui.skin;
import imlui.controls;
import imlui.image.image_cache;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.platform.stack;
import imlui.diag.cache_registry;
import imlui.ui.culling;
import imlui.runtime.draw_transform;
import imlui.runtime.layout_box;
import imlui.runtime.layout_cache;
import imlui.runtime.focus_keys;
import imlui.runtime.focus_request;
import imlui.runtime.frame_request;
import imlui.runtime.id_map;
import imlui.types.presence;
import imlui.types.transition;
import imlui.ui.window_drag;
import imlui.types.props;
import imlui.types.render_host;
import imlui.ui.context_menu;
import imlui.ui.drag_drop;
import imlui.ui.key_pane;
import imlui.runtime.tab_focus;
import imlui.runtime.touch_scroll;
import imlui.ui.pointer_props;
import imlui.ui.scroll_link;
import imlui.ui.shortcuts;
import imlui.ui.tracked_states;

export namespace imlui {

class Renderer final : public RenderHost {
public:
    /// The stack layout's functions (imlui.ui.stack_layout's stackLayout()). That module is built on the Renderer, so
    /// this one can't import it: whoever makes a Renderer (the Engine, the test harness) passes them in.
    struct StackLayout {
        float (*render)(Renderer&, const luaui::Node&, std::optional<double>) = nullptr;
        std::optional<ImVec2> (*size)(Renderer&, const luaui::Node&, float, std::optional<double>) = nullptr;
    };

    /// `types` must outlive the renderer. `stack`: imlui::stackLayout() (imlui.ui.stack_layout), what
    /// Frame::renderStack and Frame::stackSize run; without it they report an error and render the children plainly.
    Renderer(Types& types, const StackLayout& stack);
    /// Whether the stack layout was passed in (both functions).
    [[nodiscard]] bool hasStackLayout() const { return m_stack.render && m_stack.size; }

    /// The Renderer a Frame renders through (Frame::renderer()): it is the only RenderHost.
    [[nodiscard]] static Renderer& of(RenderHost& host) { return static_cast<Renderer&>(host); }

    /// Renders the element at stack index `idx`. Returns false if it was hidden (visible = false), of an unknown
    /// type ("unknown element type" is reported) or has no instance (its constructor threw). It renders in its own
    /// ImGui ID scope (pushElementId), and a visual element's size (its group's) is recorded in the layout cache
    /// (imlui.runtime.layout_cache) under elementImGuiId(): the key Frame::Child::id() gives it.
    bool render(lua::State* state, int idx);

    void renderChildren(const luaui::Node& node) override;
    /// render() of a child that forEachChild() gave.
    bool render(const ChildRef& child);

    bool renderUnseen(lua::State* state, int idx) override;
    /// render() of an element whose `visible` the caller has just read as true: not read again.
    bool renderShown(const luaui::Node& node, const Types::Identity& identity) override;
    /// Through the stack layout passed to the constructor.
    float renderStack(const luaui::Node& node, std::optional<double> spacing) override;
    [[nodiscard]] std::optional<ImVec2> stackSize(const luaui::Node& node, float maxWidth,
                                                  std::optional<double> spacing) override;

    /// Whether the children of `node` that are out of view are skipped (imlui.ui.culling): culling is on
    /// (ui.setCulling) and `node`'s `cull` prop isn't false. renderStack() and Grid cull.
    [[nodiscard]] bool cullsChildren(const luaui::Node& node) const;
    /// Culls a visible visual child, `key` its elementImGuiId(): when it isn't pinned (cull::pinned) and its size in
    /// the layout cache puts it out of view at `at` (its x moved right by `(alignIn - width) * align` for a stack's
    /// `align`), lays out an item of that size there (a Dummy), as its group would, and returns where and
    /// how big. Else (no cached size yet, pinned, in view) returns nullopt and changes nothing. The cached size is only
    /// read (kept from decaying), never re-recorded or compared, so a culled child asks for no settle frames. The size
    /// is its settled one (layout::settledSize). A child below the view (cull::belowView) without one yet (its first
    /// frames, a Row placing children it measured the frame before, a width that changed with a scrollbar) renders
    /// while takeConvergeRenders() allows, so its size settles, and past that goes by its last size and asks for
    /// another frame: nothing in view is placed after it, and the scroll range converges over a few cheap frames
    /// instead of every child of a long page rendering on each of them. `belowOnly`: only a child below the view is
    /// culled (Culling::cullsBelow()), and its size, from before the width changed, has to settle again.
    struct Skipped {
        ImVec2 at;   ///< where its size was laid out
        ImVec2 size; ///< the size from the layout cache
    };
    std::optional<Skipped> skipOutOfView(ImGuiID key, ImVec2 at, float alignIn = 0.0f, float align = 0.0f,
                                         bool belowOnly = false);

    /// How many children below the view without a settled size may still render on a frame (skipOutOfView, Grid's
    /// rows), so that their sizes settle and the scroll range becomes exact.
    static constexpr int convergeRenders = 256;
    /// Whether the subtree of `node` (its children, inline containers spliced in, recursively) holds a non-visual
    /// element (a Dialog, a Timer, a Window, ...) or one of an unknown type: a child that does must render at least
    /// once, so that it pins what it holds (and reports what it must), before it is laid out by an estimate. Reads the
    /// tables only: no sync, no render (a Repeater's delegates are built, as its render would).
    [[nodiscard]] bool holdsNonVisual(const luaui::Node& node);

    /// Notes that a child was laid out by a size that hasn't settled (below the view: an estimate, or a last size):
    /// the element (and the Grid row) that holds it records its own size as provisional (layout::recordSize), so it
    /// doesn't settle at a size made of estimates and stops being rendered before its content converged.
    void noteProvisional();
    /// How many noteProvisional() calls there were: compare a count taken before a render with one after.
    [[nodiscard]] std::uint64_t provisionals() const { return m_provisional; }

    /// Takes `n` of this frame's convergeRenders; false (nothing taken) when fewer are left.
    bool takeConvergeRenders(int n = 1);
    /// Consecutive frames requestConvergeFrame() asks for, at most: children whose sizes never settle (more than
    /// convergeRenders of them, changing on every frame) don't keep the app rendering. Past it, they settle on the
    /// frames rendered anyway.
    static constexpr int maxConvergeFrames = 120;
    /// Asks for another frame for the children below the view laid out by a size that hasn't settled yet (past
    /// this frame's convergeRenders), unless maxConvergeFrames frames in a row asked already.
    void requestConvergeFrame();

    /// A container's culling for one render of its children (renderStack, Grid). Whether it pins and culls, and a
    /// memo of its children by position from the last frame (their tables, ImGui IDs and whether they are visual),
    /// so a child out of view costs no type lookup or id: a long list walks its culled children cheaply. Visit the
    /// children in order with next(); the memo is kept per container (by an ImGui ID in its scope).
    class Culling {
    public:
        /// `width`: the width the container gives its children. Culled children keep the sizes they had at the
        /// width and the DPI scale (dpiScale(): a zoom, another monitor) they last rendered at, so on a frame either
        /// differs from the last one's (a resize, a zoom) nothing is culled.
        Culling(Renderer& renderer, const luaui::Node& node, float width);
        ~Culling();
        Culling(const Culling&) = delete;
        Culling& operator=(const Culling&) = delete;
        Culling(Culling&&) = delete;
        Culling& operator=(Culling&&) = delete;

        /// The container may cull: pins are recorded (also on a frame it doesn't cull, for the next).
        [[nodiscard]] bool pins() const { return m_pins; }
        /// It culls on this frame.
        [[nodiscard]] bool culls() const { return m_culls; }
        /// It culls the children below the view on this frame: whenever it culls, and also on its first frame and on
        /// a frame its width changed (a resize, a scrollbar that appeared), where only they may be culled: by their
        /// last sizes (at the old width) or, never measured, by an estimate, which place nothing in view.
        [[nodiscard]] bool cullsBelow() const { return m_cullsBelow; }
        /// Moves to the next child; returns whether it is visual (isVisual()), from the memo when it is the element
        /// at this position last frame: the same table, with the same instance. The table's address alone isn't
        /// enough: Lua reuses a collected table's address (the DSL collects after drops), and a new element there
        /// would take the dead one's kind and key (a Dialog culled at the size of the Box it replaced). The
        /// instance's id (elementId()) is never reused; it is read without creating one (0 when there is none yet).
        bool next(const ChildRef& child);
        /// The current child's elementImGuiId(): from the memo when it may be culled (`fresh` false), else looked
        /// up (and remembered).
        ImGuiID key(const ChildRef& child, bool fresh);
        /// Whether the current child's subtree holds a non-visual element (Renderer::holdsNonVisual), remembered
        /// with its memo entry while luaui::changes() stands still: a handler that ran since may have changed the
        /// subtree (a Dialog added to a column), so it is walked again. Asked only of children never measured yet.
        bool holdsNonVisual(const luaui::Node& child);

        /// A child as the memo remembers it.
        struct Child {
            const void* table = nullptr;
            std::uint64_t id = 0; ///< its instance's elementId(), 0: none when it was met
            ImGuiID key = 0;
            bool visual = false;
            std::int8_t nonVisual = -1; ///< holdsNonVisual(): -1 not walked yet, else 0 / 1
            std::uint64_t walkedAt = 0; ///< the luaui::changes() `nonVisual` was walked at
        };

    private:
        Renderer& m_renderer;
        lua::State* m_state;
        std::vector<Child>* m_children = nullptr; ///< the memo (null: not pinning, or a second render this frame)
        std::size_t m_index = 0;                  ///< children visited
        bool m_hit = false;                       ///< the current child matches its memo entry
        bool m_pins = false;
        bool m_culls = false;
        bool m_cullsBelow = false;
    };

    void attachMenu(const luaui::Node& node, bool clicked, const lua::Key& prop) override;

    /// At the start of a frame (the owner, once a frame, after ImGui's NewFrame and before the onFrame callbacks and
    /// the tree): the key presses the Shortcut elements of the frame before take (imlui.ui.shortcuts), with the focus
    /// it ended with.
    void beginFrame();
    /// After the tree and the overlays rendered (the owner, once a frame): what a drag and drop has left to do, the
    /// `dropHovered` falls of elements in two places, its preview over everything and the end of a drop
    /// (imlui.ui.drag_drop); where a Tab goes (imlui.runtime.tab_focus); the frame's Shortcut elements, for the next
    /// frame's presses (imlui.ui.shortcuts); and last the `hovered` and `focused` changes seen in the frame (and the
    /// `pressed` falls of elements in two places), written and their handlers called (TrackedStates::deliver).
    void finishFrame(lua::State* state);

    /// The elements rendering now (their elementId()), outermost first: the one rendering last.
    [[nodiscard]] std::span<const std::uint64_t> elementPath() const { return m_path; }

private:
    /// The Menu element in `node`'s field `prop` as the popup `popupId`, anchored to [a, b]: opened when `open`,
    /// rendered while open (its own `visible = false` closes it, `enabled = false` disables its items).
    void popupMenu(const luaui::Node& node, const lua::Key& prop, const char* popupId, ImVec2 a, ImVec2 b, bool open);
    /// The common `contextMenu` of the element whose group just ended: opened at the pointer by a right click or a long
    /// press on it, or under the focused item inside it by the Menu key or Shift+F10, unless an element inside took
    /// the request; rendered while open.
    void contextMenu(const luaui::Node& node);
    /// render() from the element's ID scope on, for a known type; `key` its elementId().
    bool renderElement(const luaui::Node& node, Types::Kind kind, std::uint64_t key);
    /// ImGui met the focused item in the render of the element last on the path: the focus path, unless an element
    /// inside it gave it already on this frame.
    void noteFocusInside();
    /// Keeps `focused` (and calls `onFocusedChanged(self, focused)`, at the end of the frame) for the element that just
    /// rendered; `now` whether the keyboard focus is on its control or inside it.
    void trackFocus(const luaui::Node& node, std::uint64_t key, bool now);

    /// Culling's memo of a container's children, by an ImGui ID in the container's scope.
    struct CullMemo {
        float width = -1.0f;
        float scale = 0.0f; ///< dpiScale() on that frame
        int frame = -1;
        std::vector<Culling::Child> children;
    };
    struct CullMemos {
        std::uint64_t context = 0; ///< the key of the ImGui context the memos are of (contextKey())
        int swept = 0;
        IdMap<std::unique_ptr<CullMemo>> byId; ///< (a Culling points into its memo: they stay put)
    };

    /// Reports, once, that the stack layout wasn't passed in.
    static void reportNoStackLayout();

    StackLayout m_stack;
    CullMemos m_cullMemos;
    PointerProps m_pointer;   ///< `hovered`, `pressed`, a common `onClicked` (imlui.ui.pointer_props)
    DragDrop m_dragDrop;      ///< `dragValue`, `onDropped` and theirs (imlui.ui.drag_drop)
    TrackedStates m_focused;  ///< `focused` (trackFocus())
    int m_convergeFrame = -1; ///< the frame m_convergeLeft is for
    int m_convergeLeft = 0;   ///< takeConvergeRenders() left on it
    /// The memos above in the cache registry (imlui.diag.cache_registry), for as long as this renderer lives.
    std::vector<diag::CacheRegistration> m_registrations;
    std::uint64_t m_provisional = 0; ///< noteProvisional() calls
    int m_convergeAsked = -1;        ///< the last frame requestConvergeFrame() ran on
    int m_convergeStreak = 0;        ///< consecutive frames it ran on, up to that one
    std::vector<std::uint64_t> m_path; ///< elementPath()
    /// The elements the focused control rendered inside on frame m_focusFrame (of context m_focusContext), outermost
    /// first: the path of the innermost element in whose render ImGui met the focused item (its NavIdIsAlive).
    std::vector<std::uint64_t> m_focusPath;
    int m_focusFrame = -1;
    std::uint64_t m_focusContext = 0;
    bool m_noSkinsReported = false;  ///< render() said the program has no skin (SKINS none)
};

} // namespace imlui

module :private;

namespace imlui {

using luaui::Node;

namespace {

/// Restores the widgets' own stacks (widgets::pushSurface, widgets::beginCard, widgets::beginInert) to their depth
/// before an element rendered, when an error unwinds its render: luaui::renderProtected recovers the ImGui stacks, but
/// not these, and a stale surface would color what renders after it (widgets::surfaceColor) for the rest of the frame.
class WidgetStacksGuard {
public:
    WidgetStacksGuard() = default;
    ~WidgetStacksGuard() {
        if (std::uncaught_exceptions() == m_exceptions) return;
        widgets::restoreSurfaceDepth(m_surfaces);
        widgets::restoreCardDepth(m_cards);
        widgets::restoreInertDepth(m_inert);
    }
    WidgetStacksGuard(const WidgetStacksGuard&) = delete;
    WidgetStacksGuard& operator=(const WidgetStacksGuard&) = delete;
    WidgetStacksGuard(WidgetStacksGuard&&) = delete;
    WidgetStacksGuard& operator=(WidgetStacksGuard&&) = delete;

private:
    std::size_t m_surfaces = widgets::surfaceDepth();
    std::size_t m_cards = widgets::cardDepth();
    std::size_t m_inert = widgets::inertDepth();
    int m_exceptions = std::uncaught_exceptions();
};

/// Gives the focus a script asked for to the element that renders (imlui.runtime.focus_request), also when an error
/// unwinds its render.
class FocusGuard {
public:
    FocusGuard() = default;
    ~FocusGuard() { end(); }
    FocusGuard(const FocusGuard&) = delete;
    FocusGuard& operator=(const FocusGuard&) = delete;
    FocusGuard(FocusGuard&&) = delete;
    FocusGuard& operator=(FocusGuard&&) = delete;

    void begin() { m_on = m_on || focus::begin(); }
    void end() {
        if (std::exchange(m_on, false)) focus::end();
    }

private:
    bool m_on = false;
};

/// The draw transform of an element's visual props, its rect `min`..`max` (the scale keeps its center in place).
draw::DrawTransform drawTransform(const VisualProps& look, ImVec2 min, ImVec2 max) {
    return {look.opacity,
            {dp(look.offsetX), dp(look.offsetY)},
            {look.scaleX, look.scaleY},
            {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f}};
}

/// Marks where a disabled element's drawing begins, for its emoji (fadeColorGlyphs()). Out of line, as the mark's
/// temporaries would take room in every level of the render's recursion.
[[gnu::noinline]] void markDisabled(draw::DrawMark& drawn, ImGuiID id) { drawn = draw::mark(id, false, nullptr); }

/// Applies an element's visual props to what it drew when an error unwinds its render: luaui::renderProtected skips
/// the rest of the pass, and what was drawn so far shows (an element at opacity 0 would appear). Its vertices only
/// (draw::transform's unwinding case), placed by its size on the last frame.
class UnwindTransform {
public:
    UnwindTransform(const draw::DrawMark& mark, const VisualProps& look, ImVec2 start, ImGuiID id)
        : m_mark{mark}, m_look{look}, m_start{start}, m_id{id} {}
    ~UnwindTransform() {
        if (!m_mark.window || std::uncaught_exceptions() == m_exceptions) return;
        const ImVec2 size = layout::lastSize(m_id).value_or(ImVec2{});
        draw::transform(m_mark, drawTransform(m_look, m_start, {m_start.x + size.x, m_start.y + size.y}), true);
    }
    UnwindTransform(const UnwindTransform&) = delete;
    UnwindTransform& operator=(const UnwindTransform&) = delete;
    UnwindTransform(UnwindTransform&&) = delete;
    UnwindTransform& operator=(UnwindTransform&&) = delete;

private:
    const draw::DrawMark& m_mark;
    const VisualProps& m_look;
    ImVec2 m_start;
    ImGuiID m_id;
    int m_exceptions = m_mark.window ? std::uncaught_exceptions() : 0; // asked only when marked: unset props skip it
};

/// An element on the Renderer's element path while it renders, also when an error unwinds its render.
class PathEntry {
public:
    PathEntry(std::vector<std::uint64_t>& path, std::uint64_t key) : m_path{path} { m_path.push_back(key); }
    ~PathEntry() { m_path.pop_back(); }
    PathEntry(const PathEntry&) = delete;
    PathEntry& operator=(const PathEntry&) = delete;
    PathEntry(PathEntry&&) = delete;
    PathEntry& operator=(PathEntry&&) = delete;

private:
    std::vector<std::uint64_t>& m_path;
};

/// The element's `tooltipAppearance` ("normal" when unset); another value is reported (once) and draws "normal".
TooltipAppearance tooltipAppearance(const Node& n) {
    if (!n.has(luaui::keys::tooltipAppearance)) return TooltipAppearance::Normal;
    const std::string s = n.string("tooltipAppearance");
    if (s == "inverted") return TooltipAppearance::Inverted;
    if (s != "normal")
        luaui::reportError(std::format(
            "{}.tooltipAppearance: \"{}\" is not \"normal\" or \"inverted\"; \"normal\" is used", n.type(), s));
    return TooltipAppearance::Normal;
}

/// Whether ImGui's focused item (NavId) takes the keys: its focus ring shows (Tab, the arrows, focus() put it there;
/// Space and Enter act on it only then), or it is a text field being typed in (a click on it hides the ring). ImGui
/// also keeps a focused item where none shows (the first item of a window that appeared, a button clicked): no key
/// goes there until a Tab shows the ring.
bool keyboardFocus() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.NavId == 0) return false;
    if (g.NavCursorVisible) return true;
    return g.ActiveId == g.NavId && text_edit::editing(g.ActiveId);
}

/// The tooltip of the element whose group is the last item, hovered. Out of renderElement, whose frame is on the native
/// stack once per nesting level (RendererDepth), so its locals don't add to every level.
/// ImGui's tooltip delay follows the last item's ID, and a group's changes: EndGroup gives it the active item inside
/// (pressed), the one active the frame before (just released), else one made from the group's position. Each change
/// restarts the delay, so the tooltip blinked out for a frame when its button was pressed and when the button disabled
/// itself (a Refresh button, disabled while it works). The element's own ID instead (inside its ID scope), and an item of its own being
/// active (pressed) doesn't count as another item blocking the hover.
[[gnu::noinline]] void hoveredTooltip(const Node& n) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiID group = std::exchange(g.LastItemData.ID, ImGui::GetID("##tooltip"));
    const bool overlap = g.ActiveIdAllowOverlap;
    if (g.ActiveId != 0 && g.ActiveId == group) g.ActiveIdAllowOverlap = true;
    skin().tooltip(n.string("tooltip"), tooltipAppearance(n));
    g.ActiveIdAllowOverlap = overlap;
    g.LastItemData.ID = group;
}

} // namespace

void Renderer::reportNoStackLayout() {
    luaui::reportError("the Renderer was made without the stack layout (pass imlui::stackLayout() from "
                       "imlui.ui.stack_layout to its constructor): stacks render their children unplaced");
}

float Renderer::renderStack(const Node& node, std::optional<double> spacing) {
    if (!m_stack.render) [[unlikely]] {
        reportNoStackLayout();
        renderChildren(node);
        return ImGui::GetCursorScreenPos().x;
    }
    return m_stack.render(*this, node, spacing);
}

std::optional<ImVec2> Renderer::stackSize(const Node& node, float maxWidth, std::optional<double> spacing) {
    if (!m_stack.size) [[unlikely]] {
        reportNoStackLayout();
        return std::nullopt;
    }
    return m_stack.size(*this, node, maxWidth, spacing);
}

Renderer::Renderer(Types& types, const StackLayout& stack) : RenderHost{types}, m_stack{stack} {
    // The memos of culled lists and tracked states: dropped once their elements stop rendering for a while. Their
    // bytes are the maps' slots (a memo's own allocation not included). (The children memos are RenderHost's.)
    const auto add = [&](const char* name, diag::Bound bound, auto size) {
        m_registrations.emplace_back(name, bound, [size](const diag::CacheContext&) { return size(); });
    };
    add("renderer.cullMemos", diag::Bound::age(layout::keepFrames),
        [this] { return diag::CacheSize{.entries = m_cullMemos.byId.size(), .bytes = m_cullMemos.byId.bytes()}; });
    add("renderer.tracked", diag::Bound::age(layout::keepFrames), [this] {
        const TrackedStates::Size size = m_pointer.trackedSize() + m_dragDrop.trackedSize() + m_focused.size();
        return diag::CacheSize{.entries = size.entries, .bytes = size.bytes};
    });
}

void Renderer::beginFrame() {
    const bool focused = m_focusFrame == ImGui::GetFrameCount() - 1 && m_focusContext == contextKey();
    shortcuts::beginFrame(focused ? std::span<const std::uint64_t>{m_focusPath} : std::span<const std::uint64_t>{});
}

void Renderer::finishFrame(lua::State* state) {
    // An element in two places that no copy kept drop-hovered: its fall, before a drop's end (`dragging` false).
    m_dragDrop.deliver(state);
    if (m_dragDrop.active()) m_dragDrop.finishFrame(*this, state);
    tab_focus::finishFrame();
    shortcuts::finishFrame();
    // `hovered` and `focused` seen in the frame, and their handlers: the input of this frame went to what it showed.
    // (With the `pressed` falls of elements in two places.)
    m_pointer.deliver(state);
    m_focused.deliver(state);
}

bool Renderer::render(lua::State* state, int idx) {
    lua::checkstack(state, 32);
    if (depth() == 0 && !hasAnySkin()) {
        // SKINS none: no skin to draw the tree's controls with. Reported once per renderer, the tree not drawn.
        if (!m_noSkinsReported) luaui::reportError(noSkinsError("a frame"));
        m_noSkinsReported = true;
        return false;
    }
    if (depth() == 0) {
        tab_focus::beginFrame();
        presence::noteTreeFrame(state); // the root: its tree's first frame is where enterOnStart counts
        if (m_pointer.heldKey() != 0) m_pointer.releaseUnseenPress(state);
        if (m_dragDrop.active()) m_dragDrop.beginFrame(state);
    }
    const Node n{state, idx};
    const Types::Kind kind = m_types.kind(n);
    if (kind == Types::Kind::Unknown) {
        luaui::reportError("unknown element type '" + n.type() + "'");
        return false;
    }
    if (!shown(n)) return false;
    return renderElement(n, kind, elementId(n));
}

bool Renderer::renderShown(const Node& node, const Types::Identity& identity) {
    lua::checkstack(node.state(), 32);
    if (identity.kind == Types::Kind::Unknown) {
        luaui::reportError("unknown element type '" + node.type() + "'");
        return false;
    }
    return renderElement(node, identity.kind, identity.id);
}

bool Renderer::renderElement(const Node& n, Types::Kind kind, std::uint64_t key) {
    // Every visual element is exactly one layout item (a group), so composite elements (label + field, ...) behave
    // inside Rows.
    const bool visual = kind == Types::Kind::Visual;
    // A visual element that can't render (past maxDepth, or no instance) still records a size, zero, under the ID its
    // parent knows it by (Frame::Child::id(): imguiId(0) without an instance). Layouts that place children by their
    // expected sizes (Row, a stack's `align`, the TopAppBar's actions, the NavigationRail) would otherwise wait for
    // its first size forever: a Row with a fill would render unseen on every frame and ask for the next.
    const auto recordNothing = [&](std::uint64_t key) {
        if (visual) layout::recordSize(imguiId(key), {0.0f, 0.0f});
    };
    const Nesting level{*this};
    if (!level || key == 0) { // key 0: no instance, its constructor threw (reported)
        recordNothing(key);
        return false;
    }
    const ImGuiID id = imguiId(key);
    const WidgetStacksGuard stacks;
    const PathEntry inPath{m_path, key};
    if (shortcuts::watchedCount != 0) shortcuts::noteRendered(key);
    // Whether ImGui meets the focused item in its render: the Shortcuts nearer the focus win (imlui.ui.shortcuts).
    const bool focusMet = ImGui::GetCurrentContext()->NavIdIsAlive;
    const scroll_link::Level linkLevel; // a TopAppBar's link to the view below it closes with its parent
    ImGui::PushOverrideID(id);          // what imguiId(key) is, without hashing it again
    const bool disabled = n.has(luaui::keys::enabled) && !n.boolean(luaui::keys::enabled, true);
    if (disabled) ImGui::BeginDisabled();
    const std::uint64_t provisional = m_provisional;
    ImVec2 start{};
    // The common visual props (`opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`): applied to what the
    // element drew, after its group, never to its layout. The render's sync comes first: it tells, by the table's
    // stamp, which of their fields the table holds. None of them (and no `enter` or `exit`) cost no lookup and no draw
    // list work, and no Lua runs before the render, so the render needs no second check of its sync.
    VisualProps look{};
    draw::DrawMark drawn{};
    bool synced = false;
    VisualKeys keys = allVisualKeys;
    ImGuiID focusedPress = 0; // its press item, focused by the keyboard (trackPress)
    if (visual) {
        keys = m_types.prepareRender(n);
        look = visualProps(n, keys);
        synced = (keys & lookKeys) == 0; // the pointer fields are read after the render
        start = ImGui::GetCursorScreenPos();
        if (look.fades() || look.moves()) {
            // Moved, ImGui's clip rect is widened to where the drawing will show, by the element's rect on the last
            // frame (none on its first).
            const std::optional<ImVec2> last = look.moves() ? layout::lastSize(id) : std::nullopt;
            const draw::DrawTransform expected =
                last ? drawTransform(look, start, {start.x + last->x, start.y + last->y}) : draw::DrawTransform{};
            drawn = draw::mark(id, look.moves(), last ? &expected : nullptr);
        } else if (disabled) {
            markDisabled(drawn, id); // for its emoji (below)
        }
        ImGui::BeginGroup();
    } else {
        cull::noteNonVisual(); // it has no rect in the flow: its ancestors must not be culled
    }
    // An element that plays its `exit` takes no input, and keeps its look (not the disabled colors).
    const bool inert = look.exiting;
    if (inert) widgets::beginInert();
    // An element with an `enter`: its children know whether it enters now (they don't play their own then).
    std::optional<presence::EnterScope> enterScope;
    if (look.enterScope) enterScope.emplace(look.entering);
    const UnwindTransform unwind{drawn, look, start, id};
    // A common onClicked makes the element itself the control: it takes the focus, not a button inside it.
    FocusGuard focused;
    if (focus::aiming) focus::inner();
    if (focus::pending == key &&
        !(visual && (keys & pointerKeys) != 0 && n.has(luaui::keys::onClicked) && !m_types.declaresOnClicked(n)))
        focused.begin();
    {
        std::optional<key_pane::Scope> pane;
        if (visual && (keys & pointerKeys) != 0 && n.has(luaui::keys::onKey)) pane.emplace();
        m_types.renderElement(*this, n, synced);
    }
    if (!focusMet && ImGui::GetCurrentContext()->NavIdIsAlive) noteFocusInside();
    focused.end();
    if (visual) {
        // An element that submitted no item (a Table without columns, a RadioGroup without a model, a Column with no
        // visual child) leaves the cursor where its group began, and ImGui would measure the group by the last item's
        // rect: a sibling's before it. An empty item there makes it zero, as its intrinsic size says.
        const ImVec2 end = ImGui::GetCursorScreenPos();
        if (end.x == start.x && end.y == start.y) ImGui::Dummy({0.0f, 0.0f});
        ImGui::EndGroup();
        // With the element and its corner: where ui.query finds it. Not where nobody sees it: rendered unseen (an empty
        // clip rect, renderUnseen()), or in a window on the frame ImGui hides it to measure it (a popup's first), it
        // is placed for real on the next frame. A test that clicked it there (a Dialog's action, in the frame the
        // dialog opens) missed.
        const ImGuiWindow* in = ImGui::GetCurrentWindow();
        const bool seen = !in->Hidden && in->ClipRect.Min.x < in->ClipRect.Max.x && in->ClipRect.Min.y < in->ClipRect.Max.y;
        layout::recordElement(id, key, ImGui::GetItemRectMin(), ImGui::GetItemRectSize(), m_provisional != provisional,
                              seen);
        // Scaled about the center of the element's rect, which stays where the layout put it (hit-testing too).
        if (drawn.window) {
            // Disabled, its emoji look disabled in every design, at most as opaque as ImGui's disabled alpha: they are
            // drawn in their own colors, with only the alpha of the text's (an opaque gray in Fluent).
            if (disabled) draw::fadeColorGlyphs(drawn, ImGui::GetStyle().DisabledAlpha);
            draw::transform(drawn, drawTransform(look, ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
            drawn = {}; // done: an error from here on leaves it (UnwindTransform)
        }
        // Pointer tracking. Which element a press goes to: a C++ test, on the frame the button goes down. Then, for
        // the elements that ask (hovered, pressed, a common onClicked, drag and drop; a table that holds none of their
        // fields, as its stamp tells, costs no lookup), the state they asked for.
        if (ImGui::GetIO().MouseClicked[0]) m_pointer.notePress(key);
        bool pressed = false;
        if ((keys & (pointerKeys | dragKeys)) != 0) {
            if (n.has(luaui::keys::hovered) || n.has(luaui::keys::onHoveredChanged)) m_pointer.trackHover(n, key);
            pressed = n.has(luaui::keys::pressed) || n.has(luaui::keys::onPressedChanged);
            const bool clicks = n.has(luaui::keys::onClicked) && !m_types.declaresOnClicked(n);
            if (clicks && focus::pending == key) focused.begin();
            const bool drags = (keys & dragKeys) != 0 && n.has(luaui::keys::dragValue);
            if (pressed || clicks || drags) focusedPress = m_pointer.trackPress(n, key, pressed, clicks);
            focused.end();
            if ((keys & dragKeys) != 0) m_dragDrop.track(n, key, drags && m_pointer.holds(key));
            // A drag area of a window without a title bar (imlui.ui.window_drag): its rect, where nothing inside takes
            // the pointer, moves the window. Not while it exits.
            if (widgets::inertDepth() == 0 && n.has(luaui::keys::windowDrag) &&
                n.boolean(luaui::keys::windowDrag, false))
                window_drag::note(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        }
        // Held, but it no longer asks for `pressed` (the script stopped binding it): forgotten, nothing written.
        // Kept, releaseUnseenPress() would write pressed = false (and call onPressedChanged) once it stops rendering.
        if (!pressed && m_pointer.heldKey() == key) m_pointer.dropHeld(n.state());
        // Not inside an exiting element, like its tooltip; a table without one (its stamp says) costs no lookup.
        if ((keys & menuKeys) != 0 && widgets::inertDepth() == 0) contextMenu(n);
    }
    // `focused`: ImGui met the focused item in this element's render (its press item included), not before it, and the
    // keys go there (keyboardFocus()). A table that holds neither field (its stamp says) costs no lookup.
    if ((keys & focusKeys) != 0 && (n.has(luaui::keys::focused) || n.has(luaui::keys::onFocusedChanged)))
        trackFocus(n, key, !focusMet && ImGui::GetCurrentContext()->NavIdIsAlive && keyboardFocus());
    // The text (a binding, often a formatted string) is read only while the element is hovered: the tooltip's own
    // delay, and the frames it asks for meanwhile, start there.
    // None inside an exiting element (an inert scope, its own or an ancestor's): what shows it is going. A clickable
    // element focused by the keyboard shows it too: its press item has the focus, so it is the last item meanwhile.
    if (widgets::inertDepth() == 0 && n.has(luaui::keys::tooltip)) {
        if (focusedPress != 0) {
            auto& last = ImGui::GetCurrentContext()->LastItemData;
            const ImGuiID group = std::exchange(last.ID, focusedPress);
            skin().tooltip(n.string("tooltip"), tooltipAppearance(n));
            last.ID = group;
        } else if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            hoveredTooltip(n);
        }
    }
    if (inert) widgets::endInert();
    if (disabled) ImGui::EndDisabled();
    ImGui::PopID();
    return true;
}

void Renderer::renderChildren(const Node& node) {
    forEachChild(node, Memo::Reuse, [&](const ChildRef& c) { render(c); });
}

bool Renderer::render(const ChildRef& child) {
    lua::checkstack(child.state(), 32);
    const Types::Kind kind = child.kind();
    const Node n = child.node();
    if (kind == Types::Kind::Unknown) {
        luaui::reportError("unknown element type '" + n.type() + "'");
        return false;
    }
    if (!child.shown()) return false;
    return renderElement(n, kind, child.identity().id);
}

bool Renderer::renderUnseen(lua::State* state, int idx) {
    // An empty clip rect: ImGui still lays the items out (and child windows inherit the clip), nothing is drawn or
    // hovered. Unlike the style alpha, it also hides what widgets draw in their own colors.
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(at, at, true);
    const bool rendered = render(state, idx);
    ImGui::PopClipRect();
    if (rendered) {
        requestFrame(); // to show it, placed by the size it just took
        layout::noteStale();
    }
    return rendered;
}

void Renderer::noteProvisional() { ++m_provisional; }

void Renderer::noteFocusInside() {
    const int frame = ImGui::GetFrameCount();
    if (m_focusFrame == frame && m_focusContext == contextKey()) return;
    m_focusFrame = frame;
    m_focusContext = contextKey();
    m_focusPath.assign(m_path.begin(), m_path.end());
}

void Renderer::trackFocus(const Node& n, std::uint64_t key, bool now) {
    // Written, and the handler called, at the end of the frame (finishFrame()): the focus leaves a field on the frame a
    // click goes to another element, and a handler that moved the layout now would move that element from under the
    // pointer before it rendered.
    m_focused.writeLater(n, luaui::keys::focused, "focused", "onFocusedChanged", key, now);
}

bool Renderer::takeConvergeRenders(int n) {
    const int frame = ImGui::GetFrameCount();
    if (m_convergeFrame != frame) {
        m_convergeFrame = frame;
        m_convergeLeft = convergeRenders;
    }
    if (m_convergeLeft < n) return false;
    m_convergeLeft -= n;
    return true;
}

void Renderer::requestConvergeFrame() {
    const int frame = ImGui::GetFrameCount();
    if (m_convergeAsked == frame) return;
    m_convergeStreak = m_convergeAsked == frame - 1 ? m_convergeStreak + 1 : 1;
    m_convergeAsked = frame;
    if (m_convergeStreak <= maxConvergeFrames) requestFrame();
}

bool Renderer::cullsChildren(const Node& node) const {
    return cull::enabled() && node.boolean(luaui::keys::cull, true);
}

Renderer::Culling::Culling(Renderer& renderer, const Node& node, float width)
    : m_renderer{renderer}, m_state{node.state()}, m_pins{renderer.cullsChildren(node)} {
    if (!m_pins) return;
    CullMemos& memos = renderer.m_cullMemos;
    const int frame = ImGui::GetFrameCount();
    if (memos.context != contextKey()) {
        memos.byId.clear();
        memos.context = contextKey();
        memos.swept = frame;
    }
    // Containers that stopped rendering leave their memo: dropped once it is old, checked every keepFrames (and at
    // once when the frame count went back: a context whose frames count from 0 again).
    if (frame - memos.swept >= layout::keepFrames || frame < memos.swept) {
        memos.swept = frame;
        memos.byId.eraseIf(
            [&](std::uint64_t, const std::unique_ptr<CullMemo>& m) { return frame - m->frame >= layout::keepFrames; });
    }
    std::unique_ptr<CullMemo>& slot = memos.byId[ImGui::GetID("##imlui.cull")];
    if (!slot) slot = std::make_unique<CullMemo>();
    CullMemo& memo = *slot;
    if (memo.frame == frame) return; // rendered twice in a frame (one element in two places): no memo, no culling
    m_cullsBelow = true;
    // The cached sizes are in pixels: a zoom or another monitor's scale changes them, as a resize does.
    const float scale = dpiScale();
    m_culls = memo.frame >= 0 && std::fabs(memo.width - width) <= 0.5f && memo.scale == scale;
    memo.frame = frame;
    memo.width = width;
    memo.scale = scale;
    m_children = &memo.children;
}

Renderer::Culling::~Culling() {
    if (m_children && m_children->size() > m_index) m_children->resize(m_index);
}

bool Renderer::Culling::next(const ChildRef& child) {
    if (!m_children) {
        m_hit = false;
        return child.kind() == Types::Kind::Visual;
    }
    const void* table = lua::topointer(m_state, child.index());
    // `__native` as the walk read it (ChildRef::instanceKey, else one raw read): no instance is created for a culled
    // child.
    const std::uint64_t id = child.instanceKey();
    const std::size_t i = m_index++;
    if (i < m_children->size() && (*m_children)[i].table == table && (*m_children)[i].id == id) {
        m_hit = true;
        return (*m_children)[i].visual;
    }
    m_hit = false;
    const bool visual = child.kind() == Types::Kind::Visual;
    if (i >= m_children->size()) m_children->resize(i + 1);
    (*m_children)[i] = {.table = table, .id = id, .visual = visual};
    return visual;
}

ImGuiID Renderer::Culling::key(const ChildRef& child, bool fresh) {
    Child* c = m_children && m_index > 0 ? &(*m_children)[m_index - 1] : nullptr;
    if (c && m_hit && !fresh && c->key != 0) return c->key;
    const std::uint64_t id = child.identity().id; // may create the instance: remembered, so the next frame hits
    const ImGuiID key = imguiId(id);
    if (c) {
        c->key = key;
        c->id = id;
    }
    return key;
}

bool Renderer::Culling::holdsNonVisual(const Node& child) {
    Child* c = m_children && m_index > 0 ? &(*m_children)[m_index - 1] : nullptr;
    const std::uint64_t changes = luaui::changes();
    if (c && c->nonVisual >= 0 && c->walkedAt == changes) return c->nonVisual != 0;
    const bool holds = m_renderer.holdsNonVisual(child);
    // Kept only when nothing the walk ran counted as a change (like ChildRef's facts).
    if (c && luaui::changes() == changes) {
        c->nonVisual = holds ? 1 : 0;
        c->walkedAt = changes;
    }
    return holds;
}

bool Renderer::holdsNonVisual(const Node& node) {
    const Nesting level{*this};
    if (!level) return true; // too deep (a cycle): rendered, which reports it
    bool holds = false;
    forEachChild(node, Memo::Reuse, [&](const ChildRef& c) {
        if (holds) return;
        holds = c.kind() != Types::Kind::Visual || holdsNonVisual(c.node());
    });
    return holds;
}

std::optional<Renderer::Skipped> Renderer::skipOutOfView(ImGuiID key, ImVec2 at, float alignIn, float align,
                                                         bool belowOnly) {
    if (cull::pinned(key)) return std::nullopt;
    if (belowOnly) {
        if (!cull::belowView(at.y)) return std::nullopt;
        // The container's width changed: a size settled at the old one would be kept for as long as the child is out
        // of view (a page made narrower kept the width, and so a horizontal scrollbar). It settles again below, over
        // the next frames.
        layout::unsettle(key);
    }
    std::optional<ImVec2> size = layout::settledSize(key); // also keeps the entry from being dropped
    // Not settled yet (its first frames, a Row placing children it measured on the frame before): below the view, its
    // last size will do. Nothing in view is placed after it, so a size still converging only moves what is out of
    // view (and the scroll range) until it renders, in view, at its real size. Above the view it would move what is
    // in view: rendered until settled.
    if (!size) {
        if (!cull::belowView(at.y)) return std::nullopt;
        size = layout::lastSize(key);
        if (!size || takeConvergeRenders()) return std::nullopt; // rendered (unseen, below the view): it settles
        noteProvisional();                                       // laid out by a size that may still change
        requestConvergeFrame();                                  // the rest settle on the next frames
    }
    if (align > 0.0f) at.x += std::max(0.0f, (alignIn - size->x) * align);
    if (!cull::outOfView(at, {at.x + size->x, at.y + size->y})) return std::nullopt;
    // What its group would take: EndGroup and Dummy both lay out an item of this size from here (ItemSize) and add it,
    // so the last item is where the child would have been, as code after it may read.
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(*size);
    return Skipped{at, *size};
}

void Renderer::attachMenu(const Node& node, bool clicked, const lua::Key& prop) {
    popupMenu(node, prop, "##menu", ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), clicked);
}

void Renderer::contextMenu(const Node& node) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiIO& io = g.IO;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); // the element's group
    constexpr const char* popupId = "##contextMenu";
    const ImGuiID popup = ImGui::GetID(popupId);
    // Where it opens, kept in the window's storage while it's open (by the popup's ID and the next one).
    ImGuiStorage* storage = ImGui::GetStateStorage();
    std::optional<ImVec2> openAt;
    const int frame = ImGui::GetFrameCount();
    if (!context_menu::claimed(frame) && !widgets::itemDisabled()) {
        const bool over = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen;
        if (over && !touch && io.MouseReleased[ImGuiMouseButton_Right]) {
            openAt = io.MousePos;
        } else if (over && touch && io.MouseDown[0] && touch::owner() == 0 &&
                   io.MouseDownDurationPrev[0] < context_menu::longPressSeconds &&
                   io.MouseDownDuration[0] >= context_menu::longPressSeconds &&
                   io.MouseDragMaxDistanceSqr[0] <= dp(touch::slopDp) * dp(touch::slopDp)) {
            // A finger has no right button. What it pressed inside lets go: lifting it doesn't click too.
            openAt = io.MousePos;
            ImGui::ClearActiveID();
        } else if (g.NavId != 0 && g.NavCursorVisible && g.NavWindow == ImGui::GetCurrentWindow()) {
            // The focused item, if it is inside: its rect, as the window's navigation keeps it.
            // (relative to the window's content start, as ImGui's WindowRectRelToAbs() reads it)
            const ImRect rel = g.NavWindow->NavRectRel[g.NavLayer];
            const ImVec2 off = g.NavWindow->DC.CursorStartPos;
            const ImVec2 min{rel.Min.x + off.x, rel.Min.y + off.y}, max{rel.Max.x + off.x, rel.Max.y + off.y};
            const ImVec2 c{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
            if (c.x >= a.x && c.x <= b.x && c.y >= a.y && c.y <= b.y) {
                // Its keys, a Shortcut's on them only without the focus ring (imlui.runtime.focus_keys).
                for (const ImGuiKeyChord chord : {ImGuiKeyChord{ImGuiKey_Menu}, ImGuiMod_Shift | ImGuiKey_F10})
                    if (focus_keys::takeChord(chord, g.NavId) &&
                        ImGui::IsKeyChordPressed(chord, ImGuiInputFlags_None, g.NavId))
                        openAt = ImVec2{min.x, max.y};
            }
        }
    }
    if (openAt) {
        context_menu::claim(frame);
        storage->SetFloat(popup, openAt->x);
        storage->SetFloat(popup + 1, openAt->y);
    } else if (!ImGui::IsPopupOpen(popup, ImGuiPopupFlags_None)) {
        return; // neither opening nor open: nothing more to do
    }
    const ImVec2 at{storage->GetFloat(popup, a.x), storage->GetFloat(popup + 1, b.y)};
    const auto item = g.LastItemData; // the group stays the last item (its tooltip, its parent's layout)
    popupMenu(node, luaui::keys::contextMenu, popupId, at, at, openAt.has_value());
    g.LastItemData = item;
}

void Renderer::popupMenu(const Node& node, const lua::Key& prop, const char* popupId, ImVec2 a, ImVec2 b, bool open) {
    lua::State* state = node.state();
    if (node.pushRaw(prop) != lua::Type::Table) {
        lua::pop(state);
        return;
    }
    const int menuIdx = lua::gettop(state);
    const Node menu{state, menuIdx};
    // The Menu's own common props, as the renderer's wrapper applies them to an element: `visible = false` doesn't
    // open it (and closes it when it is open), `enabled = false` disables its items.
    const bool menuShown = shown(menu);
    if (open && menuShown) ImGui::OpenPopup(popupId);
    if (skin().beginAnchoredMenu(popupId, a, b, dp(112))) {
        if (menuShown) {
            const bool disabled = menu.has(luaui::keys::enabled) && !menu.boolean(luaui::keys::enabled, true);
            if (disabled) ImGui::BeginDisabled();
            renderChildren(menu);
            if (disabled) ImGui::EndDisabled();
        } else {
            ImGui::CloseCurrentPopup();
        }
        skin().endAnchoredMenu();
    }
    lua::settop(state, menuIdx - 1);
}

} // namespace imlui
