// LuaConvert<T>: how a C++ value crosses into and out of Lua.
//
// The type system (properties, method arguments and results, signal arguments, LuaFunction calls) moves values with
// this trait. Each specialization provides
//
//   static constexpr std::string_view name;        // for error messages: "number", "string", "{x, y}" ...
//   static void push(lua::State*, const T&);       // C++ -> Lua: pushes exactly one value
//   static bool check(lua::State*, int idx);       // can the value at idx become a T?
//   static T get(lua::State*, int idx);            // Lua -> C++ (only called after check())
//   static std::string mismatch(lua::State*, int idx); // optional: why check() failed (see below)
//   static std::string luaType(LuaTypes&);         // optional: the LuaLS type expression (see below)
//   static bool equals(lua::State*, int idx, const T&); // optional: in-place comparison (see below)
//   static std::optional<T> tryGet(lua::State*, int idx); // optional: check() and get() in one pass (see below)
//
// Push-only types (std::string_view, const char*) leave out check/get. Built in: bool, integers, floats, Sample,
// strings, Color, std::optional, std::vector, std::map / std::unordered_map with string keys, std::pair, std::tuple,
// std::variant (std::monostate is nil), enums described by EnumNames<E>, and structs described by LuaFields<T>
// (imlui::LuaFunction's lives in imlui.types.lua_function). They compose: a vector of structs whose fields are
// maps of variants converts. Specialize it for other types in your own module:
//
//   template <> struct imlui::LuaConvert<Vec2> {
//       static constexpr std::string_view name = "{x, y}";
//       static void push(lua::State* s, const Vec2& v) { ... }
//       static bool check(lua::State* s, int idx) { return lua::istable(s, idx); }
//       static Vec2 get(lua::State* s, int idx) { ... }
//   };
//
// Tables are read raw (no metamethods), so check() never runs Lua code and never raises. A sequence (std::vector,
// std::pair, std::tuple) is a table whose keys are all integers 1..n; a map's keys are all strings. So `{}` is both an
// empty sequence and an empty map (a std::variant takes whichever alternative comes first), `{x = 1}` is no sequence
// and `{1, 2}` no map. Tables nested deeper than LuaNesting::maxDepth (200) levels fail check(): a table
// that contains itself (a cycle) would otherwise recurse until the C++ stack overflows.
//
// In-place comparison. The property sync converts a value only to compare it with what the getter returns, so a table
// property (a plot's 10k samples) would be converted, and allocated, every frame while it doesn't change. luaEquals<T>()
// asks LuaConvert<T>::equals() first when the specialization has one: true only when check() would pass and get()
// return a value equal to the one given, read without building it (false when unsure: the caller then converts as
// usual). bool, numbers, strings, Color, std::optional, std::vector, the maps, std::variant and LuaFunction have one;
// luaEquals falls back to luaTryGet() (one pass) and == for the others (structs, tuples). A struct isn't compared field
// by field: its operator== may look at more than its LuaFields (a member get() leaves at its default), so only the value
// get() builds says whether they are equal.
//
// One-pass reading. check() then get() walks a table twice (and each nested table at every level below), so a value
// that does change (a property set to a new table, a method argument) is read with luaTryGet<T>(): the value get()
// would return, or nullopt exactly when check() would fail. It is LuaConvert<T>::tryGet() when the specialization has
// one (Color, std::optional, std::vector, the maps, std::variant and structs: each reads its elements with
// luaTryGet), else check() and get().
//
// Error messages. Where a value doesn't convert (a method argument, a property, a LuaFunction result), the message
// comes from luaMismatch<T>(): LuaConvert<T>::mismatch() when the specialization has one, else
// "<name> expected, got <Lua type>". The composite ones (optional, vector, maps, pair, tuple, variant, structs, enums)
// have one and recurse into the element that failed, prefixing its path: "[3].x: number expected, got string",
// ".method: 'trial'|'wheel' expected, got string \"fast\"". A path starts with '.' or '['; luaMismatchAt() joins it
// to where the value was ("Plot.points" + "[3].x: ..."). A specialization of your own may implement mismatch() the
// same way (it is only called after check() returned false, and must not raise), or leave it out.
//
// Editor definitions. luaTypeOf<T>() is the LuaLS type expression of T's values, for the generated Lua definitions
// (imlui.types.lua_definitions): LuaConvert<T>::luaType(LuaTypes&) or luaType() when the specialization has one, else
// one derived from `name` (LuaTypes::fromName: the Lua built-in type names stay, anything else is `any`). The built-in
// ones compose: "integer[]", "table<string, Vec2>", "[number, string]", "integer|string", "Future<Report>". A struct
// whose LuaFields has a `name` that is a Lua identifier is declared once as a `---@class` in the LuaTypes, and an enum
// whose EnumNames has one as an `---@alias`; unnamed ones are written inline ("{ x: number, y: number }",
// "\"low\"|\"high\"").
//
// This module holds the trait, its concepts and helpers, EnumNames and LuaFields, and the conversions of bool, numbers,
// strings, Color and std::optional; imlui.types.lua_convert_containers the containers, std::variant and
// std::monostate; imlui.types.lua_convert_structs enums and structs. Import imlui.types.lua_convert, which has them
// all: a LuaConvert<T> must find every built-in specialization wherever it is instantiated.
//
// Templates, so everything lives in the interface (CODE_STYLE: templates are the exception).
export module imlui.types.lua_convert_core;

