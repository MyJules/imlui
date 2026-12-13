// TypeInfo: the type-erased description of a registered C++ type, filled in by TypeBuilder<T>
// (properties, signals, methods, raw properties, visual flag, factory) and used by TypeRegistry to bind it to Lua. The
// LuaLS types of the members (LuaTypes::Describe) and the docs of the type and its members are kept for the generated
// Lua definitions (imlui.types.lua_definitions).
export module imlui.types.type_info;

import std;

import lua;
import imlui.color;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.lua_types;

export namespace imlui {

/// How an element reads a raw property (TypeBuilder::rawProperty), which decides what a script may give it.
enum class RawRead {
    /// Through luaui::Node (Node::push, number(), string(), Frame::size, Frame::withElementProp): a plain value, a
    /// binding function or a `bind()`, like a declared property.
    Bindable,
    /// The field itself (Node::pushRaw, Frame::attachMenu, the Lua constructor): a function there is never called
    /// as a binding.
    ValueOnly,
};

class TypeInfo {
public:
    /// Result of assigning a Lua value to a property.
    enum class Assign { Unchanged, Changed, TypeMismatch };

    /// A property is data: the getter and setter TypeBuilder was given, kept as bytes (Callable), two small functions
    /// that call them on the right C++ type (getThunk, setThunk, one per element type and getter or setter type),
    /// and the operations on the value (pushFn, assignFn, ...), one per value type, shared by every property of that
    /// type on every element. TypeBuilder fills them in (imlui.types.type_builder); the rest of the library calls
    /// the member functions below.
    struct Property {
        /// A getter or setter as declared: a member function pointer (an overload's included) or a lambda without
        /// captures, copied in as bytes. Only the thunks TypeBuilder made for its type read it back.
        struct Callable {
            alignas(16) std::array<std::byte, 32> bytes{};
        };

        std::string name;
        /// What it is, for the Lua definitions (TypeBuilder::doc); "" when undocumented.
        std::string doc;
        /// `name` as a lua::Key: the sync reads the property's field through it. Set by addProperty().
        std::optional<lua::Key> key;
        /// "Type.name": what an exception thrown by the getter or setter is reported as. Set by addProperty().
        std::string where;
        std::string_view typeName; ///< LuaConvert<V>::name, for error messages
        /// luaTypeOf<V>, for the Lua definitions.
        LuaTypes::Describe luaType = nullptr;
        /// Why the value at `idx` doesn't convert, after assign() returned TypeMismatch (luaMismatch<V>: "number
        /// expected, got string", or with a path into the value "[2].x: number expected, got string"). Set for a
        /// writable property.
        std::string (*mismatch)(lua::State*, int) = nullptr;
        /// True when nil is a value of the property (std::optional): nil is then synced as std::nullopt.
        bool nullable = false;
        /// True when a Lua function is a value of the property (LuaFunction): the sync then passes a function field on
        /// as the value instead of calling it as a binding.
        bool takesFunction = false;
        /// True for a writable float, double or color property (optional or not), unless declared
        /// TypeBuilder::animatable(false): the element's `transition` may ease what the sync writes into it
        /// (imlui.types.transition). An optional one eases between two values; to or from unset, it jumps.
        bool animatable = false;
        /// The property's value type is a float or a double, or an optional one: what animatable(true) may apply to.
        bool numeric = false;
        /// The property's value type is a Color or std::optional<Color> (a theme role, a hex, a table): animatable
        /// too, channel by channel.
        bool color = false;

        /// The declared getter and setter (Callable), and the functions that call them on the element's type:
        /// typed per value type V (`const V* (*)(const Callable&, const ScriptObject&, std::optional<V>&)` and
        /// `void (*)(const Callable&, ScriptObject&, V&&)`), kept erased here. setThunk is null when read-only.
        Callable getter;
        Callable setter;
        void (*getThunk)() = nullptr;
        void (*setThunk)() = nullptr;
        /// The declared default (TypeBuilder::property(name, get, set, defaultValue)): a V. Null when there is none.
        std::shared_ptr<const void> declaredDefault;

