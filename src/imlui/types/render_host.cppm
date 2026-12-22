// RenderHost: what an element's Frame reaches of the renderer, defined under it so that the type layer
// (imlui.types.frame, imlui.types.registry) needn't import imlui.ui.renderer, which is built on the type layer.
//
// The part every Frame uses on every pass of every layout is here and not virtual: the walk over an element's children
// (forEachChild, ChildRef and the children memo the passes of a frame share), an element's identity and ImGui ID, the
// nesting count, fillsWidth() and intrinsicSize() (which go to the element types, RenderHost::Types, which the type
// registry implements). What renders is virtual, and the Renderer (imlui.ui.renderer, the only RenderHost) implements
// it: renderShown(), renderUnseen(), renderChildren(), attachMenu(), and the stack layout (renderStack(), stackSize()).
// Each is one indirect call around a whole element's (or container's) render.
//
// An element's identity is its instance's id (ScriptObject::objectId(), through Types::elementId), not its table's
// address: Lua may collect a table and allocate a new one at the same address, which must start fresh instead of
// inheriting the dead element's ImGui state (an open tree, a scroll position, a text edit) or its size in the layout
// cache. The ImGui ID scope of an element and its layout cache key are both made from that id.
export module imlui.types.render_host;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
import imlui.image.image_cache;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.platform.stack;
import imlui.diag.cache_registry;
import imlui.runtime.id_map;
import imlui.runtime.layout_cache;
import imlui.types.props;
import imlui.types.transition;

export namespace imlui {

class RenderHost {
public:
    /// The element types the renderer dispatches to, by type name (`__type`). TypeRegistry implements it.
    class Types {
    public:
        /// Whether a type is registered under a name, and whether it takes layout space.
        enum class Kind { Unknown, Visual, NonVisual };

        /// What the element `node` is: by its instance's type once it has one (no `__type` read or name lookup),
        /// else by its `__type`.
        [[nodiscard]] virtual Kind kind(const luaui::Node& node) const = 0;
        /// Syncs the visual element `node` for its render (once a frame, as renderElement() would) and returns which of
        /// the fields the visual props read its table holds (imlui::visualKeys(), allVisualKeys when it can't tell).
        /// The renderer asks it before it reads them (visualProps()). By default: no sync, allVisualKeys.
        [[nodiscard]] virtual VisualKeys prepareRender(const luaui::Node& node);
        /// Syncs and renders the element `node`, of a registered type. Runs inside the renderer's per-element
        /// wrapper. `synced`: prepareRender() synced it and no Lua ran since, so the sync is skipped.
        virtual void renderElement(RenderHost& renderer, const luaui::Node& node, bool synced) = 0;
        /// Whether the element `node` fills the available width when its `width` is unset: its type's own default
        /// (TypeBuilder::fillsWidth / fillsWidthWhen) or its content (Element::contentFillsWidth). Syncs the
        /// element's properties; computed once a frame.
        [[nodiscard]] virtual bool fillsWidth(RenderHost& renderer, const luaui::Node& node) = 0;
        /// The element's intrinsic size with `maxWidth` available (Element::intrinsicSize): nullopt when its type
        /// can't tell before rendering. Syncs the element's properties; computed once a frame per `maxWidth`.
        [[nodiscard]] virtual std::optional<ImVec2> intrinsicSize(RenderHost& renderer, const luaui::Node& node,
                                                                  float maxWidth) = 0;
        /// The element's identity: its instance's ScriptObject::objectId(), unique for the process's lifetime and
        /// never reused (created now if the table has none yet). 0 when it has no instance: an unregistered type,
        /// or a constructor that threw (reported).
        [[nodiscard]] virtual std::uint64_t elementId(const luaui::Node& node) = 0;
        /// elementId() and kind() at once: what Frame::Child asks of every child a layout visits, on every pass.
        struct Identity {
            std::uint64_t id = 0;
            Kind kind = Kind::Unknown;
        };
        /// By default elementId() and kind(); an implementation can answer both with one lookup of the instance.
        [[nodiscard]] virtual Identity identity(const luaui::Node& node);
        /// Whether the element's type declares its own `onClicked` signal (TypeBuilder::signal: a Button, a Canvas):
        /// then the renderer leaves its `onClicked` to it, and doesn't call it for a click on the element's rect.
        [[nodiscard]] virtual bool declaresOnClicked(const luaui::Node& node) const = 0;

        virtual ~Types() = default;
    };

    /// `types` must outlive the host.
    explicit RenderHost(Types& types);
    virtual ~RenderHost() = default;
    RenderHost(const RenderHost&) = delete;
    RenderHost& operator=(const RenderHost&) = delete;
    RenderHost(RenderHost&&) = delete;
    RenderHost& operator=(RenderHost&&) = delete;