import std;

import lua;
import imlui.color;
import imlui.theme.color_spec;
import imlui.lua.node;
import imlui.lua.value;
import imlui.types.lua_types;

export namespace imlui {

/// Conversion trait between C++ values and Lua values. See the module comment for the protocol.
template <class T>
struct LuaConvert;

/// The LuaConvert type used for a value of type T passed by reference (ScriptObject::emit arguments):
/// decayed, with string literals and char arrays as `const char*`.
template <class T>
using LuaArgType = std::conditional_t<std::is_same_v<std::decay_t<T>, char*>, const char*, std::decay_t<T>>;

/// A type LuaConvert can push.
template <class T>
concept LuaPushable = requires(lua::State* s, const T& v) { LuaConvert<T>::push(s, v); };

/// A type LuaConvert can both push and read back.
template <class T>
concept LuaReadable = LuaPushable<T> && requires(lua::State* s, int idx) {
    { LuaConvert<T>::check(s, idx) } -> std::same_as<bool>;
    { LuaConvert<T>::get(s, idx) } -> std::convertible_to<T>;
};

/// Whether a Lua function is itself a value of T (LuaConvert<T>::takesFunction: imlui::LuaFunction's, forwarded by
/// std::optional and std::variant). The property sync then passes a function field on as the value instead of calling
/// it as a binding.
template <class T>
constexpr bool takesLuaFunction() {
    if constexpr (requires {
                      { LuaConvert<T>::takesFunction } -> std::convertible_to<bool>;
                  })
        return LuaConvert<T>::takesFunction;
    else
        return false;
}

/// Why the value at `idx` doesn't convert to T (call it after LuaConvert<T>::check() returned false):
/// LuaConvert<T>::mismatch() when the specialization has one, else "<name> expected, got <Lua type>". The text may
/// start with a path into the value ("[2].x: number expected, got string"); see luaMismatchAt().
template <class T>
std::string luaMismatch(lua::State* s, int idx) {
    if constexpr (requires {
                      { LuaConvert<T>::mismatch(s, idx) } -> std::convertible_to<std::string>;
                  }) {
        return LuaConvert<T>::mismatch(s, idx);
    } else {
        std::string out{LuaConvert<T>::name};
        out += " expected, got ";
        out += lua::typeName(s, idx);
        return out;
    }
}

/// Whether LuaConvert<T> compares in place (has equals()).
template <class T>
concept LuaComparable = requires(lua::State* s, int idx, const T& v) {
    { LuaConvert<T>::equals(s, idx, v) } -> std::same_as<bool>;
};

/// Whether LuaConvert<T> reads in one pass (has tryGet()).
template <class T>
concept LuaTryReadable = requires(lua::State* s, int idx) {
    { LuaConvert<T>::tryGet(s, idx) } -> std::same_as<std::optional<T>>;
};

/// The value at `idx` read as a T, or nullopt when it doesn't convert (where LuaConvert<T>::check() fails), in one pass
/// over a table (see the module comment): LuaConvert<T>::tryGet() when the specialization has one, else check() and
/// get().
template <class T>
std::optional<T> luaTryGet(lua::State* s, int idx) {
    if constexpr (LuaTryReadable<T>) {
        return LuaConvert<T>::tryGet(s, idx);
    } else {
        if (!LuaConvert<T>::check(s, idx)) return std::nullopt;
        return std::optional<T>{std::in_place, LuaConvert<T>::get(s, idx)};
    }
}

/// Whether the value at `idx` converts to a value equal to `v` (see the module comment): LuaConvert<T>::equals() when
/// the specialization has one, else the value read (luaTryGet: one pass over a table, a struct in a list of them)
/// compared with ==. False when T can't be read or compared.
template <class T>
bool luaEquals(lua::State* s, int idx, const T& v) {
    if constexpr (LuaComparable<T>) {
        return LuaConvert<T>::equals(s, idx, v);
    } else if constexpr (LuaReadable<T> && std::equality_comparable<T>) {
        const std::optional<T> read = luaTryGet<T>(s, idx);
        return read && *read == v;
    } else {
        return false;
    }
}

/// The LuaLS type expression of T's values (see the module comment): LuaConvert<T>::luaType(types) or luaType() when
/// the specialization has one, else LuaTypes::fromName(LuaConvert<T>::name).
template <class T>
std::string luaTypeOf(LuaTypes& types) {
    if constexpr (requires {
                      { LuaConvert<T>::luaType(types) } -> std::convertible_to<std::string>;
                  })
        return LuaConvert<T>::luaType(types);
    else if constexpr (requires {
                           { LuaConvert<T>::luaType() } -> std::convertible_to<std::string>;
                       })
        return LuaConvert<T>::luaType();
    else
        return LuaTypes::fromName(LuaConvert<T>::name);
}

/// luaTypeOf<T> as a LuaTypes::Describe, which TypeInfo stores.
template <class T>
constexpr LuaTypes::Describe luaTypeDescriber() {
    return [](LuaTypes& types) { return luaTypeOf<T>(types); };
}

/// `why` (a luaMismatch() text) at `where`: "Gauge.value: number expected, got string", or with a path in `why`
/// "Plot.points[3].x: number expected, got string". An empty `where` gives `why` with a leading '.' dropped.
[[nodiscard]] std::string luaMismatchAt(std::string_view where, std::string_view why);

/// The mismatch text `why` of a value of type `typeName` with no place of its own (a method argument, a result): a
/// path is rooted at the type's name when that is a plain identifier (a struct's LuaFields name:
/// "CrunchOptions.method: ..."), else stands alone ("[2]: integer expected, got string").
[[nodiscard]] std::string luaMismatchOf(std::string_view typeName, std::string_view why);

/// Opt-in names for an enum, which then converts to and from its names as strings. Specialize it with a constexpr
/// list of {value, "name"} pairs, and optionally a `name` for error messages and the Lua definitions (the default
/// lists the names) and a `doc` for the definitions (the hover text of the `---@alias`):
///
///   template <> struct imlui::EnumNames<Quality> {
///       static constexpr std::string_view name = "Quality";
///       static constexpr std::string_view doc = "How carefully it is drawn.";
///       static constexpr std::pair<Quality, std::string_view> values[] = {{Quality::Low, "low"},
///                                                                          {Quality::High, "high"}};
///   };
///
/// A value pushes its name (a value without one pushes its underlying integer); reading accepts the names only.
template <class E>
struct EnumNames;

/// A struct field of LuaFields<T>: its Lua key, member pointer and doc. Made by imlui::field().
template <class T, class M>
struct LuaField {
    const char* name; ///< NUL-terminated (a string literal)
    M T::* member;
    /// What the field is, for the Lua definitions (the `---` lines above its `---@field`); "" when undocumented.
    std::string_view description;

