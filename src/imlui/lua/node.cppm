// Node: a UI element on the Lua side, seen from C++.
//
// An element is a plain table: { __type = "Button", text = "OK",
// onClicked = function(self) ... end, [1..n] = children }.
// Property values may be:
//   * plain values           text = "Hello"
//   * bindings (functions)   text = function(self) return "n = " .. s.n end
//                            re-evaluated every frame, like a QML binding
//   * two-way bindings       value = ui.bind(state, "volume")
// `Node` reads/writes properties honouring those three forms and emits
// signals (on* handlers) safely.
export module imlui.lua.node;

import std;

import lua;
import imlui.color;
import imlui.lua.element_scope;
import imlui.lua.errors;
import imlui.lua.value;

export namespace imlui::luaui {

/// A field of a metatable shared by all element tables of a type (the registered types' and the DSL's plain one):
/// such a metatable only adds methods and `parent`, never a property, so property reads skip it (see pushRaw).
inline constexpr const char* sharedMetaMarker = "__imlui_shared";

/// The fields imlui reads from every element, every frame, as lua::Keys (read with no lookup of the name).
namespace keys {
inline const lua::Key type{"__type"};
inline const lua::Key visible{"visible"};
inline const lua::Key enabled{"enabled"};
inline const lua::Key tooltip{"tooltip"};
inline const lua::Key tooltipAppearance{"tooltipAppearance"};
inline const lua::Key menu{"menu"};
inline const lua::Key contextMenu{"contextMenu"};
inline const lua::Key width{"width"};
inline const lua::Key height{"height"};
inline const lua::Key fillWidth{"fillWidth"};
inline const lua::Key cull{"cull"};
inline const lua::Key hovered{"hovered"};
inline const lua::Key onHoveredChanged{"onHoveredChanged"};
inline const lua::Key pressed{"pressed"};
inline const lua::Key onPressedChanged{"onPressedChanged"};
inline const lua::Key focused{"focused"};
inline const lua::Key onFocusedChanged{"onFocusedChanged"};
inline const lua::Key onClicked{"onClicked"};
inline const lua::Key onKey{"__onKey"}; // imlui.ui.key_pane
inline const lua::Key windowDrag{"windowDrag"};
inline const lua::Key dragValue{"dragValue"};
inline const lua::Key dragging{"dragging"};
inline const lua::Key onDraggingChanged{"onDraggingChanged"};
inline const lua::Key onDropped{"onDropped"};
inline const lua::Key onDragOver{"onDragOver"};
inline const lua::Key dropHovered{"dropHovered"};
inline const lua::Key onDropHoveredChanged{"onDropHoveredChanged"};
inline const lua::Key opacity{"opacity"};
inline const lua::Key offsetX{"offsetX"};
inline const lua::Key offsetY{"offsetY"};
inline const lua::Key scale{"scale"};
inline const lua::Key scaleX{"scaleX"};
inline const lua::Key scaleY{"scaleY"};
inline const lua::Key transition{"transition"};
inline const lua::Key enter{"enter"};
inline const lua::Key exit{"exit"};
inline const lua::Key enterOnStart{"enterOnStart"};
inline const lua::Key children{"__children"};
inline const lua::Key inlined{"__inline"};
inline const lua::Key native{"__native"};
inline const lua::Key parent{"parent"};
inline const lua::Key bind{"__bind"};
inline const lua::Key sharedMeta{sharedMetaMarker};
} // namespace keys

class Node {
public:
    /// What a table's metatable is to property reads (pushRaw): not looked at yet (Unknown); none, or one shared by a
    /// type's elements (sharedMetaMarker), so an absent field is nil (Skip); or the table's own, whose __index answers
    /// (Index).
    enum class Meta : std::uint8_t { Unknown, Skip, Index };
    /// A table's metatable as classifyMeta() last saw it: its address (null: none) and what it was.
    struct MetaSeen {
        const void* metatable = nullptr;
        Meta meta = Meta::Unknown;
    };

    /// Wraps the table at stack index `idx` (converted to an absolute index).
    Node(lua::State* state, int idx);
    /// The same, for a table whose metatable is known to be `meta` to property reads (classifyMeta()): an absent field
    /// is read without looking at the metatable again. Unknown: looked at on the first absent field, as Node(state, idx).
    Node(lua::State* state, int idx, Meta meta);