    /// The deepest an element tree nests: Renderer::render(), intrinsicSize(), fillsWidth() and the inline containers
    /// forEachChild() splices each count a level. A deeper tree is almost surely a cycle (`a[1] = b; b[1] = a`, a
    /// Loader that shows its own ancestor), which would overflow the native stack: the levels past it are skipped
    /// and reported as a script error.
    static constexpr int maxDepth = 256;
    /// The native stack a level needs left (platform::stackRemaining()): a level entered with less is skipped and
    /// reported like one past maxDepth, so a tree too deep for the thread's stack is cut instead of overflowing it.
    /// What runs below the deepest level (a leaf's widgets, a Lua handler, a thrown error's unwinding) has this much.
    static constexpr std::size_t stackReserve = std::size_t{256} * 1024;

    /// Native window title: the root ApplicationWindow's `title` prop; empty without one (the host shows its configured
    /// title).
    [[nodiscard]] const std::string& windowTitle() const;
    void setWindowTitle(std::string title);

    /// The images that Image elements draw (decoded from the owner's resources); null when there are none.
    /// Set by the owner (the Engine, the test harness); it must outlive the renderer's use of it.
    [[nodiscard]] ImageCache* images() const;
    void setImages(ImageCache* images);

    /// Whether the tree is shown in a terminal's characters, where an Image shows its `alt` text. Set by the owner.
    [[nodiscard]] bool characters() const;
    void setCharacters(bool characters);

    /// The element's identity (Types::elementId): unique, never reused; 0 without an instance.
    [[nodiscard]] std::uint64_t elementId(const luaui::Node& node);
    /// elementId() and the element's kind at once (Types::identity), for Frame::Child.
    [[nodiscard]] Types::Identity identity(const luaui::Node& node);
    /// The ImGui ID in the current ID scope of the element whose elementId() is `id`: elementImGuiId().
    [[nodiscard]] static ImGuiID imguiId(std::uint64_t id);
    /// The ImGui ID of the element in the current ID scope, made from elementId(): the ID of the scope
    /// Renderer::render() pushes for it, and its key in the layout cache.
    [[nodiscard]] ImGuiID elementImGuiId(const luaui::Node& node);
    /// Pushes the element's ImGui ID scope, the one Renderer::render() renders it in (pop with ImGui::PopID()): for a
    /// container that renders a child's children itself (TabBar renders the current Tab's content).
    void pushElementId(const luaui::Node& node);

private:
    struct ChildMemo;

public:
    /// A child that forEachChild() visits: its table at a stack index, and what the passes over its container's
    /// children learned of it on this frame. A layout asks the same of a child on every pass (a Row's fills, sizes and
    /// render; its parent's contentFillsWidth and size questions), so each answer (`visible`, the kind and identity,
    /// the `width`) is looked up once a frame while luaui::changes() stands still and the container's child at its
    /// place is the same table (ChildMemo): a handler that ran in between, or a changed child list, looks it up again.
    /// Valid only inside the forEachChild() callback that gives it.
    class ChildRef {
    public:
        /// A child with nothing remembered (not met by forEachChild(): a ListView's item): every answer is looked up.
        ChildRef(RenderHost& renderer, lua::State* state, int idx);

        [[nodiscard]] lua::State* state() const { return m_state; }
        [[nodiscard]] int index() const { return m_index; }
        /// Its table, with what its metatable is to property reads when the walk knew it (ChildShape) and no handler
        /// ran since (one may have given the table another metatable).
        [[nodiscard]] luaui::Node node() const;
        /// Its instance's id as transition::elementKey() reads it (`__native`, no instance created): 0 without one. The
        /// one the walk read when it did (and found an instance), else read now.
        [[nodiscard]] std::uint64_t instanceKey() const;
        /// imlui::shown(): its `visible`.
        [[nodiscard]] bool shown() const;
        /// Types::kind(): what the element is, without creating its instance.
        [[nodiscard]] Types::Kind kind() const;
        /// Types::identity(): its instance's id (the instance created now if it has none) and its kind.
        [[nodiscard]] Types::Identity identity() const;
        /// sizeProp(node, "width"): its `width` in pixels, -1 to fill.
        [[nodiscard]] float width() const;
        /// Whether it fills the available width: a fill width(), or none on an element that fills
        /// (RenderHost::fillsWidth).
        [[nodiscard]] bool fillsWidth() const;