        /// The value type's operations (see the member functions below for what each does).
        void (*pushFn)(lua::State*, const Property&, const ScriptObject&) = nullptr;
        Assign (*assignFn)(lua::State*, int, const Property&, ScriptObject&) = nullptr;
        std::optional<Color> (*heldColorFn)(const Property&, const ScriptObject&) = nullptr;
        std::shared_ptr<const void> (*captureFn)(const Property&, const ScriptObject&) = nullptr;
        Assign (*resetFn)(const void*, const Property&, ScriptObject&) = nullptr;

        /// Pushes the getter's value (nil when the getter throws, reported).
        void push(lua::State* s, const ScriptObject& o) const { pushFn(s, *this, o); }
        /// Whether the property has a setter: assign() may be called.
        [[nodiscard]] bool writable() const { return assignFn != nullptr; }
        /// Converts the value at `idx` and calls the setter if it differs from the getter's value. Writable only.
        Assign assign(lua::State* s, int idx, ScriptObject& o) const { return assignFn(s, idx, *this, o); }
        /// A color property's value on an object (nullopt: unset, or a getter that threw), exact: what the sync
        /// eases a color from (push() gives a hex string, rounded to 8 bits a channel). nullopt when not `color`.
        [[nodiscard]] std::optional<Color> heldColor(const ScriptObject& o) const {
            return heldColorFn ? heldColorFn(*this, o) : std::nullopt;
        }
        /// The value nil resets the property to, captured for an object right after its construction:
        /// the declared default, or else a copy of the getter's value. Null for read-only and nullable properties,
        /// and for value types that can't be copied (nil then keeps the current value).
        [[nodiscard]] std::shared_ptr<const void> captureDefault(const ScriptObject& o) const {
            return captureFn ? captureFn(*this, o) : nullptr;
        }
        /// Whether reset() may be called.
        [[nodiscard]] bool resettable() const { return resetFn != nullptr; }
        /// Sets the property to a value captured by captureDefault (the setter only runs when it differs).
        Assign reset(const void* value, ScriptObject& o) const { return resetFn(value, *this, o); }
    };

    /// Per-object defaults, one entry per property (nullptr where captureDefault is empty).
    using Defaults = std::vector<std::shared_ptr<const void>>;

    /// A method parameter or signal argument, for the Lua definitions: its name and luaTypeOf<A>.
    struct Param {
        std::string name;
        LuaTypes::Describe type = nullptr;
    };

    struct Method {
        std::string name;
        std::string doc; ///< for the Lua definitions; "" when undocumented
        /// Calls the method with the Lua arguments starting at `firstArg`. Returns the number of results
        /// pushed; raises a Lua error for a bad argument or a C++ exception.
        std::function<int(lua::State*, ScriptObject&, int firstArg)> call;
        /// For the Lua definitions: the parameters, and luaTypeOf<R> of the result (nullptr: none, `void`).
        std::vector<Param> params;
        LuaTypes::Describe result = nullptr;
        /// Whether a call from Lua syncs the element's properties first (TypeBuilder::unsynced() clears it).
        bool syncs = true;
    };

    struct Signal {
        std::string name;
        /// The arguments after `self`, when declared with types (TypeBuilder::signal<Args...>); for the Lua
        /// definitions only (emit() isn't checked against them). std::nullopt: not declared.
        std::optional<std::vector<Param>> args;
        std::string doc; ///< for the Lua definitions; "" when undocumented
    };

    /// A prop the element reads straight from its table (luaui::Node, Frame::size, Frame::withElementProp, the Lua
    /// constructor) rather than through a C++ property: declared (TypeBuilder::rawProperty) for the Lua definitions
    /// only. The registry never syncs, resets, pushes or assigns it.
    struct RawProperty {
        std::string name;
        std::string doc; ///< for the Lua definitions; "" when undocumented
        /// The LuaLS type of its values: luaTypeOf<V> (rawProperty<V>), else `luaTypeText`.
        LuaTypes::Describe luaType = nullptr;
        std::string luaTypeText; ///< an explicit LuaLS type expression (rawProperty(name, luaType))
        RawRead read = RawRead::Bindable;
    };

    /// How an element type's instances are made: in place, in memory the registry provides (inside the userdata that
    /// holds the instance, so building an element allocates once for both). `construct` default-constructs the type at
    /// `where`, `size` bytes aligned to `align`, and returns it as an Element (which may sit at an offset into it). The
    /// registry destroys it with std::destroy_at (its virtual destructor) and frees the memory itself.
    struct Factory {
        std::size_t size = 0;
        std::size_t align = 0;
        Element* (*construct)(void* where) = nullptr;