    /// What the metatable of the table at `idx` is to property reads: one getmetatable when the table has none or has
    /// the one `seen` names (whose class is taken from `seen`, its marker not read again), else its marker read too.
    /// `seen` is updated to what it found. A metatable at the address `seen` names is the one seen while a table holds
    /// it, for a table that held it all along: a type's shared metatable (Skip) lives as long as its state, so no other
    /// metatable can take its address meanwhile; a script's that was collected and replaced by another at its address
    /// is still read through (Index), the slower read that is right for any metatable.
    [[nodiscard]] static Meta classifyMeta(lua::State* state, int idx, MetaSeen& seen);

    [[nodiscard]] lua::State* state() const;
    [[nodiscard]] int index() const;
    [[nodiscard]] const void* ptr() const;

    /// The element type (`__type`), e.g. "Button".
    [[nodiscard]] std::string type() const;

    /// Pushes the raw (unresolved) field: the table's own, else what its metatable's __index gives, unless that
    /// is a metatable shared by a type's elements (sharedMetaMarker), which holds no properties.
    lua::Type pushRaw(const char* key) const;
    lua::Type pushRaw(const lua::Key& key) const;

    /// Pushes the resolved value of property `key`; returns its Lua type.
    lua::Type push(const char* key) const;
    lua::Type push(const lua::Key& key) const;
    /// push() after pushRaw(): replaces the raw value on top with the property's value (a binding on top is called,
    /// a bind object read) and returns its type.
    lua::Type resolveTop() const;

    [[nodiscard]] bool has(const char* key) const;
    [[nodiscard]] bool has(const lua::Key& key) const;

    [[nodiscard]] std::optional<double> number(const char* key) const;
    [[nodiscard]] std::optional<double> number(const lua::Key& key) const;
    [[nodiscard]] double number(const char* key, double def) const;
    [[nodiscard]] float numf(const char* key, float def) const;
    [[nodiscard]] float numf(const lua::Key& key, float def) const;
    [[nodiscard]] bool boolean(const char* key, bool def) const;
    [[nodiscard]] bool boolean(const lua::Key& key, bool def) const;
    [[nodiscard]] std::string string(const char* key, std::string_view def = {}) const;

    /// Writes a property, honouring bindings:
    ///  * two-way bind -> writes the bound source
    ///  * function binding -> left alone (the source owns the value)
    ///  * otherwise -> stored on the element itself
    void set(const char* key, const Value& v) const;

    /// Like set(), with the value on top of the stack (any Lua value); pops it.
    void setTop(const char* key) const;

    /// Calls handler `signal` (e.g. "onClicked") as handler(self, args...).
    bool emit(const char* signal, std::initializer_list<Value> args = {}) const;

    /// Reads {r, g, b[, a]} at `idx`; nullopt unless r, g and b are numbers.
    static std::optional<Color> colorFromTable(lua::State* state, int idx);

private:
    /// Replaces the bind object at `idx` (relative) with the bound value.
    void resolveBind(int idx) const;
    /// pushRaw() after the table's own field was pushed (of type `t`): an absent one is looked up through the table's
    /// own metatable (not a shared one), by `key`.
    lua::Type pushRawRest(lua::Type t, const char* key) const;
    /// The number on top (or nullopt), popped.
    std::optional<double> popNumber() const;
    /// The boolean on top (of type `t`; `def` for nil), popped.
    bool popBoolean(lua::Type t, bool def) const;

    lua::State* m_state;
    int m_index;
    /// What the table's metatable is to property reads: given, or found at the first read of a field the table lacks.
    mutable Meta m_meta = Meta::Unknown;
};

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

// bindGet(t, k) -> t[k] and bindSet(t, k, v): a two-way bind's source access, called through safeCall because
// the source's metamethods (a ui.state proxy's __newindex runs watchers) can raise.
int bindGet(lua::State* state) {
    lua::gettable(state, 1);
    return 1;
}

int bindSet(lua::State* state) {
    lua::settable(state, 1);
    return 0;
}

/// Pushes t[key] of the table at `idx`, raw: a bind object's fields are read without metamethods, so a table with
/// an __index (one that raises, too) isn't taken for a bind object.
lua::Type pushRawField(lua::State* state, int idx, const char* key) {
    idx = lua::absindex(state, idx);
    return lua::rawgetfield(state, idx, key);
}

} // namespace