        /// What a ChildMemo holds of a child, taken on `frame` at luaui::changes() `changes` from `table`.
        struct Fact {
            const void* table = nullptr;
            int frame = -1;
            std::uint64_t changes = 0;
            bool element = false;     ///< it has a `__type`
            bool inl = false;         ///< `__inline`
            std::int8_t visible = -1; ///< -1: not read yet
            std::int8_t kind = -1;    ///< a Types::Kind, -1: not looked up yet
            std::int8_t fills = -1;   ///< fillsWidth(), -1: not asked yet
            bool hasId = false;
            bool hasWidth = false;
            float width = 0.0f;
            std::uint64_t id = 0;
        };

    private:
        friend class RenderHost;
        ChildRef(RenderHost& renderer, lua::State* state, int idx, ChildMemo* memo, std::size_t pos);
        /// What the memo holds of this child while it is of this frame, of this luaui::changes() and of this table;
        /// else null. Not kept across a call into Lua: the memo may grow meanwhile.
        [[nodiscard]] Fact* fact() const;

        RenderHost* m_renderer;
        lua::State* m_state;
        int m_index;
        /// Whether the walk records facts (fact()); a Reuse walk's child has the memo for its shape only. Here, in the
        /// space after m_index, and nothing more of the shape in the ChildRef: one is on the native stack at every
        /// level of nesting, several times in a debug build, and RendererDepth's tests fail when a level grows.
        bool m_facts = false;
        ChildMemo* m_memo = nullptr; ///< null: nothing remembered
        std::size_t m_pos = 0;       ///< its place in m_memo
    };

    /// What a forEachChild() does with the container's children memo (ChildRef).
    enum class Memo {
        /// Remembers what it learns of the children, for the passes after it: a layout that asks about its children
        /// before it renders them (Frame::forEachChild: a Row's plan, contentFillsWidth, a stack's size).
        Record,
        /// Uses what earlier passes of the frame remembered, and remembers nothing new: a container's render pass,
        /// often the only pass over its children (a long page's stack, most of whose children are culled), where
        /// recording would cost more than it saves.
        Reuse,
    };

    /// Calls f(ChildRef&) for every child element, or f(stackIndex) for an `f` that takes an int. Children come from
    /// the element's array part, or from its `__children(self)` function (Repeater / ListView / If / Loader on the
    /// Lua side), called once a frame per element (pushChildren). Inline containers are spliced into the parent.
    template <class F>
    void forEachChild(const luaui::Node& node, F&& f) {
        forEachChild(node, Memo::Record, f);
    }
    /// The same, with what it does with the children memo.
    template <class F>
    void forEachChild(const luaui::Node& node, Memo memo, F&& f) {
        lua::State* state = node.state();
        // Room for pushChildren() and a child: each inline container spliced in nests a level on the Lua stack.
        if (!lua::checkstack(state, 16) || !pushChildren(node)) return;
        const int src = lua::gettop(state);
        {
            ChildWalk walk{*this, node, memo};
            walkChildren(walk, src, f);
        }
        lua::settop(state, src - 1);
    }

    /// Whether the element at `idx` fills the available width when its `width` is unset (Types::fillsWidth: its
    /// type's policy or its content).
    [[nodiscard]] bool fillsWidth(lua::State* state, int idx);
    /// The element's intrinsic size (Element::intrinsicSize) with `maxWidth` available, if its type knows it.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const luaui::Node& node, float maxWidth);

    // ---- what renders: the Renderer implements these

    /// Renders the element `node`, whose `visible` the caller has just read as true (not read again) and whose
    /// identity() it knows (not looked up again): Frame::Child::render(). Like Renderer::render() otherwise.
    virtual bool renderShown(const luaui::Node& node, const Types::Identity& identity) = 0;
    /// Renders the element at `idx` like Renderer::render(), measured but not seen (clipped away), and asks for another
    /// frame: for a layout that can't place it yet, on the first frame it has neither an intrinsic size nor a
    /// size in the layout cache, so it doesn't flash in the wrong place.
    virtual bool renderUnseen(lua::State* state, int idx) = 0;
    /// Renders every child of `node` in order (inline containers spliced in, hidden children skipped).
    virtual void renderChildren(const luaui::Node& node) = 0;
    /// Pops up the Menu element in `node`'s field `prop` (`menu`, or a selectable Text's `contextMenu`) anchored to the
    /// last item when `clicked`; renders it while open.
    virtual void attachMenu(const luaui::Node& node, bool clicked, const lua::Key& prop) = 0;
    /// The stack layout (imlui.ui.stack_layout): renders the children of `node` top to bottom with the gap
    /// `spacing` (dp), placed by its `align`; returns the right edge (screen x) of the widest visual child.
    virtual float renderStack(const luaui::Node& node, std::optional<double> spacing) = 0;
    /// The size renderStack() takes with `maxWidth` available, from the children's intrinsic sizes; nullopt when a
    /// visual child has none.
    [[nodiscard]] virtual std::optional<ImVec2> stackSize(const luaui::Node& node, float maxWidth,
                                                          std::optional<double> spacing) = 0;

protected:
    /// Counts a level of nesting while it lives; false past maxDepth or with less than stackReserve of the native stack
    /// left (reported).
    class Nesting {
    public:
        explicit Nesting(RenderHost& renderer);
        ~Nesting();
        Nesting(const Nesting&) = delete;
        Nesting& operator=(const Nesting&) = delete;
        Nesting(Nesting&&) = delete;
        Nesting& operator=(Nesting&&) = delete;
        explicit operator bool() const { return m_ok; }

