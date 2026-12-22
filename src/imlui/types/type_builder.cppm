// TypeBuilder<T>: declares what a C++ type exposes to Lua, from its static `declare()`:
//
//   static void declare(imlui::TypeBuilder<Gauge>& type) {
//       type.doc("A gauge needle.")                               // first: the type's doc
//           .property("value", &Gauge::value, &Gauge::setValue)   // read/write; nil resets to the initial value
//           .doc("The needle's position.")                        // the doc of the member declared right before
//           .property("max", &Gauge::max, &Gauge::setMax, 1.0)     // read/write; nil resets to 1.0
//           .property("peak", &Gauge::peak)                       // read-only
//           .signal("onPeak")                                    // or typed: .signal<double>("onPeak", {"value"})
//           .method("reset", &Gauge::reset)
//           .method("setRange", &Gauge::setRange, {"min", "max"}) // parameter names for the Lua definitions
//           .rawProperty<double>("size");                       // read from the table by render(): definitions only
//   }
//
// The docs are for the Lua definitions (the editor's hover text): Markdown, several lines allowed.
//
// Getters are anything std::invoke can call with a `const T&` (usually `V (T::*)() const`), setters
// anything it can call with `(T&, V)`; both are kept as bytes, so a member function pointer or a lambda without
// captures. V must have a LuaConvert<V> specialization. Methods are member
// function pointers; their arguments and result convert through LuaConvert as well. Pick one of an
// overloaded set with imlui::overload<Args...>(&T::fn) (imlui.types.overload).
//
// A template, so it lives in the interface (CODE_STYLE).
export module imlui.types.type_builder;

import std;

import lua;
import imlui.color;
import imlui.lua.errors;
import imlui.types.lua_convert;
import imlui.types.lua_types;
import imlui.types.results;
import imlui.types.script_object;
import imlui.types.type_info;