    /// This field with `text` as its doc, for the Lua definitions: `imlui::field("x", &Vec2::x).doc("Across, dp.")`.
    [[nodiscard]] constexpr LuaField doc(std::string_view text) const {
        LuaField out = *this;
        out.description = text;
        return out;
    }
};

/// A field of LuaFields<T>::fields: `imlui::field("x", &Vec2::x)`, documented with `.doc("...")`.
template <class T, class M>
constexpr LuaField<T, M> field(const char* name, M T::* member) {
    return {name, member, {}};
}

/// Opt-in field list for a struct, which then converts to and from a table with those keys. Specialize it with a
/// constexpr tuple of fields, and optionally a `name` for error messages and the Lua definitions (the default lists
/// the keys, "{x, y}"), a `doc` for the definitions and `outputOnly` (see below):
///
///   template <> struct imlui::LuaFields<Vec2> {
///       static constexpr std::string_view name = "Vec2";
///       static constexpr std::string_view doc = "A point, in dp.";
///       static constexpr std::tuple fields{imlui::field("x", &Vec2::x).doc("Across."),
///                                          imlui::field("y", &Vec2::y).doc("Down.")};
///   };
///
/// T must be default-constructible. Reading starts from T{}: a missing (nil) field keeps its default member value,
/// except a std::optional field, which reads nil as std::nullopt. A present field of the wrong type fails check().
/// Keys that aren't fields are ignored. Pushing writes every field (a std::nullopt one stays absent).
///
/// In the Lua definitions a named struct is a `---@class` with the docs as hover text. Its fields are required
/// (`---@field id integer`) when the generator sees the struct only going to Lua (a result, a signal argument, a
/// read-only property, a model's rows: LuaTypes::Flow::Output), else optional (`---@field id? integer`), since a
/// table from Lua may leave fields out; a std::optional field is optional either way. `static constexpr bool
/// outputOnly = true;` makes them required wherever the struct is used (one that reaches Lua some way the generator
/// can't see).
template <class T>
struct LuaFields;

/// An enum with EnumNames<E>.
template <class E>
concept LuaNamedEnum = std::is_enum_v<E> && requires {
    { EnumNames<E>::values };
};

/// A struct with LuaFields<T>.
template <class T>
concept LuaStruct = std::is_class_v<T> && std::default_initializable<T> && requires {
    { LuaFields<T>::fields };
};

/// Enters one table level of a check() or mismatch() while it lives (a count per thread). ok() is false past maxDepth:
/// the table then fails check(). The built-in conversions of tables use it; a LuaConvert of your own that recurses into
/// nested tables should too (see the module comment).
class LuaNesting {
public:
    /// How deep check() and mismatch() follow nested tables.
    static constexpr int maxDepth = 200;