Node::Node(lua::State* state, int idx) : m_state{state}, m_index{lua::absindex(state, idx)} {}
Node::Node(lua::State* state, int idx, Meta meta) : m_state{state}, m_index{lua::absindex(state, idx)}, m_meta{meta} {}

Node::Meta Node::classifyMeta(lua::State* state, int idx, MetaSeen& seen) {
    if (lua::getmetatable(state, idx) == 0) {
        seen = {nullptr, Meta::Skip};
        return Meta::Skip;
    }
    const void* metatable = lua::topointer(state, -1);
    if (seen.meta == Meta::Unknown || seen.metatable != metatable) {
        seen.metatable = metatable;
        seen.meta = lua::rawget(state, -1, keys::sharedMeta) == lua::Type::Nil ? Meta::Index : Meta::Skip;
        lua::pop(state); // the marker
    }
    lua::pop(state); // the metatable
    return seen.meta;
}

lua::State* Node::state() const { return m_state; }
int Node::index() const { return m_index; }
const void* Node::ptr() const { return lua::topointer(m_state, m_index); }

std::string Node::type() const {
    lua::getfield(m_state, m_index, "__type");
    std::string t{lua::tostring(m_state, -1)};
    lua::pop(m_state);
    return t;
}

lua::Type Node::pushRaw(const char* key) const { return pushRawRest(lua::rawgetfield(m_state, m_index, key), key); }
lua::Type Node::pushRaw(const lua::Key& key) const {
    return pushRawRest(lua::rawget(m_state, m_index, key), key.name().c_str());
}

lua::Type Node::pushRawRest(lua::Type t, const char* key) const {
    if (t != lua::Type::Nil || m_meta == Meta::Skip) return t;
    if (m_meta == Meta::Unknown) {
        MetaSeen seen;
        m_meta = classifyMeta(m_state, m_index, seen); // (the nil stays on top)
        if (m_meta == Meta::Skip) return t;
    }
    lua::pop(m_state);
    return lua::getfield(m_state, m_index, key); // the table's own metatable (a script's): its __index runs
}

lua::Type Node::push(const char* key) const {
    pushRaw(key);
    return resolveTop();
}
lua::Type Node::push(const lua::Key& key) const {
    pushRaw(key);
    return resolveTop();
}

lua::Type Node::resolveTop() const {
    if (lua::isfunction(m_state, -1)) {
        lua::pushvalue(m_state, m_index);
        const ElementScope scope{m_state, m_index, 1};
        if (!safeRead(m_state, scope.nargs(), 1)) lua::pushnil(m_state);
    } else if (isBind(m_state, -1)) {
        resolveBind(-1);
    }
    return lua::type(m_state, -1);
}

bool Node::has(const char* key) const {
    bool r = pushRaw(key) != lua::Type::Nil;
    lua::pop(m_state);
    return r;
}
bool Node::has(const lua::Key& key) const {
    bool r = pushRaw(key) != lua::Type::Nil;
    lua::pop(m_state);
    return r;
}

std::optional<double> Node::number(const char* key) const {
    push(key);
    return popNumber();
}
std::optional<double> Node::number(const lua::Key& key) const {
    push(key);
    return popNumber();
}

std::optional<double> Node::popNumber() const {
    std::optional<double> r;
    if (lua::type(m_state, -1) == lua::Type::Number || lua::isnumber(m_state, -1)) r = lua::tonumber(m_state, -1);
    lua::pop(m_state);
    return r;
}

double Node::number(const char* key, double def) const { return number(key).value_or(def); }
float Node::numf(const char* key, float def) const { return toFloat(number(key, static_cast<double>(def))); }
float Node::numf(const lua::Key& key, float def) const {
    return toFloat(number(key).value_or(static_cast<double>(def)));
}