namespace imlui::detail {

template <class F>
struct MethodTraits;

/// Whether R is a Results<Ts...>: a method's several Lua results.
template <class R>
inline constexpr bool isResults = false;
template <class... Ts>
inline constexpr bool isResults<Results<Ts...>> = true;

/// Pushes each of `r`'s values; returns how many.
template <class... Ts>
int pushResults(lua::State* s, const Results<Ts...>& r) {
    std::apply([&](const Ts&... v) { (LuaConvert<Ts>::push(s, v), ...); }, r.values);
    return static_cast<int>(sizeof...(Ts));
}

/// The Lua definitions' type of a method's results: one type, or a Results' list of them ("boolean, string?").
template <class R>
std::string resultsType(LuaTypes& types) {
    if constexpr (isResults<R>) {
        return []<class... Ts>(LuaTypes& t, Results<Ts...>*) {
            std::string out;
            ((out += (out.empty() ? "" : ", ") + LuaTypes::grouped(luaTypeOf<Ts>(t))), ...);
            return out;
        }(types, static_cast<R*>(nullptr));
    } else {
        return luaTypeOf<R>(types);
    }
}

template <class C, class R, class... A>
struct MethodTraits<R (C::*)(A...)> {
    using Result = R;
    using Args = std::tuple<std::decay_t<A>...>;
};
template <class C, class R, class... A>
struct MethodTraits<R (C::*)(A...) const> : MethodTraits<R (C::*)(A...)> {};
template <class C, class R, class... A>
struct MethodTraits<R (C::*)(A...) noexcept> : MethodTraits<R (C::*)(A...)> {};
template <class C, class R, class... A>
struct MethodTraits<R (C::*)(A...) const noexcept> : MethodTraits<R (C::*)(A...)> {};

/// The parameters of a method or signal with argument types `A...`, named `names` (`argN` where left out).
template <class... A>
std::vector<TypeInfo::Param> params(const std::string& where, const std::vector<std::string>& names) {
    if (!names.empty() && names.size() != sizeof...(A))
        throw std::invalid_argument{where + ": " + std::to_string(names.size()) + " parameter names for " +
                                    std::to_string(sizeof...(A)) + " parameters"};
    std::vector<TypeInfo::Param> out;
    [[maybe_unused]] std::size_t i = 0;
    ((out.push_back({names.empty() ? "arg" + std::to_string(i + 1) : names[i], luaTypeDescriber<A>()}), ++i), ...);
    return out;
}

template <class... A>
std::vector<TypeInfo::Param> tupleParams(const std::string& where, const std::vector<std::string>& names,
                                         std::tuple<A...>*) {
    return params<A...>(where, names);
}

template <class V>
inline constexpr bool isOptional = false;
template <class V>
inline constexpr bool isOptional<std::optional<V>> = true;

/// Raises "bad argument #2 to 'Gauge:setRange' (number expected, got string)", or with the path to what failed inside
/// the value: "bad argument #1 to 'lab:crunch' (CrunchOptions.method: 'trial'|'wheel' expected, got string "fast")".
template <class A>
[[noreturn]] void argError(lua::State* s, const std::string& where, int arg, int idx) {
    std::string msg = "bad argument #" + std::to_string(arg) + " to '" + where + "' (";
    msg += luaMismatchOf(LuaConvert<A>::name, luaMismatch<A>(s, idx));
    msg += ")";
    lua::error(s, msg);
}

/// Argument `arg` (at `idx`) read as an A; raises argError when it doesn't convert. Never returns nullopt.
template <class A>
std::optional<A> argument(lua::State* s, const std::string& where, int arg, int idx) {
    std::optional<A> v = luaTryGet<A>(s, idx);
    if (!v) argError<A>(s, where, arg, idx);
    return v;
}

template <class T, class Fn, class... A, std::size_t... I>
int invokeMethod(const Fn& fn, T& self, lua::State* s, int first, [[maybe_unused]] const std::string& where,
                 std::tuple<A...>*, std::index_sequence<I...>) {
    // Each argument is checked and read in one pass (luaTryGet), in order (braced initialization): the first one that
    // doesn't convert raises.
    std::tuple<std::optional<A>...> args{
        argument<A>(s, where, static_cast<int>(I) + 1, first + static_cast<int>(I))...};
    using R = typename MethodTraits<Fn>::Result;
    if constexpr (std::is_void_v<R>) {
        std::invoke(fn, self, std::move(*std::get<I>(args))...);
        return 0;
    } else if constexpr (isResults<std::remove_cvref_t<R>>) {
        return pushResults(s, std::invoke(fn, self, std::move(*std::get<I>(args))...));
    } else {
        LuaConvert<std::remove_cvref_t<R>>::push(s, std::invoke(fn, self, std::move(*std::get<I>(args))...));
        return 1;
    }
}

/// Runs `f()` and returns its result; a C++ exception is reported as a script error ("where: what") and
/// `fallback` returned instead: a property hook that throws doesn't stop the property sync of the other properties.
/// A Lua error (lua::Raised, e.g. out of memory while pushing a value) passes through.
template <class R, class F>
R guarded(const std::string& where, R fallback, const F& f) {
    try {
        return f();
    } catch (const lua::Raised&) {
        throw;
    } catch (const std::exception& e) {
        luaui::reportError(where + ": " + e.what());
    } catch (...) {
        luaui::reportError(where + ": unknown exception");
    }
    return fallback;
}

// A property's operations on its value, one instantiation per value type V shared by every property of that type
// (TypeInfo::Property): only the thunks that call the getter and setter depend on the element's type.

using Callable = TypeInfo::Property::Callable;
/// TypeInfo::Property::getThunk, typed: the getter's value on `o`, by address where the getter returns a reference,
/// else put in `tmp`.
template <class V>
using GetThunk = const V* (*)(const Callable&, const ScriptObject&, std::optional<V>&);
/// TypeInfo::Property::setThunk, typed: calls the setter with `v`.
template <class V>
using SetThunk = void (*)(const Callable&, ScriptObject&, V&&);

template <class V>
const V& propertyValue(const TypeInfo::Property& p, const ScriptObject& o, std::optional<V>& tmp) {
    return *reinterpret_cast<GetThunk<V>>(p.getThunk)(p.getter, o, tmp);
}

/// Calls the setter with `v` unless the getter already returns it.
template <class V>
TypeInfo::Assign storeProperty(const TypeInfo::Property& p, ScriptObject& o, V v) {
    if constexpr (std::equality_comparable<V>) {
        std::optional<V> tmp;
        if (propertyValue<V>(p, std::as_const(o), tmp) == v) return TypeInfo::Assign::Unchanged;
    }
    reinterpret_cast<SetThunk<V>>(p.setThunk)(p.setter, o, std::move(v));
    return TypeInfo::Assign::Changed;
}

template <class V>
void pushProperty(lua::State* s, const TypeInfo::Property& p, const ScriptObject& o) {
    const int top = lua::gettop(s);
    const bool pushed = guarded(p.where, false, [&] {
        std::optional<V> tmp;
        LuaConvert<V>::push(s, propertyValue<V>(p, o, tmp));
        return true;
    });
    if (!pushed) { // a getter that threw reads as nil
        lua::settop(s, top);
        lua::pushnil(s);
    }
}

template <class V>
TypeInfo::Assign assignProperty(lua::State* s, int idx, const TypeInfo::Property& p, ScriptObject& o) {
    return guarded(p.where, TypeInfo::Assign::Unchanged, [&] {
        // Compared in place first (LuaConvert<V>::equals): an unchanged value, a table property synced every frame,
        // isn't converted (and allocated) again only to compare equal. The compare still reads every element: a Lua
        // table can be changed in place (`t[i] = v`, table.insert, a nested table) by code no count sees (a binding,
        // a host's own call), so neither the table's identity nor luaui::changes() says it is unchanged.
        if constexpr (LuaComparable<V>) {
            std::optional<V> tmp;
            if (LuaConvert<V>::equals(s, idx, propertyValue<V>(p, std::as_const(o), tmp)))
                return TypeInfo::Assign::Unchanged;
        }
        // Then checked and read in one pass (luaTryGet): a changed table isn't walked twice more.
        std::optional<V> v = luaTryGet<V>(s, idx);
        if (!v) return TypeInfo::Assign::TypeMismatch;
        return storeProperty<V>(p, o, std::move(*v));
    });
}

template <class V>
std::optional<Color> heldPropertyColor(const TypeInfo::Property& p, const ScriptObject& o) {
    return guarded(p.where, std::optional<Color>{}, [&]() -> std::optional<Color> {
        std::optional<V> tmp;
        return propertyValue<V>(p, o, tmp);
    });
}

template <class V>
std::shared_ptr<const void> capturePropertyDefault(const TypeInfo::Property& p, const ScriptObject& o) {
    if (p.declaredDefault) return p.declaredDefault;
    return guarded(p.where, std::shared_ptr<const void>{}, [&]() -> std::shared_ptr<const void> {
        std::optional<V> tmp;
        return std::make_shared<const V>(propertyValue<V>(p, o, tmp));
    });
}

template <class V>
TypeInfo::Assign resetProperty(const void* value, const TypeInfo::Property& p, ScriptObject& o) {
    return guarded(p.where, TypeInfo::Assign::Unchanged,
                   [&] { return storeProperty<V>(p, o, V(*static_cast<const V*>(value))); });
}

/// Fills in what a read-only property of type V has.
template <class V>
void readableProperty(TypeInfo::Property& p) {
    static_assert(LuaPushable<V>, "a property type needs a LuaConvert<V> specialization");
    p.typeName = LuaConvert<V>::name;
    p.luaType = luaTypeDescriber<V>();
    p.pushFn = &pushProperty<V>;
}

/// Fills in what a read/write property of type V has.
template <class V>
void writableProperty(TypeInfo::Property& p) {
    static_assert(LuaReadable<V>, "a writable property needs a LuaConvert<V> with check() and get()");
    readableProperty<V>(p);
    p.nullable = isOptional<V>;
    p.mismatch = &luaMismatch<V>;
    p.takesFunction = takesLuaFunction<V>();
    p.numeric = std::is_same_v<V, float> || std::is_same_v<V, double> || std::is_same_v<V, std::optional<float>> ||
                std::is_same_v<V, std::optional<double>>;
    p.color = std::is_same_v<V, Color> || std::is_same_v<V, std::optional<Color>>;
    p.animatable = p.numeric || p.color;
    p.assignFn = &assignProperty<V>;
    if constexpr (std::is_same_v<V, Color> || std::is_same_v<V, std::optional<Color>>)
        p.heldColorFn = &heldPropertyColor<V>;
    if constexpr (!isOptional<V> && std::copy_constructible<V>) {
        p.captureFn = &capturePropertyDefault<V>;
        p.resetFn = &resetProperty<V>;
    }
}

} // namespace imlui::detail