        explicit operator bool() const { return construct != nullptr; }
    };

    /// The Factory of T.
    template <class T>
        requires std::derived_from<T, Element> && std::default_initializable<T>
    static Factory factoryOf() {
        return {sizeof(T), alignof(T), [](void* where) -> Element* { return ::new (where) T(); }};
    }

    explicit TypeInfo(std::string name);

    [[nodiscard]] const std::string& name() const;

    /// What the type is, for the Lua definitions (TypeBuilder::doc); "" when undocumented.
    [[nodiscard]] const std::string& doc() const;
    void setDoc(std::string doc);
    /// Sets the doc of the declared property, raw property, method or signal `name`. Returns false when there is none.
    bool setMemberDoc(std::string_view name, std::string doc);

    [[nodiscard]] bool visual() const;
    void setVisual(bool visual);

    /// Whether an element of this type with no `width` fills the available width (like `width = "fill"`): its own
    /// default, declared with TypeBuilder::fillsWidth() / fillsWidthWhen(). Layouts that share space (Row) read it
    /// before rendering. `object` is the synced instance; it is only looked at when a predicate was declared.
    [[nodiscard]] bool fillsWidth(const ScriptObject* object) const;
    void setFillsWidth(bool fills);
    void setFillsWidthWhen(std::function<bool(const ScriptObject&)> predicate);

    /// The property a positional first value sets: `Gauge { 0.5 }` with defaultProperty "value".
    [[nodiscard]] const std::string& defaultProperty() const;
    void setDefaultProperty(std::string name);
    /// The index in properties() of the declared property defaultProperty() names; std::nullopt when there is none.
    [[nodiscard]] std::optional<std::size_t> defaultPropertyIndex() const;

    [[nodiscard]] const std::vector<Property>& properties() const;
    /// Whether a property is Property::animatable: the sync of such a type reads the element's `transition`.
    [[nodiscard]] bool hasAnimatableProperty() const;
    [[nodiscard]] const std::vector<Method>& methods() const;
    [[nodiscard]] const std::vector<std::string>& signals() const;
    /// The signals with their declared argument types, in declaration order (the same names as signals()).
    [[nodiscard]] const std::vector<Signal>& signalDeclarations() const;
    /// The raw properties, in declaration order: for the Lua definitions only (see RawProperty).
    [[nodiscard]] const std::vector<RawProperty>& rawProperties() const;
    /// Lookups by name: one hash lookup (the members are indexed as they are added).
    [[nodiscard]] const Property* findProperty(std::string_view name) const;
    [[nodiscard]] const Method* findMethod(std::string_view name) const;
    [[nodiscard]] bool hasSignal(std::string_view name) const;
    /// hasSignal("onClicked"), kept as a flag: the renderer leaves such a type's `onClicked` to it, and the type
    /// registry's pointer keys leave it out (asked for every rendered element).
    [[nodiscard]] bool declaresOnClicked() const { return m_declaresOnClicked; }
    /// Sets Method::syncs of method `name`. Returns false when there is none.
    bool setMethodSyncs(std::string_view name, bool syncs);
    /// Sets Property::animatable of property `name`. Returns false when there is none, or it is true for a property
    /// that can't animate (not a writable float, double or color).
    bool setAnimatable(std::string_view name, bool animatable);

    /// Adds a member. A name may only be used once across properties, methods and signals.
    void addProperty(Property property);
    void addMethod(Method method);
    void addSignal(std::string name, std::optional<std::vector<Param>> args = std::nullopt);
    void addRawProperty(RawProperty property);

    /// Element types have a factory; singleton types don't.
    [[nodiscard]] const Factory& factory() const;
    void setFactory(Factory factory);

    /// For a singleton that is a value (a type with a LuaConvert, e.g. a ListModel): the LuaLS type of its global, for
    /// the Lua definitions. nullptr: an object with members (the usual singleton).
    [[nodiscard]] LuaTypes::Describe valueType() const;
    void setValueType(LuaTypes::Describe type);