bool Node::boolean(const char* key, bool def) const { return popBoolean(push(key), def); }
bool Node::boolean(const lua::Key& key, bool def) const { return popBoolean(push(key), def); }

bool Node::popBoolean(lua::Type t, bool def) const {
    bool r = t == lua::Type::Nil ? def : lua::toboolean(m_state, -1);
    lua::pop(m_state);
    return r;
}

std::string Node::string(const char* key, std::string_view def) const {
    lua::Type t = push(key);
    // Anything else converts like tostring(); a __tostring that raises is reported (toDisplayString).
    std::string r = t == lua::Type::Nil                                  ? std::string{def}
                    : (t == lua::Type::String || t == lua::Type::Number) ? std::string{lua::tostring(m_state, -1)}
                                                                         : toDisplayString(m_state, -1);
    lua::pop(m_state);
    return r;
}

void Node::set(const char* key, const Value& v) const {
    pushValue(m_state, v);
    setTop(key);
}

void Node::setTop(const char* key) const {
    const int value = lua::gettop(m_state);
    pushRaw(key);
    if (isBind(m_state, -1)) {
        pushRawField(m_state, -1, "t");
        if (lua::toboolean(m_state, -1)) {
            // t[k] = v may run a metamethod (a ui.state proxy's __newindex runs its watchers), so it runs protected.
            lua::pushcfunction(m_state, &bindSet);
            lua::insert(m_state, -2);
            pushRawField(m_state, -3, "k");
            lua::pushvalue(m_state, value);
            safeCall(m_state, 3, 0);
        } else {
            lua::pop(m_state);
            pushRawField(m_state, -1, "set");
            if (lua::isfunction(m_state, -1)) {
                lua::pushvalue(m_state, value);
                safeCall(m_state, 1, 0);
            }
        }
        lua::settop(m_state, value - 1);
        return;
    }
    const bool binding = lua::isfunction(m_state, -1);
    lua::pop(m_state);
    if (binding) {
        lua::pop(m_state); // the binding owns the value
        return;
    }
    lua::setfield(m_state, m_index, key); // pops the value
    noteChange();
}

bool Node::emit(const char* signal, std::initializer_list<Value> args) const {
    pushRaw(signal);
    if (!lua::isfunction(m_state, -1)) {
        lua::pop(m_state);
        return false;
    }
    lua::pushvalue(m_state, m_index);
    for (const auto& a : args)
        pushValue(m_state, a);
    const ElementScope scope{m_state, m_index, 1 + static_cast<int>(args.size())};
    return safeCall(m_state, scope.nargs(), 0);
}

std::optional<Color> Node::colorFromTable(lua::State* state, int idx) {
    idx = lua::absindex(state, idx);
    float c[4] = {0, 0, 0, 1};
    for (int i = 0; i < 4; ++i) {
        lua::rawgeti(state, idx, i + 1);
        const bool number = lua::isnumber(state, -1);
        if (number) c[i] = toFloat(lua::tonumber(state, -1));
        lua::pop(state);
        if (!number && i < 3) return std::nullopt; // r, g and b are required; alpha defaults to 1
    }
    // Clamped to 0..1 (the documented range): an infinity or NaN from a script never reaches the color math or ImGui.
    return clampColor(Color{c[0], c[1], c[2], c[3]});
}

void Node::resolveBind(int idx) const {
    int b = lua::absindex(m_state, idx);
    pushRawField(m_state, b, "t");
    if (lua::toboolean(m_state, -1)) {
        // t[k] may run an __index metamethod, so it runs protected (like Lua's resolve, any truthy t is a source).
        lua::pushcfunction(m_state, &bindGet);
        lua::insert(m_state, -2);
        pushRawField(m_state, b, "k");
        if (!safeRead(m_state, 2, 1)) lua::pushnil(m_state);
    } else {
        lua::pop(m_state);
        pushRawField(m_state, b, "get");
        if (!lua::isfunction(m_state, -1) || !safeRead(m_state, 0, 1)) {
            if (lua::gettop(m_state) > b) lua::settop(m_state, b);
            lua::pushnil(m_state);
        }
    }
    lua::remove(m_state, b);
}

} // namespace imlui::luaui