export namespace imlui {

/// T derives from ScriptObject. (Checked in the constructor: T is still incomplete where `declare` names
/// TypeBuilder<T> inside its own class.)
template <class T>
class TypeBuilder {
public:
    explicit TypeBuilder(TypeInfo& info) : m_info{info} {
        static_assert(std::derived_from<T, ScriptObject>, "TypeBuilder<T>: T must derive from imlui::ScriptObject");
    }

    /// Documents (for the Lua definitions: Markdown, several lines allowed) the property, raw property, signal or
    /// method declared by the call right before, or the type itself when it is the first call in declare():
    /// `type.doc("A gauge.").property("value", ...).doc("The needle's position.")`. Anything else throws
    /// std::invalid_argument at registration: a second doc() for the same thing, or one after a call that declares
    /// no member (extends, defaultProperty, nonVisual, fillsWidth, ...). "" leaves it undocumented.
    TypeBuilder& doc(std::string text) {
        switch (m_docTarget) {
        case DocTarget::Type:
            // A base's declare() run by extends<Base>() documents the base, not this type.
            if (!m_inherited) m_info.setDoc(std::move(text));
            break;
        case DocTarget::Member:
            m_info.setMemberDoc(m_lastMember, std::move(text));
            break;
        case DocTarget::None:
            throw std::invalid_argument{m_info.name() +
                                        ": doc() documents the member declared right before it (or the type, as the "
                                        "first call in declare())"};
        }
        m_docTarget = DocTarget::None;
        return *this;
    }