    /// Captures the nil-reset values of every property from `object`, just constructed.
    [[nodiscard]] Defaults captureDefaults(const ScriptObject& object) const;
    /// The nil-reset values of the type's elements: captured (captureDefaults) from `first`, the first instance
    /// constructed, and shared by every instance after it. A property's default is its value right after
    /// construction, which member initializers and a constructor's assignments make the same for every instance;
    /// one capture per instance cost an allocation per property for every element built. Main thread only.
    [[nodiscard]] std::shared_ptr<const Defaults> sharedDefaults(const ScriptObject& first) const;

private:
    /// What a name is: an entry of m_members.
    struct Member {
        enum class Kind : std::uint8_t { Property, Method, Signal, RawProperty };
        Kind kind;
        std::size_t index; ///< into the vector of its kind
    };
    /// Hashes std::string and std::string_view alike, so a lookup by a view builds no string.
    struct NameHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view name) const { return std::hash<std::string_view>{}(name); }
    };

    /// Adds `name` to m_members; throws std::invalid_argument when it is taken.
    void addMember(const std::string& name, Member::Kind kind, std::size_t index);
    [[nodiscard]] const Member* findMember(std::string_view name) const;
    /// Updates m_defaultIndex from m_defaultProperty.
    void resolveDefaultProperty();

    std::string m_name;
    std::string m_doc;
    bool m_visual = true;
    bool m_fillsWidth = false;
    std::function<bool(const ScriptObject&)> m_fillsWidthWhen;
    std::string m_defaultProperty;
    bool m_animatable = false; ///< hasAnimatableProperty()
    bool m_declaresOnClicked = false; ///< declaresOnClicked()
    std::vector<Property> m_properties;
    std::vector<Method> m_methods;
    std::vector<std::string> m_signals;
    std::vector<Signal> m_signalDeclarations;
    std::vector<RawProperty> m_rawProperties;
    /// Every member by name: what findProperty(), findMethod() and hasSignal() look up.
    std::unordered_map<std::string, Member, NameHash, std::equal_to<>> m_members;
    std::optional<std::size_t> m_defaultIndex; ///< defaultPropertyIndex()
    Factory m_factory;
    mutable std::shared_ptr<const Defaults> m_sharedDefaults; ///< sharedDefaults(), once captured
    LuaTypes::Describe m_valueType = nullptr;
};

} // namespace imlui

module :private;