    LuaNesting();
    ~LuaNesting();
    LuaNesting(const LuaNesting&) = delete;
    LuaNesting& operator=(const LuaNesting&) = delete;
    LuaNesting(LuaNesting&&) = delete;
    LuaNesting& operator=(LuaNesting&&) = delete;
    [[nodiscard]] bool ok() const { return m_ok; }

private:
    bool m_ok;
};

template <>
struct LuaConvert<bool> {
    static constexpr std::string_view name = "boolean";
    static std::string luaType() { return "boolean"; }
    static void push(lua::State* s, bool v);
    /// Lua truthiness: every value converts (nil and false are false).
    static bool check(lua::State*, int) { return true; }
    static bool get(lua::State* s, int idx);
    static bool equals(lua::State* s, int idx, bool v);
};

template <class T>
    requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
struct LuaConvert<T> {
    static constexpr std::string_view name = "integer";
    static std::string luaType() { return "integer"; }
    /// An unsigned value above Lua's largest integer (2^63 - 1) pushes as a float, the nearest double: a wrapped
    /// integer would arrive negative. get() reads it back to the nearest T.
    static void push(lua::State* s, T v) {
        if constexpr (std::is_unsigned_v<T> && sizeof(T) >= sizeof(lua::Integer)) {
            if (v > static_cast<T>(std::numeric_limits<lua::Integer>::max())) {
                lua::pushnumber(s, static_cast<lua::Number>(v));
                return;
            }
        }
        lua::pushinteger(s, static_cast<lua::Integer>(v));
    }
    /// Numbers and numeric strings, like Node::number().
    static bool check(lua::State* s, int idx) { return lua::isnumber(s, idx); }
    /// Truncates toward zero and clamps to T's range.
    static T get(lua::State* s, int idx) {
        if (lua::isinteger(s, idx)) {
            const lua::Integer i = lua::tointeger(s, idx);
            if constexpr (std::is_signed_v<T>) {
                if (i < static_cast<lua::Integer>(std::numeric_limits<T>::min())) return std::numeric_limits<T>::min();
                if (static_cast<long double>(i) > static_cast<long double>(std::numeric_limits<T>::max()))
                    return std::numeric_limits<T>::max();
            } else {
                if (i < 0) return 0;
                if (static_cast<unsigned long long>(i) > static_cast<unsigned long long>(std::numeric_limits<T>::max()))
                    return std::numeric_limits<T>::max();
            }
            return static_cast<T>(i);
        }
        const double d = lua::tonumber(s, idx);
        if (!(d == d)) return T{}; // NaN
        if (d <= static_cast<double>(std::numeric_limits<T>::min())) return std::numeric_limits<T>::min();
        if (d >= static_cast<double>(std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
        return static_cast<T>(d);
    }
    static bool equals(lua::State* s, int idx, T v) { return check(s, idx) && get(s, idx) == v; }
};

template <std::floating_point T>
struct LuaConvert<T> {
    static constexpr std::string_view name = "number";
    static std::string luaType() { return "number"; }
    /// Whole numbers push as Lua integers, like luaui::pushValue (what Node::set and Node::emit use), so a
    /// value written back reads the same in Lua (`tostring(5)` is "5", not "5.0").
    static void push(lua::State* s, T v) {
        const auto d = static_cast<lua::Number>(v);
        constexpr auto limit = static_cast<lua::Number>(std::numeric_limits<lua::Integer>::max());
        if (d >= -limit && d < limit && static_cast<lua::Number>(static_cast<lua::Integer>(d)) == d)
            lua::pushinteger(s, static_cast<lua::Integer>(d));
        else
            lua::pushnumber(s, d);
    }
    static bool check(lua::State* s, int idx) { return lua::isnumber(s, idx); }
    /// A float is narrowed safely (luaui::toFloat: NaN reads as 0, out-of-range values clamp).
    static T get(lua::State* s, int idx) {
        if constexpr (std::is_same_v<T, float>)
            return luaui::toFloat(lua::tonumber(s, idx));
        else
            return static_cast<T>(lua::tonumber(s, idx));
    }
    static bool equals(lua::State* s, int idx, T v) { return check(s, idx) && get(s, idx) == v; }
};

/// A number of data where NaN means "no value" (a gap in a Plot's line): unlike a float property, which reads NaN as
/// 0 so that sizes, positions and colors never see one, a Sample keeps it. Two NaN samples are equal, so a list with
/// a gap doesn't read as changed every frame. Its Lua type is a plain number.
struct Sample {
    float value = 0.0f;
    friend bool operator==(Sample a, Sample b) {
        return a.value == b.value || (std::isnan(a.value) && std::isnan(b.value));
    }
};

template <>
struct LuaConvert<Sample> {
    static constexpr std::string_view name = "number";
    static std::string luaType() { return "number"; }
    static void push(lua::State* s, Sample v) { LuaConvert<float>::push(s, v.value); }
    static bool check(lua::State* s, int idx) { return lua::isnumber(s, idx); }
    /// Narrowed like a float (out-of-range values clamp), but NaN stays NaN.
    static Sample get(lua::State* s, int idx) {
        const double d = lua::tonumber(s, idx);
        return {std::isnan(d) ? std::numeric_limits<float>::quiet_NaN() : luaui::toFloat(d)};
    }
    static bool equals(lua::State* s, int idx, Sample v) { return check(s, idx) && get(s, idx) == v; }
};

template <>
struct LuaConvert<std::string> {
    static constexpr std::string_view name = "string";
    static std::string luaType() { return "string"; }
    static void push(lua::State* s, const std::string& v);
    /// Strings and numbers (numbers convert, like Node::string()).
    static bool check(lua::State* s, int idx);
    static std::string get(lua::State* s, int idx);
    /// Compares the Lua string's bytes, without a copy.
    static bool equals(lua::State* s, int idx, const std::string& v);
};

/// Push only: a view can't own what it would read back.
template <>
struct LuaConvert<std::string_view> {
    static constexpr std::string_view name = "string";
    static std::string luaType() { return "string"; }
    static void push(lua::State* s, std::string_view v);
};

/// Push only (string literals passed to ScriptObject::emit decay to this).
template <>
struct LuaConvert<const char*> {
    static constexpr std::string_view name = "string";
    static std::string luaType() { return "string"; }
    static void push(lua::State* s, const char* v);
};

/// Colors read like every color prop (role name, "role/alpha", hex, {r, g, b, a}) and push as "#RRGGBB[AA]".
template <>
struct LuaConvert<Color> {
    static constexpr std::string_view name = "color";
    /// The `Color` alias of the prelude definitions (a role, "role/alpha", hex or {r, g, b, a}).
    static std::string luaType() { return "Color"; }
    static void push(lua::State* s, const Color& v);
    static bool check(lua::State* s, int idx);
    static Color get(lua::State* s, int idx);
    /// check() and get() in one pass: the color resolved once (a role looked up, a hex parsed, a table read).
    static std::optional<Color> tryGet(lua::State* s, int idx);
    /// Resolves the value once to compare it: a bound Color property is compared every frame.
    static bool equals(lua::State* s, int idx, const Color& v);
    /// For a string, what's wrong with it ("Text.color: color expected, got unknown role 'pirmary'").
    static std::string mismatch(lua::State* s, int idx);
};

/// nil <-> std::nullopt. An omitted argument (an index past the top) reads as nil too.
template <class T>
struct LuaConvert<std::optional<T>> {
    static constexpr std::string_view name = LuaConvert<T>::name;
    static constexpr bool takesFunction = takesLuaFunction<T>();
    static std::string luaType(LuaTypes& types) { return LuaTypes::optional(luaTypeOf<T>(types)); }
    static void push(lua::State* s, const std::optional<T>& v) {
        if (v) LuaConvert<T>::push(s, *v);
        else lua::pushnil(s);
    }
    static bool check(lua::State* s, int idx) { return lua::isnoneornil(s, idx) || LuaConvert<T>::check(s, idx); }
    static std::optional<T> get(lua::State* s, int idx) {
        if (lua::isnoneornil(s, idx)) return std::nullopt;
        return LuaConvert<T>::get(s, idx);
    }
    static std::optional<std::optional<T>> tryGet(lua::State* s, int idx) {
        if (lua::isnoneornil(s, idx)) return std::optional<std::optional<T>>{std::in_place};
        std::optional<T> v = luaTryGet<T>(s, idx);
        if (!v) return std::nullopt;
        return std::optional<std::optional<T>>{std::in_place, std::move(v)};
    }
    static std::string mismatch(lua::State* s, int idx) { return luaMismatch<T>(s, idx); }
    static bool equals(lua::State* s, int idx, const std::optional<T>& v)
        requires std::equality_comparable<T>
    {
        if (lua::isnoneornil(s, idx)) return !v.has_value();
        return v.has_value() && luaEquals<T>(s, idx, *v);
    }
};

} // namespace imlui

export namespace imlui::lua_convert_detail {

/// Whether a mismatch text starts with a path ('.' or '[').
[[nodiscard]] bool hasPath(std::string_view why);
/// Whether `text` is a Lua identifier: a path segment `.name`, a type name a path is rooted at (luaMismatchOf).
[[nodiscard]] bool isIdentifier(std::string_view text);

} // namespace imlui::lua_convert_detail

module :private;

namespace imlui {

namespace {

thread_local int nestingDepth = 0; ///< LuaNesting levels entered on this thread

} // namespace

LuaNesting::LuaNesting() : m_ok{++nestingDepth <= maxDepth} {}
LuaNesting::~LuaNesting() { --nestingDepth; }

void LuaConvert<bool>::push(lua::State* s, bool v) { lua::pushboolean(s, v); }
bool LuaConvert<bool>::get(lua::State* s, int idx) { return lua::toboolean(s, idx); }
bool LuaConvert<bool>::equals(lua::State* s, int idx, bool v) { return lua::toboolean(s, idx) == v; }

void LuaConvert<std::string>::push(lua::State* s, const std::string& v) { lua::pushstring(s, v); }
bool LuaConvert<std::string>::check(lua::State* s, int idx) { return lua::isstring(s, idx); }
std::string LuaConvert<std::string>::get(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::Number) return lua::toStringAny(s, idx); // doesn't convert in place
    return std::string{lua::tostring(s, idx)};
}
bool LuaConvert<std::string>::equals(lua::State* s, int idx, const std::string& v) {
    switch (lua::type(s, idx)) {
    case lua::Type::String: return lua::tostring(s, idx) == v;
    case lua::Type::Number: return lua::toStringAny(s, idx) == v;
    default: return false;
    }
}

void LuaConvert<std::string_view>::push(lua::State* s, std::string_view v) { lua::pushstring(s, v); }

void LuaConvert<const char*>::push(lua::State* s, const char* v) {
    if (v) lua::pushstring(s, v);
    else lua::pushnil(s);
}

void LuaConvert<Color>::push(lua::State* s, const Color& v) { lua::pushstring(s, toHex(v)); }
bool LuaConvert<Color>::check(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::String) return resolveColor(lua::tostring(s, idx)).has_value();
    return lua::istable(s, idx) && luaui::Node::colorFromTable(s, idx).has_value();
}
Color LuaConvert<Color>::get(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::String) return resolveColor(lua::tostring(s, idx)).value_or(Color{});
    return luaui::Node::colorFromTable(s, idx).value_or(Color{});
}
std::optional<Color> LuaConvert<Color>::tryGet(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::String) return resolveColor(lua::tostring(s, idx));
    if (!lua::istable(s, idx)) return std::nullopt;
    return luaui::Node::colorFromTable(s, idx);
}
bool LuaConvert<Color>::equals(lua::State* s, int idx, const Color& v) {
    const std::optional<Color> c = tryGet(s, idx);
    return c && *c == v;
}
std::string LuaConvert<Color>::mismatch(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::String)
        return "color expected, got " + colorSpecProblem(lua::tostring(s, idx));
    return std::string{"color expected, got "} + lua::typeName(s, idx);
}

std::string luaMismatchAt(std::string_view where, std::string_view why) {
    std::string out{where};
    if (where.empty()) {
        out += why.starts_with('.') ? why.substr(1) : why;
        return out;
    }
    if (!lua_convert_detail::hasPath(why)) out += ": ";
    out += why;
    return out;
}

std::string luaMismatchOf(std::string_view typeName, std::string_view why) {
    const bool rooted = lua_convert_detail::hasPath(why) && lua_convert_detail::isIdentifier(typeName);
    return luaMismatchAt(rooted ? typeName : std::string_view{}, why);
}

} // namespace imlui

namespace imlui::lua_convert_detail {

bool isIdentifier(std::string_view text) {
    if (text.empty() || (text[0] >= '0' && text[0] <= '9')) return false;
    return std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

bool hasPath(std::string_view why) { return why.starts_with('.') || why.starts_with('['); }

} // namespace imlui::lua_convert_detail