    /// Documents member `name`, declared earlier, replacing its doc: for a member a subclass inherits through
    /// extends<Base>() (`type.extends<TextField>().docMember("text", "...")`). Throws std::invalid_argument when there
    /// is no such property, raw property, signal or method.
    TypeBuilder& docMember(std::string_view name, std::string text) {
        if (!m_info.setMemberDoc(name, std::move(text)))
            throw std::invalid_argument{m_info.name() + ": docMember(\"" + std::string{name} + "\"): no such member"};
        m_docTarget = DocTarget::None;
        return *this;
    }

    /// A read/write property. The setter is called (by the property sync, or `obj.name = v` on a
    /// singleton) only when the converted value differs from the getter's. A nil value resets the property
    /// to its default: the getter's value right after the object was constructed (std::optional properties:
    /// nil is std::nullopt).
    template <class Getter, class Setter>
    TypeBuilder& property(std::string name, Getter getter, Setter setter) {
        add(readWrite(std::move(name), getter, setter));
        return *this;
    }

    /// A read/write property whose nil value resets it to `defaultValue` (instead of the getter's value
    /// after construction): `.property("interval", &Timer::interval, &Timer::setInterval, 1000.0)`.
    template <class Getter, class Setter, class D>
    TypeBuilder& property(std::string name, Getter getter, Setter setter, D&& defaultValue) {
        using V = ValueOf<Getter>;
        static_assert(!detail::isOptional<V>, "nil is std::nullopt for an optional property; it takes no default");
        static_assert(std::copy_constructible<V>, "a property default must be copyable");
        static_assert(std::constructible_from<V, D&&>, "the default must convert to the property's type");
        TypeInfo::Property p = readWrite(std::move(name), getter, setter);
        p.declaredDefault = std::make_shared<const V>(std::forward<D>(defaultValue));
        add(std::move(p));
        return *this;
    }

    /// A read-only property: readable from Lua (singletons, notify write-back), never synced.
    template <class Getter>
    TypeBuilder& property(std::string name, Getter getter) {
        add(readOnly(std::move(name), getter));
        return *this;
    }