namespace imlui {

TypeInfo::TypeInfo(std::string name) : m_name{std::move(name)} {}

const std::string& TypeInfo::name() const { return m_name; }

const std::string& TypeInfo::doc() const { return m_doc; }
void TypeInfo::setDoc(std::string doc) { m_doc = std::move(doc); }

bool TypeInfo::setMemberDoc(std::string_view name, std::string doc) {
    std::string* target = nullptr;
    for (auto& p : m_properties)
        if (p.name == name) target = &p.doc;
    for (auto& m : m_methods)
        if (m.name == name) target = &m.doc;
    for (auto& s : m_signalDeclarations)
        if (s.name == name) target = &s.doc;
    for (auto& r : m_rawProperties)
        if (r.name == name) target = &r.doc;
    if (!target) return false;
    *target = std::move(doc);
    return true;
}

bool TypeInfo::visual() const { return m_visual; }
void TypeInfo::setVisual(bool visual) { m_visual = visual; }

bool TypeInfo::fillsWidth(const ScriptObject* object) const {
    if (m_fillsWidthWhen) return object && m_fillsWidthWhen(*object);
    return m_fillsWidth;
}
void TypeInfo::setFillsWidth(bool fills) {
    m_fillsWidth = fills;
    m_fillsWidthWhen = nullptr;
}
void TypeInfo::setFillsWidthWhen(std::function<bool(const ScriptObject&)> predicate) {
    m_fillsWidthWhen = std::move(predicate);
}

const std::string& TypeInfo::defaultProperty() const { return m_defaultProperty; }
void TypeInfo::setDefaultProperty(std::string name) {
    m_defaultProperty = std::move(name);
    resolveDefaultProperty();
}
std::optional<std::size_t> TypeInfo::defaultPropertyIndex() const { return m_defaultIndex; }

void TypeInfo::resolveDefaultProperty() {
    const Property* p = findProperty(m_defaultProperty);
    m_defaultIndex = p ? std::optional{static_cast<std::size_t>(p - m_properties.data())} : std::nullopt;
}

const std::vector<TypeInfo::Property>& TypeInfo::properties() const { return m_properties; }
bool TypeInfo::hasAnimatableProperty() const { return m_animatable; }
const std::vector<TypeInfo::Method>& TypeInfo::methods() const { return m_methods; }
const std::vector<std::string>& TypeInfo::signals() const { return m_signals; }
const std::vector<TypeInfo::Signal>& TypeInfo::signalDeclarations() const { return m_signalDeclarations; }
const std::vector<TypeInfo::RawProperty>& TypeInfo::rawProperties() const { return m_rawProperties; }

const TypeInfo::Member* TypeInfo::findMember(std::string_view name) const {
    const auto it = m_members.find(name);
    return it == m_members.end() ? nullptr : &it->second;
}

const TypeInfo::Property* TypeInfo::findProperty(std::string_view name) const {
    const Member* m = findMember(name);
    return m && m->kind == Member::Kind::Property ? &m_properties[m->index] : nullptr;
}

const TypeInfo::Method* TypeInfo::findMethod(std::string_view name) const {
    const Member* m = findMember(name);
    return m && m->kind == Member::Kind::Method ? &m_methods[m->index] : nullptr;
}

bool TypeInfo::hasSignal(std::string_view name) const {
    const Member* m = findMember(name);
    return m && m->kind == Member::Kind::Signal;
}

bool TypeInfo::setMethodSyncs(std::string_view name, bool syncs) {
    const Member* m = findMember(name);
    if (!m || m->kind != Member::Kind::Method) return false;
    m_methods[m->index].syncs = syncs;
    return true;
}

bool TypeInfo::setAnimatable(std::string_view name, bool animatable) {
    const Member* m = findMember(name);
    if (!m || m->kind != Member::Kind::Property) return false;
    Property& p = m_properties[m->index];
    if (animatable && !((p.numeric || p.color) && p.writable())) return false;
    p.animatable = animatable;
    m_animatable = std::ranges::any_of(m_properties, &Property::animatable);
    return true;
}

void TypeInfo::addMember(const std::string& name, Member::Kind kind, std::size_t index) {
    // A clash would make one member unreachable (methods are looked up through the element table's
    // metatable, so a method named like a property would be read as that property's binding).
    if (!m_members.try_emplace(name, Member{.kind = kind, .index = index}).second)
        throw std::invalid_argument{m_name + ": member '" + name + "' is declared twice"};
}

void TypeInfo::addProperty(Property property) {
    addMember(property.name, Member::Kind::Property, m_properties.size());
    property.key.emplace(property.name);
    property.where = m_name + "." + property.name;
    m_animatable = m_animatable || property.animatable;
    m_properties.push_back(std::move(property));
    if (m_properties.back().name == m_defaultProperty) resolveDefaultProperty();
}

void TypeInfo::addMethod(Method method) {
    addMember(method.name, Member::Kind::Method, m_methods.size());
    m_methods.push_back(std::move(method));
}

void TypeInfo::addSignal(std::string name, std::optional<std::vector<Param>> args) {
    addMember(name, Member::Kind::Signal, m_signals.size());
    m_declaresOnClicked = m_declaresOnClicked || name == "onClicked";
    m_signals.push_back(name);
    m_signalDeclarations.push_back({.name = std::move(name), .args = std::move(args), .doc = {}});
}

void TypeInfo::addRawProperty(RawProperty property) {
    addMember(property.name, Member::Kind::RawProperty, m_rawProperties.size());
    m_rawProperties.push_back(std::move(property));
}

const TypeInfo::Factory& TypeInfo::factory() const { return m_factory; }
void TypeInfo::setFactory(Factory factory) { m_factory = factory; }

LuaTypes::Describe TypeInfo::valueType() const { return m_valueType; }
void TypeInfo::setValueType(LuaTypes::Describe type) { m_valueType = type; }

TypeInfo::Defaults TypeInfo::captureDefaults(const ScriptObject& object) const {
    Defaults out;
    out.reserve(m_properties.size());
    for (const auto& p : m_properties)
        out.push_back(p.captureDefault(object));
    return out;
}

std::shared_ptr<const TypeInfo::Defaults> TypeInfo::sharedDefaults(const ScriptObject& first) const {
    if (!m_sharedDefaults) m_sharedDefaults = std::make_shared<const Defaults>(captureDefaults(first));
    return m_sharedDefaults;
}

} // namespace imlui