    private:
        int& m_depth;
        bool m_ok;
    };
    /// Reports a tree nested deeper than maxDepth, or than the native stack holds (`stack`) at `depth` levels
    /// (luaui::reportError, which reports a message once).
    static void reportTooDeep(int depth, bool stack);
    /// Levels of nesting entered now (Nesting): 0 outside any element.
    [[nodiscard]] int depth() const { return m_depth; }

    Types& m_types;

private:
    /// What the passes over a container's children on a frame learned of them (ChildRef), by their place in the walk
    /// (inline containers' children spliced in, the inline containers themselves too). Kept per container table;
    /// each fact holds the frame, the luaui::changes() and the child table it was taken at, so a handler that ran
    /// since, or a child list that changed (another table at a place), has the child looked up again. Besides the
    /// facts of a frame, it keeps the children's ChildShapes across frames.
    ///
    /// A ChildShape is what stays true of a child for as long as the same table with the same instance is at its place:
    /// whether it is an element and an inline container (`__type` and `__inline`, which an element gets when it is
    /// built and keeps), and its metatable as property reads take it (luaui::Node::classifyMeta). So a walk over a
    /// long page whose children are mostly culled (a Reuse pass, with no facts of this frame) reads `__native` for a
    /// child instead of `__type` and `__inline`, hands that id on (ChildRef::instanceKey: the culling memo reads no
    /// `__native` again), and gives the child's Node its metatable's class after one getmetatable (an absent `visible`
    /// costs no read of the metatable's marker). Not kept: `visible`, or anything else a script writes to the table (a
    /// raw write leaves no trace, and ui.__tick moves luaui::changes() on every frame), so a child's `visible` is still
    /// read on every frame.
    struct ChildShape {
        const void* table = nullptr;
        std::uint64_t instance = 0; ///< its instance's id (transition::elementKey); 0: the shape is never used
        bool element = false;       ///< it has a `__type`
        bool inl = false;           ///< `__inline`
        luaui::Node::MetaSeen meta; ///< (Unknown until a walk found the shape again)
        /// luaui::changes() when a walk last read `instance` at this place: until a handler runs, a ChildRef takes the
        /// instance and the metatable's class from here (ChildRef::instanceKey, node).
        std::uint64_t changes = 0;
    };
    struct ChildMemo {
        lua::State* state = nullptr;
        int frame = -1; ///< the last frame a walk used it
        int walks = 0;  ///< walks of it running (a container that holds itself, cut at maxDepth)
        std::vector<ChildRef::Fact> facts;
        std::vector<ChildShape> shapes; ///< by place, across frames (each validated by its table and instance)
    };
    struct ChildMemos {
        std::uint64_t context = 0; ///< the key of the ImGui context the memos are of (contextKey())
        int swept = 0;
        int walks = 0; ///< walks running: memos are dropped only while none runs (a ChildRef points into one)
        IdMap<std::unique_ptr<ChildMemo>> byTable; ///< (a ChildRef points into a memo: they stay put)
    };

    /// One forEachChild() over a container: its memo (null outside a frame), and the place of the next child.
    class ChildWalk {
    public:
        ChildWalk(RenderHost& renderer, const luaui::Node& node, Memo mode);
        ~ChildWalk();
        ChildWalk(const ChildWalk&) = delete;
        ChildWalk& operator=(const ChildWalk&) = delete;
        ChildWalk(ChildWalk&&) = delete;
        ChildWalk& operator=(ChildWalk&&) = delete;

        /// The table at stack index `idx`, the next item of the walk.
        struct Item {
            bool element; ///< it has a `__type`
            bool inl;     ///< an inline container (`__inline`): its children are spliced in
            ChildRef ref;
        };
        [[nodiscard]] Item next(int idx);
        [[nodiscard]] lua::State* state() const { return m_state; }