    /// Declares a raw property: a prop the element reads straight from its table while rendering (Frame::size,
    /// Frame::node(), Frame::withElementProp, Frame::attachMenu) or that the Lua constructor reads, instead of through
    /// a C++ property. It is for the Lua definitions only (the editor completes, checks and documents it, in
    /// `<Name>Props` and `<Name>`): never synced, no setter or getter, no change signal. `V`'s LuaConvert gives its
    /// type (luaTypeOf<V>): `.rawProperty<double>("size")`, `.rawProperty<std::optional<double>>("spacing")`. `read`
    /// says whether the element reads it through luaui::Node (a value, a binding or a bind(): RawRead::Bindable) or
    /// takes the field itself (RawRead::ValueOnly).
    template <class V>
    TypeBuilder& rawProperty(std::string name, RawRead read = RawRead::Bindable) {
        return raw(
            {.name = std::move(name), .doc = {}, .luaType = luaTypeDescriber<V>(), .luaTypeText = {}, .read = read});
    }

    /// The same with an explicit LuaLS type expression, for values no C++ type describes (an element, a table read
    /// lazily): `.rawProperty("menu", "Element|false", RawRead::ValueOnly)`, `.rawProperty("rows", "any[][]")`.
    TypeBuilder& rawProperty(std::string name, std::string luaType, RawRead read = RawRead::Bindable) {
        return raw(
            {.name = std::move(name), .doc = {}, .luaType = nullptr, .luaTypeText = std::move(luaType), .read = read});
    }

    /// Declares a signal (an `on*` handler name), emitted with ScriptObject::emit(name, args...). Its arguments are
    /// unknown to the Lua definitions (`fun(self, ...: any)`).
    TypeBuilder& signal(std::string name) {
        declared(name);
        m_info.addSignal(std::move(name));
        return *this;
    }

    /// A signal emitted with arguments of types `Args...` (after `self`), named `argNames` (or arg1, arg2, ...) in the
    /// Lua definitions: `.signal<double>("onPeak", {"value"})`. The types only document: emit() isn't checked against
    /// them. `signal<>("onReset")` declares one without arguments.
    template <class... Args>
    TypeBuilder& signal(std::string name, std::vector<std::string> argNames = {}) {
        auto args = detail::params<std::remove_cvref_t<Args>...>(m_info.name() + "." + name, argNames);
        declared(name);
        m_info.addSignal(std::move(name), std::move(args));
        return *this;
    }

    /// A method callable from Lua as `element:name(args...)` (or `singleton:name(...)`). `paramNames` names its
    /// parameters in the Lua definitions (arg1, arg2, ... where left out; else one name per parameter).
    template <class Fn>
        requires std::is_member_function_pointer_v<Fn>
    TypeBuilder& method(std::string name, Fn fn, std::vector<std::string> paramNames = {}) {
        using Args = typename detail::MethodTraits<Fn>::Args;
        using R = std::remove_cvref_t<typename detail::MethodTraits<Fn>::Result>;
        std::string where = m_info.name() + ":" + name;
        TypeInfo::Method m;
        m.name = std::move(name);
        m.params = detail::tupleParams(where, paramNames, static_cast<Args*>(nullptr));
        if constexpr (!std::is_void_v<R>) m.result = [](LuaTypes& types) { return detail::resultsType<R>(types); };
        // A C++ exception becomes the Lua error "Gauge:reset: what".
        m.call = [fn, where](lua::State* s, ScriptObject& o, int first) -> int {
            return luaui::catchCxx(
                s,
                [&] {
                    return detail::invokeMethod(fn, static_cast<T&>(o), s, first, where, static_cast<Args*>(nullptr),
                                                std::make_index_sequence<std::tuple_size_v<Args>>{});
                },
                where);
        };
        declared(m.name);
        m_info.addMethod(std::move(m));
        m_lastIsMethod = true;
        return *this;
    }

    /// The method declared last (right before, or before its doc()) runs without syncing the element's properties
    /// first. A call from a handler or a script otherwise syncs the element, since its bindings may read what that
    /// Lua code just changed: for a method that only feeds the element data and reads none of its properties
    /// (`plot:append(x)` in a loop of thousands), that sync is wasted. An element never synced yet is synced anyway
    /// (componentComplete() comes first). Singletons are never synced. Throws std::invalid_argument when the member
    /// declared last isn't a method.
    TypeBuilder& unsynced() {
        if (!m_lastIsMethod)
            throw std::invalid_argument{m_info.name() + ": unsynced() follows the method() it applies to"};
        m_info.setMethodSyncs(m_lastMember, false);
        return *this;
    }

    /// Whether the property declared last (right before, or before its doc()) may be eased by the element's
    /// `transition` (imlui.types.transition). A writable float, double or color property, or an optional one, is by
    /// default; `.animatable(false)` opts out one where an in-between value means nothing or does harm: an index, a
    /// step, a count, an interval, a range's ends. `default` then skips it, and an entry naming it is reported. Throws
    /// std::invalid_argument when the member declared last isn't a property, or for `true` on one that isn't a
    /// writable float, double or color.
    TypeBuilder& animatable(bool animatable) {
        if (m_lastIsMethod || m_lastMember.empty() || !m_info.findProperty(m_lastMember) ||
            !m_info.setAnimatable(m_lastMember, animatable))
            throw std::invalid_argument{m_info.name() + ": animatable(" + (animatable ? "true" : "false") +
                                        ") follows the property() it applies to (a writable float, double or "
                                        "color for true)"};
        return *this;
    }

    /// Declares the members of base class `Base` (its `declare(TypeBuilder<Base>&)`) on this type, for a
    /// subclass that extends its base: `TextArea::declare` calls `type.extends<TextField>()`, then adds its
    /// own members. They keep the base's docs (docMember() replaces one); the base's type doc isn't this type's
    /// (document the subclass with doc() before extends()). `declareBase` declares them in place of `Base::declare`,
    /// for a subclass that takes only some of the base's members (TextArea: the members of TextField's
    /// `declareShared`, not its single-line ones).
    template <class Base>
        requires(std::derived_from<T, Base> && !std::same_as<T, Base>)
    TypeBuilder& extends(void (*declareBase)(TypeBuilder<Base>&) = &Base::declare) {
        TypeBuilder<Base> base{m_info, typename TypeBuilder<Base>::Inherited{}};
        declareBase(base);
        m_docTarget = DocTarget::None;
        m_lastIsMethod = false;
        return *this;
    }

    /// The element takes no layout space (like Timer or Dialog).
    TypeBuilder& nonVisual() {
        m_info.setVisual(false);
        m_docTarget = DocTarget::None;
        return *this;
    }

    /// An unset `width` fills the available width (the element's own default, like `width = "fill"`). A Row gives such a
    /// child a share of its free width instead of letting it run to the row's edge.
    TypeBuilder& fillsWidth() {
        m_info.setFillsWidth(true);
        m_docTarget = DocTarget::None;
        return *this;
    }

    /// The same, decided per element by `predicate(const T&)` on its synced instance: `.fillsWidthWhen(&Text::wrap)`
    /// (wrapping text takes a share of a Row).
    template <class Predicate>
        requires std::is_invocable_r_v<bool, const Predicate&, const T&>
    TypeBuilder& fillsWidthWhen(Predicate predicate) {
        m_info.setFillsWidthWhen([predicate](const ScriptObject& o) {
            return static_cast<bool>(std::invoke(predicate, static_cast<const T&>(o)));
        });
        m_docTarget = DocTarget::None;
        return *this;
    }

    /// The property set by a positional first value that isn't a child: `Gauge { 0.5 }`.
    TypeBuilder& defaultProperty(std::string name) {
        m_info.setDefaultProperty(std::move(name));
        m_docTarget = DocTarget::None;
        return *this;
    }

    [[nodiscard]] TypeInfo& info() { return m_info; }

private:
    template <class>
    friend class TypeBuilder; // extends<Base>() makes an inherited TypeBuilder<Base>

    /// What doc() documents: the type (nothing declared yet), the member declared last, or nothing (it throws).
    enum class DocTarget { Type, Member, None };