    private:
        RenderHost& m_renderer;
        lua::State* m_state;
        ChildMemo* m_memo = nullptr;
        std::size_t m_pos = 0;
        bool m_record;
    };

    /// forEachChild()'s loop over the children list at stack index `src`, inline containers spliced in. It runs to the
    /// list's largest index (lua::lastIndex), not to the border `#t` picks: a nil among the children is skipped.
    template <class F>
    void walkChildren(ChildWalk& walk, int src, F& f) {
        lua::State* state = walk.state();
        const lua::Integer len = lua::lastIndex(state, src);
        for (lua::Integer i = 1; i <= len; ++i) {
            lua::rawgeti(state, src, i);
            if (lua::istable(state, -1)) {
                const int idx = lua::gettop(state);
                ChildWalk::Item item = walk.next(idx);
                if (item.element && item.inl) {
                    const Nesting level{*this};
                    if (level && item.ref.shown() && lua::checkstack(state, 16) &&
                        pushChildren(luaui::Node{state, idx}))
                        walkChildren(walk, lua::gettop(state), f);
                } else if (item.element) {
                    if constexpr (std::invocable<F&, int>)
                        f(idx);
                    else
                        f(item.ref);
                }
            }
            lua::settop(state, src);
        }
    }

    /// Pushes the table that holds the children of `node`: the node itself, or what its `__children(self)` returned.
    /// That call (a read: the model function, the delegates it builds) runs once a frame per element while
    /// luaui::changes() stands still, so the passes of a layout (a Row's: which children fill, their sizes, the
    /// render; the fills and intrinsic sizes its parent asks about) share it; a handler that ran in between makes
    /// the next pass call it again. Returns false, with nothing pushed, when it failed (reported) or returned no
    /// table.
    bool pushChildren(const luaui::Node& node);

    ChildMemos m_childMemos;
    std::string m_title{"imlui"};
    ImageCache* m_images = nullptr;
    bool m_characters = false;
    int m_depth = 0; ///< levels of nesting entered (Nesting)
    /// The children memos in the cache registry (imlui.diag.cache_registry), for as long as this host lives.
    std::vector<diag::CacheRegistration> m_registrations;
};

} // namespace imlui

module :private;