    struct Inherited {};
    /// The builder extends<>() runs a base's declare() with: its type doc isn't the subclass's.
    TypeBuilder(TypeInfo& info, Inherited) : TypeBuilder{info} { m_inherited = true; }

    /// Member `name` was declared: a doc() right after documents it.
    void declared(const std::string& name) {
        m_lastMember = name;
        m_docTarget = DocTarget::Member;
        m_lastIsMethod = false;
    }

    TypeBuilder& raw(TypeInfo::RawProperty p) {
        if (p.luaTypeText.empty() && !p.luaType)
            throw std::invalid_argument{m_info.name() + ".rawProperty(\"" + p.name + "\"): no Lua type"};
        declared(p.name);
        m_info.addRawProperty(std::move(p));
        return *this;
    }

    template <class Getter>
    using ValueOf = std::remove_cvref_t<std::invoke_result_t<const Getter&, const T&>>;

    // A property is data (TypeInfo::Property): the getter and setter as bytes, the two thunks below, which are all
    // that depends on T, and the operations of its value type (detail::readableProperty, writableProperty), shared by
    // every element.

    /// `f` (a member function pointer, or a lambda without captures) as the bytes a property keeps.
    template <class F>
    static detail::Callable callable(const F& f) {
        static_assert(std::is_trivially_copyable_v<F> && sizeof(F) <= sizeof(detail::Callable::bytes) &&
                          alignof(F) <= alignof(detail::Callable),
                      "a property's getter or setter is a member function pointer or a lambda without captures");
        detail::Callable c;
        std::construct_at(reinterpret_cast<F*>(c.bytes.data()), f);
        return c;
    }

    template <class F>
    static const F& stored(const detail::Callable& c) {
        return *std::launder(reinterpret_cast<const F*>(c.bytes.data()));
    }

    /// detail::GetThunk<ValueOf<Getter>> for this type.
    template <class Getter>
    static const ValueOf<Getter>* getThunk(const detail::Callable& c, const ScriptObject& o,
                                           std::optional<ValueOf<Getter>>& tmp) {
        const T& self = static_cast<const T&>(o);
        if constexpr (std::is_lvalue_reference_v<std::invoke_result_t<const Getter&, const T&>>) {
            return std::addressof(std::invoke(stored<Getter>(c), self));
        } else {
            tmp.emplace(std::invoke(stored<Getter>(c), self));
            return std::addressof(*tmp);
        }
    }

    /// detail::SetThunk<V> for this type.
    template <class Setter, class V>
    static void setThunk(const detail::Callable& c, ScriptObject& o, V&& v) {
        std::invoke(stored<Setter>(c), static_cast<T&>(o), std::move(v));
    }

    template <class Getter, class Setter>
    TypeInfo::Property readWrite(std::string name, Getter getter, Setter setter) {
        using V = ValueOf<Getter>;
        static_assert(std::is_invocable_v<const Setter&, T&, V&&>, "the setter must accept the getter's type");
        TypeInfo::Property p = readOnly(std::move(name), getter);
        p.setter = callable(setter);
        p.setThunk = reinterpret_cast<void (*)()>(static_cast<detail::SetThunk<V>>(&setThunk<Setter, V>));
        detail::writableProperty<V>(p);
        return p;
    }

    template <class Getter>
    TypeInfo::Property readOnly(std::string name, Getter getter) {
        using V = ValueOf<Getter>;
        TypeInfo::Property p;
        p.name = std::move(name);
        p.getter = callable(getter);
        p.getThunk = reinterpret_cast<void (*)()>(static_cast<detail::GetThunk<V>>(&getThunk<Getter>));
        detail::readableProperty<V>(p);
        return p;
    }

    void add(TypeInfo::Property p) {
        declared(p.name);
        m_info.addProperty(std::move(p));
    }

    TypeInfo& m_info;
    DocTarget m_docTarget = DocTarget::Type;
    std::string m_lastMember;
    bool m_lastIsMethod = false; ///< m_lastMember is a method (unsynced() applies)
    bool m_inherited = false;
};

} // namespace imlui