namespace imlui {

using luaui::Node;

namespace {

/// Its address is the registry key of the children cache (RenderHost::pushChildren). Not const: identical const
/// objects may be folded into one address by the linker.
char childrenCacheKey = 0;

/// An element id as the "pointer" ImGui hashes for an ID (ImGui::GetID/PushID(const void*) hash the pointer's bytes,
/// unlike the string overloads, which treat "###" specially). With 32-bit pointers (WebAssembly) the upper half is mixed
/// into the lower one: ImGui's hash is 32 bits anyway.
const void* hostIdKey(std::uint64_t id) {
    if constexpr (sizeof(void*) < sizeof(std::uint64_t)) id ^= (id >> 32) * 0x9E3779B1u;
    return reinterpret_cast<const void*>(static_cast<std::uintptr_t>(id));
}

} // namespace

RenderHost::RenderHost(Types& types) : m_types{types} {
    // The children memos: dropped once their containers stop rendering for a while. Their bytes are the map's slots (a
    // memo's own allocation not included).
    m_registrations.emplace_back(
        "renderer.childMemos", diag::Bound::age(layout::ageSweepFrames), [this](const diag::CacheContext&) {
            return diag::CacheSize{.entries = m_childMemos.byTable.size(), .bytes = m_childMemos.byTable.bytes()};
        });
}

const std::string& RenderHost::windowTitle() const { return m_title; }
void RenderHost::setWindowTitle(std::string title) { m_title = std::move(title); }
ImageCache* RenderHost::images() const { return m_images; }
void RenderHost::setImages(ImageCache* images) { m_images = images; }
bool RenderHost::characters() const { return m_characters; }
void RenderHost::setCharacters(bool characters) { m_characters = characters; }

RenderHost::Types::Identity RenderHost::Types::identity(const Node& node) { return {elementId(node), kind(node)}; }
VisualKeys RenderHost::Types::prepareRender(const Node&) { return allVisualKeys; }

RenderHost::Nesting::Nesting(RenderHost& renderer) : m_depth{renderer.m_depth}, m_ok{++m_depth <= maxDepth} {
    if (!m_ok) {
        reportTooDeep(m_depth, false);
        return;
    }
    const std::optional<std::size_t> left = platform::stackRemaining();
    if (left && *left < stackReserve) {
        m_ok = false;
        reportTooDeep(m_depth, true);
    }
}
RenderHost::Nesting::~Nesting() { --m_depth; }

void RenderHost::reportTooDeep(int depth, bool stack) {
    if (stack)
        luaui::reportError("element tree nested deeper than the native stack holds (" + std::to_string(depth) +
                           " levels; does an element contain itself?); the deeper levels are skipped");
    else
        luaui::reportError("element tree nested deeper than " + std::to_string(maxDepth) +
                           " levels (does an element contain itself?); the deeper levels are skipped");
}

std::uint64_t RenderHost::elementId(const Node& node) { return m_types.elementId(node); }
RenderHost::Types::Identity RenderHost::identity(const Node& node) { return m_types.identity(node); }
ImGuiID RenderHost::imguiId(std::uint64_t id) { return ImGui::GetID(hostIdKey(id)); }
ImGuiID RenderHost::elementImGuiId(const Node& node) { return imguiId(elementId(node)); }
void RenderHost::pushElementId(const Node& node) { ImGui::PushOverrideID(elementImGuiId(node)); }

bool RenderHost::pushChildren(const Node& node) {
    lua::State* state = node.state();
    if (node.pushRaw(luaui::keys::children) != lua::Type::Function) {
        lua::pop(state);
        lua::pushvalue(state, node.index());
        return true;
    }
    const int fn = lua::gettop(state);
    const auto frame = static_cast<lua::Integer>(ImGui::GetFrameCount());
    const auto changes = static_cast<lua::Integer>(luaui::changes());
    // The cache, in the registry: element -> { children, frame, changes }, weak keys.
    if (lua::rawgetp(state, lua::registryIndex, &childrenCacheKey) != lua::Type::Table) {
        lua::pop(state);
        lua::createtable(state, 0, 0);
        lua::createtable(state, 0, 1);
        lua::pushcstring(state, "k");
        lua::setfield(state, -2, "__mode");
        lua::setmetatable(state, -2);
        lua::pushvalue(state, -1);
        lua::rawsetp(state, lua::registryIndex, &childrenCacheKey);
    }
    const int cache = lua::gettop(state);
    lua::pushvalue(state, node.index());
    if (lua::rawget(state, cache) == lua::Type::Table) {
        const int entry = lua::gettop(state);
        lua::rawgeti(state, entry, 2);
        lua::rawgeti(state, entry, 3);
        const bool fresh = lua::tointeger(state, -2) == frame && lua::tointeger(state, -1) == changes;
        lua::settop(state, entry);
        if (fresh && lua::rawgeti(state, entry, 1) == lua::Type::Table) {
            lua::insert(state, fn); // the children where the function was
            lua::settop(state, fn);
            return true;
        }
        lua::settop(state, entry); // stale: refilled below, so an element costs no new table a frame
    } else {
        lua::pop(state);
        lua::createtable(state, 3, 0);
        lua::pushvalue(state, node.index());
        lua::pushvalue(state, -2);
        lua::rawset(state, cache);
    }
    const int entry = lua::gettop(state);
    lua::pushvalue(state, fn);
    lua::pushvalue(state, node.index());
    // A read (safeRead): it doesn't move luaui::changes(), so the stamp taken before the call still holds after it.
    if (!luaui::safeRead(state, 1, 1) || !lua::istable(state, -1)) {
        lua::settop(state, fn - 1); // the entry keeps its old stamp: the next pass calls the function again
        return false;
    }
    const int list = lua::gettop(state);
    lua::pushvalue(state, list);
    lua::rawseti(state, entry, 1);
    lua::pushinteger(state, frame);
    lua::rawseti(state, entry, 2);
    lua::pushinteger(state, changes);
    lua::rawseti(state, entry, 3);
    lua::insert(state, fn); // the children where the function was
    lua::settop(state, fn);
    return true;
}

// ------------------------------------------------------------ the children memo

namespace {

/// The current ImGui frame; -1 without a context (nothing is remembered then).
int memoFrame() { return ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : -1; }

} // namespace

RenderHost::ChildRef::ChildRef(RenderHost& renderer, lua::State* state, int idx)
    : m_renderer{&renderer}, m_state{state}, m_index{lua::absindex(state, idx)} {}

RenderHost::ChildRef::ChildRef(RenderHost& renderer, lua::State* state, int idx, ChildMemo* memo, std::size_t pos)
    : m_renderer{&renderer}, m_state{state}, m_index{idx}, m_facts{memo != nullptr}, m_memo{memo}, m_pos{pos} {}

namespace {

/// The shape at `pos` of `shapes` when a walk read it for `table` and no handler ran since, else null. (Another table
/// may be there: a walk of the same container inside this one, for a container that holds itself.)
template <class Shapes>
auto currentShape(const Shapes& shapes, std::size_t pos, const void* table) -> decltype(shapes.data()) {
    if (pos >= shapes.size()) return nullptr;
    const auto& s = shapes[pos];
    return s.instance != 0 && s.table == table && s.changes == luaui::changes() ? &s : nullptr;
}

} // namespace

luaui::Node RenderHost::ChildRef::node() const {
    if (m_memo)
        if (const ChildShape* s = currentShape(m_memo->shapes, m_pos, lua::topointer(m_state, m_index)))
            return {m_state, m_index, s->meta.meta};
    return {m_state, m_index};
}

// The key the walk read, while no handler ran since. An instance the walk didn't find may have been made meanwhile
// (identity()), so 0 is read again.
std::uint64_t RenderHost::ChildRef::instanceKey() const {
    if (m_memo)
        if (const ChildShape* s = currentShape(m_memo->shapes, m_pos, lua::topointer(m_state, m_index)))
            return s->instance;
    return transition::elementKey(luaui::Node{m_state, m_index});
}

RenderHost::ChildRef::Fact* RenderHost::ChildRef::fact() const {
    if (!m_facts || m_pos >= m_memo->facts.size()) return nullptr;
    Fact& f = m_memo->facts[m_pos];
    if (f.frame < 0 || f.frame != memoFrame() || f.changes != luaui::changes() ||
        f.table != lua::topointer(m_state, m_index))
        return nullptr;
    return &f;
}

// Each answer is stored only when the fact still holds after the lookup: a lookup that counted as a change (a binding
// that failed) leaves nothing, like the prop memo (imlui.types.props).
bool RenderHost::ChildRef::shown() const {
    if (const Fact* f = fact(); f && f->visible >= 0) return f->visible != 0;
    const bool v = imlui::shown(node());
    if (Fact* f = fact()) f->visible = v ? 1 : 0;
    return v;
}

RenderHost::Types::Kind RenderHost::ChildRef::kind() const {
    if (const Fact* f = fact(); f && f->kind >= 0) return static_cast<Types::Kind>(f->kind);
    const Types::Kind k = m_renderer->m_types.kind(node());
    if (Fact* f = fact()) f->kind = static_cast<std::int8_t>(k);
    return k;
}

RenderHost::Types::Identity RenderHost::ChildRef::identity() const {
    if (const Fact* f = fact(); f && f->hasId) return {f->id, static_cast<Types::Kind>(f->kind)};
    const Types::Identity identity = m_renderer->identity(node());
    if (Fact* f = fact()) {
        f->hasId = true;
        f->id = identity.id;
        f->kind = static_cast<std::int8_t>(identity.kind);
    }
    return identity;
}

float RenderHost::ChildRef::width() const {
    if (const Fact* f = fact(); f && f->hasWidth) return f->width;
    const float w = sizeProp(node(), "width");
    if (Fact* f = fact()) {
        f->hasWidth = true;
        f->width = w;
    }
    return w;
}

bool RenderHost::ChildRef::fillsWidth() const {
    if (const Fact* f = fact(); f && f->fills >= 0) return f->fills != 0;
    const float w = width();
    const bool fills = w != 0.0f ? w < 0.0f : m_renderer->fillsWidth(m_state, m_index);
    if (Fact* f = fact()) f->fills = fills ? 1 : 0;
    return fills;
}

RenderHost::ChildWalk::ChildWalk(RenderHost& renderer, const Node& node, Memo mode)
    : m_renderer{renderer}, m_state{node.state()}, m_record{mode == Memo::Record} {
    const std::uint64_t context = contextKey();
    if (context == 0) return; // outside a frame: nothing is remembered
    ChildMemos& memos = renderer.m_childMemos;
    const int frame = ImGui::GetFrameCount();
    if (memos.walks == 0) {
        // Memos are dropped only while no walk runs: a ChildRef points into its container's.
        if (memos.context != context) {
            memos.byTable.clear();
            memos.context = context;
            memos.swept = frame;
        }
        // Containers that stopped rendering leave their memo: dropped once no walk used it for layout::ageSweepFrames,
        // checked every ageSweepFrames (and at once when the frame count went back: a context whose frames count from
        // 0 again). Not "not used on this frame": the sweep runs at the first walk of a frame, before any other memo
        // was used on it, and would drop them all, the children's shapes with them.
        if (frame - memos.swept >= layout::ageSweepFrames || frame < memos.swept) {
            const bool back = frame < memos.swept;
            memos.swept = frame;
            memos.byTable.eraseIf([&](std::uint64_t, const std::unique_ptr<ChildMemo>& m) {
                return back || frame - m->frame >= layout::ageSweepFrames;
            });
        }
    } else if (memos.context != context) {
        return;
    }
    // Made by every walk, a Reuse one too: it keeps the children's shapes for the next frames (a long page's stack
    // walks its children only in its render, a Reuse pass). A Reuse walk records no facts.
    const auto key = reinterpret_cast<std::uintptr_t>(node.ptr());
    std::unique_ptr<ChildMemo>& slot = memos.byTable[key];
    if (!slot) slot = std::make_unique<ChildMemo>();
    ChildMemo& memo = *slot;
    if (memo.state != m_state) {
        if (memo.walks > 0) return; // (another state's walk of a table at this address: none to share)
        memo.state = m_state;
        memo.facts.clear();
        memo.shapes.clear();
    }
    memo.frame = frame;
    ++memo.walks;
    ++memos.walks;
    m_memo = &memo;
}

RenderHost::ChildWalk::~ChildWalk() {
    if (!m_memo) return;
    --m_memo->walks;
    --m_renderer.m_childMemos.walks;
    // A shorter child list than at the last walk: its facts and shapes past the end are of children no longer there.
    if (m_memo->walks > 0) return;
    if (m_record && m_memo->facts.size() > m_pos) m_memo->facts.resize(m_pos);
    if (m_memo->shapes.size() > m_pos) m_memo->shapes.resize(m_pos);
}

RenderHost::ChildWalk::Item RenderHost::ChildWalk::next(int idx) {
    const auto look = [&](bool& element, bool& inl) {
        // `__type` is the table's own field in every element: read raw first (through its Key), and only a table
        // without one through its metatable (a script's __index may answer).
        if (lua::rawget(m_state, idx, luaui::keys::type) == lua::Type::Nil) {
            lua::pop(m_state);
            lua::getfield(m_state, idx, "__type");
        }
        element = lua::isstring(m_state, -1);
        lua::pop(m_state);
        lua::rawget(m_state, idx, luaui::keys::inlined); // raw: only the table's own marker counts
        inl = lua::toboolean(m_state, -1);
        lua::pop(m_state);
    };
    if (!m_memo) {
        Item item{false, false, ChildRef{m_renderer, m_state, idx, nullptr, 0}};
        look(item.element, item.inl);
        return item;
    }
    const std::size_t pos = m_pos++;
    const void* table = lua::topointer(m_state, idx);
    const int frame = ImGui::GetFrameCount();
    const std::uint64_t changes = luaui::changes();
    if (pos < m_memo->facts.size()) {
        const ChildRef::Fact& f = m_memo->facts[pos];
        if (f.table == table && f.frame == frame && f.changes == changes) {
            return {f.element, f.inl, ChildRef{m_renderer, m_state, idx, m_memo, pos}};
        }
    }
    // Its shape from an earlier walk (ChildShape), when the same table with the same instance is at this place: no
    // `__type` and `__inline` read, and its metatable classified by one getmetatable.
    Item item{false, false, ChildRef{m_renderer, m_state, idx, m_memo, pos}};
    item.ref.m_facts = m_record;
    const std::uint64_t instance = transition::elementKey(Node{m_state, idx});
    if (pos >= m_memo->shapes.size()) m_memo->shapes.resize(pos + 1);
    if (ChildShape& s = m_memo->shapes[pos]; instance != 0 && s.instance == instance && s.table == table) {
        item.element = s.element;
        item.inl = s.inl;
        (void)Node::classifyMeta(m_state, idx, s.meta); // (runs no Lua)
        s.changes = changes;
    } else {
        look(item.element, item.inl); // (a `__type` read through a script's __index runs Lua: indexed again below)
        if (pos < m_memo->shapes.size())
            m_memo->shapes[pos] = {
                .table = table,
                .instance = instance,
                .element = item.element,
                .inl = item.inl,
                .meta = {},
                .changes = changes};
    }
    if (!m_record) return item;
    if (pos >= m_memo->facts.size()) m_memo->facts.resize(pos + 1);
    ChildRef::Fact& g = m_memo->facts[pos];
    g = ChildRef::Fact{};
    g.table = table;
    g.frame = frame;
    g.changes = changes;
    g.element = item.element;
    g.inl = item.inl;
    return item;
}

bool RenderHost::fillsWidth(lua::State* state, int idx) {
    const Nesting level{*this};
    return level && m_types.fillsWidth(*this, Node{state, idx});
}

std::optional<ImVec2> RenderHost::intrinsicSize(const Node& node, float maxWidth) {
    const Nesting level{*this};
    if (!level) return std::nullopt;
    return m_types.intrinsicSize(*this, node, maxWidth);
}

} // namespace imlui
