// Lua language-server definitions: LuaLS (sumneko) `---@meta` files for the scripts' editor, so they get completion
// and type checks for everything registered from C++. Four files, and a plugin:
//
//  * `imlui.lua`: the DSL prelude (state, bind, watch, component, Repeater, If, theme, timers, async/await, ui.*,
//    the `Element`, `ElementProps`, `Binding`, `Color` and `Future<T>` classes). Hand-written, shipped with the
//    library's files as imlui:/definitions/imlui.lua (luaPreludeDefinitions) and copied as it is.
//  * `types.lua`: generated from a TypeRegistry (luaTypeDefinitions): a `<Name>Props` class (what the constructor
//    takes: every writable property as a value, a binding function or a `bind`, the raw properties, and the `on*`
//    handlers) and a `<Name>` class (the element table: properties, raw properties, handlers, methods) per element
//    type, the constructor `<Name>(props)` (also as `ui.<Name>`), a class and a global per singleton (a typed global
//    for a value singleton, a ListModel), the named structs and enums the members use, and `connect` with an
//    overload per signal (target type, signal name and handler type, so `fn` gets the handler's parameters); each
//    type's signal names are also a `<Name>Signal` alias.
//  * `skin_tokens.lua`: generated from the linked skins' token schemas (luaSkinTokenDefinitions, tokenSchemas()):
//    more `ThemeTokens` fields, one per token a skin declares (its skin, kind, range or choices and doc), so a
//    theme's and a design's `tokens` complete Fluent's alias colors and Material's opacities too. LuaLS merges the
//    class with the shared tokens' in imlui.lua.
//  * `unlinked_features.lua`: generated from the features the build declares and the program doesn't link
//    (luaUnlinkedFeatureDefinitions, declaredFeatures()): each one's description, and each of its Lua names declared,
//    deprecated (struck through in completion), with a doc that names the feature and its FEATURES line, so the editor
//    shows what an app could add and calling one (an "isn't linked" error at run time) is flagged. A linked feature's
//    own names are in its feature_<name>.lua (Engine::writeLuaDefinitions), and its element types' docs in types.lua
//    say which feature they need.
//  * `own_names.txt`, not for the editor: the Lua names of the features the program doesn't link that it registered
//    itself (a singleton or an element type: luaOwnFeatureNames), one per line, which the build's check of the app's
//    scripts (cmake/ImluiFeatures.cmake) doesn't take for the feature's.
//  * `plugin.lua`: a LuaLS plugin (`"runtime.plugin"`) that declares each app-level element id of a script
//    (`Text { id = "title" }`) as a global of the element's type, for the editor only. Hand-written, shipped as
//    imlui:/definitions/plugin.lua (luaIdPlugin) and copied as it is.
//
// Member types come from LuaConvert (luaTypeOf<V>, recorded by TypeBuilder in TypeInfo), the hover docs from
// TypeBuilder::doc (`---` lines above the classes, the constructor and each field). Each member is described in the
// flow its values go (LuaTypes::Flow: results, signal arguments and property values Output; parameters, writable
// properties and raw props Input), in two passes, so a named struct that only goes to Lua gets required fields.
// Output is deterministic: types and singletons sorted by name, members in declaration order.
export module imlui.types.lua_definitions;

import std;

import imlui.features.linked;
import imlui.lua.listeners;
import imlui.resources.path_text;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.types.lua_types;
import imlui.types.type_info;
import imlui.types.registry;

export namespace imlui {

/// The resource the prelude's definitions are shipped as (src/resources/definitions/imlui.lua).
inline constexpr std::string_view luaPreludeDefinitions = "imlui:/definitions/imlui.lua";

/// The resource the editor plugin is shipped as (src/resources/definitions/plugin.lua): makes app-level element ids
/// known globals to the language server.
inline constexpr std::string_view luaIdPlugin = "imlui:/definitions/plugin.lua";

/// The text of `types.lua` for the element types and singletons of `registry`.
[[nodiscard]] std::string luaTypeDefinitions(const TypeRegistry& registry);

/// The text of `skin_tokens.lua`: a `ThemeTokens` field per token of each of `schemas` (the skins' own tokens; the
/// shared ones are in imlui.lua), in their order, each documented with its skin, range or choices and doc.
[[nodiscard]] std::string luaSkinTokenDefinitions(std::span<const TokenSchema* const> schemas);

/// The text of `unlinked_features.lua`: every feature the build declares (declaredFeatures()) that this program doesn't
/// link, with its description, and each of its Lua names (declaredFeatureNames()) declared deprecated, its doc naming
/// the feature and the FEATURES line that adds it. A name `registry` has as an element type or a singleton is the app's
/// own (types.lua declares it), not declared here. With every feature linked, the header alone.
[[nodiscard]] std::string luaUnlinkedFeatureDefinitions(const TypeRegistry& registry);

/// The Lua names of the features the build declares and this program doesn't link that `registry` has as an element
/// type or a singleton: the app's own, which its scripts reach under that name (docs/lua-api.md, "Names"). Sorted, one
/// per line; empty when there are none.
[[nodiscard]] std::string luaOwnFeatureNames(const TypeRegistry& registry);

/// Writes `imlui.lua` (`prelude`: the text of luaPreludeDefinitions), `types.lua` (luaTypeDefinitions),
/// `skin_tokens.lua` (luaSkinTokenDefinitions of tokenSchemas(): the linked skins'), `unlinked_features.lua`
/// (luaUnlinkedFeatureDefinitions), `own_names.txt` (luaOwnFeatureNames) and, unless
/// `plugin` is empty, `plugin.lua` (`plugin`: the text of luaIdPlugin) into `dir`, creating it. A file that already
/// has that content isn't written again (its time stays, for build steps). Returns "" on success, else what failed.
[[nodiscard]] std::string writeLuaDefinitions(const TypeRegistry& registry, const std::filesystem::path& dir,
                                              std::string_view prelude, std::string_view plugin = {});

} // namespace imlui

module :private;

namespace imlui {

namespace fs = std::filesystem;

namespace {

using Flow = LuaTypes::Flow;

/// `d`'s type expression, described in `flow` (which way the values go: see LuaTypes); `any` for none.
std::string describe(LuaTypes::Describe d, LuaTypes& named, Flow flow) {
    named.setFlow(flow);
    return d ? d(named) : std::string{"any"};
}

/// "name: type" for a fun() parameter list; an optional type makes the parameter optional ("limit?: integer").
std::string param(std::string_view name, const std::string& type) {
    std::string out{name};
    if (type.ends_with('?')) out += "?";
    out += ": ";
    out += LuaTypes::required(type);
    return out;
}

/// A handler signature: "fun(self: Gauge, value: number)", "fun(...: any)" for an undeclared signal of a singleton.
std::string handler(const std::string& self, const std::optional<std::vector<TypeInfo::Param>>& args, LuaTypes& named) {
    std::vector<std::string> parts;
    if (!self.empty()) parts.push_back("self: " + self);
    if (!args) {
        parts.emplace_back("...: any");
    } else {
        for (const TypeInfo::Param& a : *args)
            parts.push_back(param(a.name, describe(a.type, named, Flow::Output)));
    }
    std::string out = "fun(";
    for (std::size_t i = 0; i < parts.size(); ++i)
        out += (i ? ", " : "") + parts[i];
    return out + ")";
}

/// `expr` (grouped) as a fun() return type. LuaLS (3.19) drops the parentheses a return type starts with, so
/// `fun(): (string|number)[][]` would read as `string|number[][]`: such a type gets another pair around it.
std::string returnType(std::string_view expr) {
    std::string out = LuaTypes::grouped(expr);
    if (!out.starts_with('(')) return out;
    int depth = 0;
    std::size_t close = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] == '(') ++depth;
        if (out[i] == ')' && --depth == 0) {
            close = i;
            break;
        }
    }
    const std::string_view rest = std::string_view{out}.substr(close + 1);
    if (rest.empty() || rest == "?") return out; // the group is the whole type: dropping it changes nothing
    return "(" + out + ")";
}

/// A method's field type: "fun(self: Gauge, min: number, max: number): Future<string>".
std::string methodType(const std::string& self, const TypeInfo::Method& m, LuaTypes& named) {
    std::string out = "fun(self: " + self;
    for (const TypeInfo::Param& p : m.params)
        out += ", " + param(p.name, describe(p.type, named, Flow::Input));
    out += ")";
    if (m.result) out += ": " + returnType(describe(m.result, named, Flow::Output));
    return out;
}

struct Signal {
    std::string name;
    std::string type; ///< the handler's fun() type
    std::string doc;
};

/// The declared signals and the properties' change signals (a declared one of the same name wins), in that order.
std::vector<Signal> signalsOf(const TypeInfo& info, const std::string& self, LuaTypes& named) {
    std::vector<Signal> out;
    std::set<std::string, std::less<>> seen;
    for (const TypeInfo::Signal& s : info.signalDeclarations())
        if (seen.insert(s.name).second) out.push_back({s.name, handler(self, s.args, named), s.doc});
    for (const TypeInfo::Property& p : info.properties()) {
        std::string name = luaui::changedSignal(p.name);
        if (!seen.insert(name).second) continue;
        out.push_back({std::move(name), handler(self, std::vector<TypeInfo::Param>{{"value", p.luaType}}, named),
                       "Called when `" + p.name + "` changes, with the new value."});
    }
    return out;
}

/// A `---@field` line with its doc above it.
std::string field(const std::string& doc, const std::string& declaration) {
    return LuaTypes::docLines(doc) + "---@field " + declaration + "\n";
}

/// The LuaLS type of raw property `p`'s values: what the script gave it (in the element table too), so Input.
std::string rawType(const TypeInfo::RawProperty& p, LuaTypes& named) {
    return p.luaType ? describe(p.luaType, named, Flow::Input) : p.luaTypeText;
}

/// The fields of an element's or singleton's class: properties, raw properties (optional: the table holds them only
/// when the script set them), handlers, methods. Handler and method types are in
/// parentheses (in the props class too): after a line that ends in a bare `fun(...)`, LuaLS (3.19) looks for its
/// return type on the next line and loses the doc there. A property's type is that of what it holds (Output); a
/// writable one is also what a script assigns to it (`gauge.series = {...}`), so its value types are Input too.
std::string memberFields(const std::string& self, const TypeInfo& info, const std::vector<Signal>& signals,
                         LuaTypes& named) {
    std::string out;
    for (const TypeInfo::Property& p : info.properties()) {
        if (p.writable()) static_cast<void>(describe(p.luaType, named, Flow::Input));
        out += field(p.doc, p.name + " " + describe(p.luaType, named, Flow::Output));
    }
    for (const TypeInfo::RawProperty& p : info.rawProperties())
        out += field(p.doc, p.name + "? " + std::string{LuaTypes::required(rawType(p, named))});
    for (const Signal& s : signals)
        out += field(s.doc, s.name + "? " + LuaTypes::grouped(s.type));
    for (const TypeInfo::Method& m : info.methods())
        out += field(m.doc, m.name + " " + LuaTypes::grouped(methodType(self, m, named)));
    return out;
}

/// `---@alias <Name>Signal "onA"|"onB"`, or "" when the type has no signals.
std::string signalAlias(const std::string& alias, const std::vector<Signal>& signals) {
    if (signals.empty()) return {};
    std::string out = "---@alias " + alias + " ";
    for (std::size_t i = 0; i < signals.size(); ++i)
        out += (i ? "|" : "") + LuaTypes::quoted(signals[i].name);
    return out + "\n";
}

/// What a script may give a property in a constructor: the value, a binding (which may return nil to reset it) or a
/// `bind`. A property whose type takes functions (LuaFunction) gets the function itself, never as a binding.
std::string propType(const std::string& self, bool takesFunction, const std::string& type) {
    const std::string value{LuaTypes::required(type)};
    if (takesFunction) return value + "|Binding";
    return value + "|(fun(self: " + self + "): " + returnType(LuaTypes::optional(value)) + ")|Binding";
}

/// What a script may give a raw property: like a property's (propType) when the element reads it through luaui::Node,
/// else only the value itself.
std::string rawPropType(const std::string& self, const TypeInfo::RawProperty& p, LuaTypes& named) {
    const std::string type = rawType(p, named);
    if (p.read == RawRead::ValueOnly) return std::string{LuaTypes::required(type)};
    return propType(self, false, type);
}

/// What a constructor takes in place of its table: its default property's `type` without the lists (`string|string[]`:
/// `string`). A list is a table, which is read as the props (the list goes in it, as its first value); offered here, the
/// server would check the props' positional values against the list's items.
std::string withoutLists(std::string_view type) {
    std::string out;
    int depth = 0;
    std::size_t from = 0;
    for (std::size_t i = 0; i <= type.size(); ++i) {
        if (i < type.size() && (type[i] != '|' || depth > 0)) {
            if (std::string_view{"({<"}.contains(type[i])) ++depth;
            if (std::string_view{")}>"}.contains(type[i])) --depth;
            continue;
        }
        if (const std::string_view one = type.substr(from, i - from); !one.ends_with("[]"))
            out.append(out.empty() ? "" : "|").append(one);
        from = i + 1;
    }
    return out;
}

/// One `connect` overload: a signal of a type, and the handler type its `fn` gets.
struct Connectable {
    std::string type;    ///< the target's class
    std::string signal;  ///< the signal's name
    std::string handler; ///< the handler type connect's fn gets
};

/// What `connect` gets from a type with signals: its `<Name>Signal` alias and an overload per signal.
void addConnectables(const std::string& type, const std::string& alias, const std::vector<Signal>& signals,
                     std::vector<std::string>& aliases, std::vector<Connectable>& connectables) {
    aliases.push_back(alias);
    for (const Signal& s : signals)
        connectables.push_back({type, s.name, s.type});
}

std::string elementDefinitions(const std::string& name, const TypeInfo& info, LuaTypes& named,
                               std::vector<std::string>& aliases, std::vector<Connectable>& connectables) {
    const std::vector<Signal> signals = signalsOf(info, name, named);
    const std::string alias = name + "Signal";
    std::string out = "-- " + name + "\n\n";
    out += signalAlias(alias, signals);
    if (!signals.empty()) {
        out += "\n";
        addConnectables(name, alias, signals, aliases, connectables);
    }

    std::string doc = LuaTypes::docLines(info.doc());
    // A feature's element: which FEATURES line it needs, for the app's developer reading the hover.
    if (const std::string_view feature = declaredFeatureOf(FeatureName::Kind::Lua, name); !feature.empty())
        doc += std::format("---\n---Needs `FEATURES {}` (the {} feature: docs/features.md).\n", feature, feature);
    out += doc;
    // ElementProps<Self> and Element<Self>: the `self` of the common props' bindings and handlers is this type.
    out += "---@class " + name + "Props: ElementProps<" + name + ">\n";
    for (const TypeInfo::Property& p : info.properties())
        if (p.writable())
            out +=
                field(p.doc, p.name + "? " + propType(name, p.takesFunction, describe(p.luaType, named, Flow::Input)));
    for (const TypeInfo::RawProperty& p : info.rawProperties())
        out += field(p.doc, p.name + "? " + rawPropType(name, p, named));
    for (const Signal& s : signals)
        out += field(s.doc, s.name + "? " + LuaTypes::grouped(s.type));
    out += "\n";

    out += doc;
    out += "---@class " + name + ": Element<" + name + ">\n";
    out += memberFields(name, info, signals, named);
    out += "\n";

    std::string props = name + "Props";
    if (const TypeInfo::Property* p = info.findProperty(info.defaultProperty()))
        if (const std::string value = withoutLists(LuaTypes::required(describe(p->luaType, named, Flow::Input)));
            !value.empty())
            props += "|" + LuaTypes::grouped(value);
    out += doc;
    out += "---@param props? " + props + "\n";
    out += "---@return " + name + "\n";
    out += "function " + name + "(props) end\n";
    out += "ui." + name + " = " + name + "\n\n";
    return out;
}

std::string singletonDefinitions(const std::string& name, const TypeInfo& info, LuaTypes& named,
                                 std::vector<std::string>& aliases, std::vector<Connectable>& connectables) {
    if (const LuaTypes::Describe value = info.valueType()) { // a value singleton (a ListModel): its global's type
        std::string out = "-- " + name + " (singleton)\n\n";
        out += LuaTypes::docLines(info.doc());
        out += "---@type " + describe(value, named, Flow::Output) + "\n";
        out += name + " = nil\n\n";
        return out;
    }
    // Singleton handlers get no `self`: the singleton is a global anyway.
    const std::vector<Signal> signals = signalsOf(info, "", named);
    const std::string alias = name + "Signal";
    std::string out = "-- " + name + " (singleton)\n\n";
    out += signalAlias(alias, signals);
    if (!signals.empty()) {
        out += "\n";
        addConnectables(name, alias, signals, aliases, connectables);
    }
    out += LuaTypes::docLines(info.doc());
    out += "---@class " + name + "\n";
    out += memberFields(name, info, signals, named);
    out += name + " = {}\n\n";
    return out;
}

/// `connect`: the alias of every signal name (`aliases`, the types' `<Name>Signal`) and an overload per signal, so
/// `connect(slider, "onReleased", function(self, value) ... end)` gets `self: Slider` and `value: number`.
std::string connectDefinitions(const std::vector<std::string>& aliases, const std::vector<Connectable>& connectables) {
    std::string out = "-- connect\n\n";
    out += "---Every signal name of the registered types and singletons (`connect` raises for any other).\n";
    if (aliases.empty()) {
        out += "---@alias ImluiSignal string\n\n";
    } else {
        out += "---@alias ImluiSignal ";
        for (std::size_t i = 0; i < aliases.size(); ++i)
            out += (i ? "|" : "") + aliases[i];
        out += "|ListModelSignal|AppWindowSignal\n\n"; // a list model's and `window`'s (the prelude's definitions)
    }
    out += "---Adds a listener to a signal of a C++ element or singleton: `fn` runs whenever `target` emits `signal`, "
           "after its handler.\n";
    out += "---@param target Element|table\n";
    out += "---@param signal ImluiSignal\n";
    out += "---@param fn function\n";
    out += "---@return fun() disconnect\n";
    out += "---@overload fun(target: ListModel<any>, signal: ListModelSignal, fn: fun(...: integer)): fun()\n";
    out += "---@overload fun(target: AppWindow, signal: AppWindowSignal, fn: fun(value: any)): fun()\n";
    for (const Connectable& c : connectables)
        out += "---@overload fun(target: " + c.type + ", signal: " + LuaTypes::quoted(c.signal) +
               ", fn: " + LuaTypes::grouped(c.handler) + "): fun()\n";
    out += "function connect(target, signal, fn) end\n";
    out += "ui.connect = connect\n";
    return out;
}

/// The file's text, or nullopt when it can't be read (missing).
std::optional<std::string> readFile(const fs::path& file) {
    std::ifstream in{file, std::ios::binary};
    if (!in) return std::nullopt;
    return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

/// Writes `text` to `file` unless it has that content already. Returns "" or the error.
std::string writeFile(const fs::path& file, std::string_view text) {
    if (readFile(file) == text) return {};
    std::ofstream out{file, std::ios::binary | std::ios::trunc};
    if (out) out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (out) out.close();
    if (!out) return "can't write " + pathToUtf8Lossy(file);
    return {};
}

/// The text of types.lua, one pass (see luaTypeDefinitions).
std::string typeDefinitions(const TypeRegistry& registry, LuaTypes& named) {
    std::vector<std::string> aliases;
    std::vector<Connectable> connectables;
    std::string elements;
    std::string skipped;
    for (const std::string& name : registry.typeNames()) {
        const TypeInfo* info = registry.find(name);
        if (!info) continue;
        if (!LuaTypes::isIdentifier(name)) {
            skipped += "-- skipped: element type " + LuaTypes::quoted(name) + " (not a Lua name)\n";
            continue;
        }
        elements += elementDefinitions(name, *info, named, aliases, connectables);
    }
    std::string singletons;
    for (const auto& [name, info] : registry.singletonTypes()) {
        if (!LuaTypes::isIdentifier(name)) {
            skipped += "-- skipped: singleton " + LuaTypes::quoted(name) + " (not a Lua name)\n";
            continue;
        }
        singletons += singletonDefinitions(name, *info, named, aliases, connectables);
    }

    std::string out = "---@meta _\n"
                      "-- LuaLS definitions of the C++ types registered with imlui: the element types (built-in and "
                      "the app's own)\n"
                      "-- and the singletons. Generated (--lua-defs <dir> or IMLUI_LUA_DEFS=<dir>); don't edit it, "
                      "generate it again.\n"
                      "-- The DSL (state, bind, Element, Future, ...) is in imlui.lua next to this file.\n\n";
    out += skipped;
    if (!skipped.empty()) out += "\n";
    if (!named.definitions().empty()) {
        out += "-- Value types\n\n";
        for (const auto& [name, declaration] : named.definitions())
            out += declaration + "\n";
    }
    out += elements;
    out += singletons;
    out += connectDefinitions(aliases, connectables);
    return out;
}

} // namespace

std::string luaTypeDefinitions(const TypeRegistry& registry) {
    // Twice: the first pass records which way every named type goes (LuaTypes::use), the second declares the structs
    // with what it learned (required fields for output-only ones). Only the second pass's text is kept.
    LuaTypes named;
    static_cast<void>(typeDefinitions(registry, named));
    named.restart();
    return typeDefinitions(registry, named);
}

std::string luaSkinTokenDefinitions(std::span<const TokenSchema* const> schemas) {
    std::string out =
        "---@meta _\n"
        "-- LuaLS definitions of the tokens the linked skins declare (a theme's and a design's `tokens`), "
        "over the\n"
        "-- shared ones in imlui.lua. Generated (--lua-defs <dir> or IMLUI_LUA_DEFS=<dir>); don't edit "
        "it, generate it again.\n\n"
        "---@class ThemeTokens\n";
    for (const TokenSchema* schema : schemas) {
        if (!schema) continue;
        for (const TokenSpec& spec : schema->specs) {
            std::string type;
            std::string range;
            switch (spec.kind) {
            case TokenKind::Number:
                type = "number";
                range = std::format("; {}..{}", spec.min, spec.max);
                break;
            case TokenKind::Bool: type = "boolean"; break;
            case TokenKind::Color: type = "Color"; break;
            case TokenKind::Enum:
                for (const std::string_view choice : spec.choices)
                    type += (type.empty() ? "" : "|") + LuaTypes::quoted(choice);
                if (type.empty()) type = "string";
                break;
            }
            std::string doc{spec.doc};
            std::ranges::replace(doc, '\n', ' ');
            if (doc.ends_with('.')) doc.pop_back();
            out += std::format("---@field {}? {} {}: {}{}.\n", spec.name, type, schema->skin, doc, range);
        }
    }
    return out;
}

std::string luaUnlinkedFeatureDefinitions(const TypeRegistry& registry) {
    std::set<std::string, std::less<>> own;
    for (auto& [name, info] : registry.singletonTypes())
        own.insert(std::move(name));
    std::string out = "---@meta _\n"
                      "-- LuaLS definitions of the optional features this program doesn't link (docs/features.md): "
                      "their names are\n"
                      "-- here so the editor shows them, deprecated, as calling one raises \"isn't linked\". Add the "
                      "feature to the\n"
                      "-- program's FEATURES (imlui_add_app(<target> ... FEATURES <name>)) to use it. Generated: don't "
                      "edit it.\n";
    std::string list;
    std::string names;
    for (const DeclaredFeature& feature : declaredFeatures()) {
        if (linkedFeature(feature.name)) continue;
        const std::string about =
            feature.description.empty() ? std::string{} : std::format(": {}", feature.description);
        list += std::format("--   {}{}\n", feature.name, about);
        for (const FeatureName& n : declaredFeatureNames()) {
            if (n.kind != FeatureName::Kind::Lua || n.feature != feature.name || !LuaTypes::isIdentifier(n.name) ||
                own.contains(n.name) || registry.find(n.name))
                continue;
            // The global and ui's field each declared (`ui.X = X` would read the deprecated global: a warning).
            const std::string doc =
                std::format("---**Needs `FEATURES {0}`**, which this program doesn't link: calling it raises an error.\n"
                            "---The {0} feature{1}.\n"
                            "---Add `{0}` to the program's FEATURES (`imlui_add_app(<target> ... FEATURES {0})`) to use "
                            "it (docs/features.md).\n"
                            "---@deprecated\n"
                            "---@type any\n",
                            feature.name, about);
            names += std::format("{0}{1} = nil\n{0}ui.{1} = nil\n\n", doc, n.name);
        }
    }
    if (!list.empty()) out += "--\n-- The features this program doesn't link:\n" + list;
    if (!names.empty()) out += "\n" + names;
    return out;
}

std::string luaOwnFeatureNames(const TypeRegistry& registry) {
    std::set<std::string, std::less<>> singletons;
    for (auto& [name, info] : registry.singletonTypes())
        singletons.insert(std::move(name));
    std::set<std::string, std::less<>> own;
    for (const FeatureName& n : declaredFeatureNames()) {
        if (n.kind != FeatureName::Kind::Lua || linkedFeature(n.feature)) continue;
        if (singletons.contains(n.name) || registry.find(n.name)) own.emplace(n.name);
    }
    std::string out;
    for (const std::string& name : own)
        out += name + "\n";
    return out;
}

std::string writeLuaDefinitions(const TypeRegistry& registry, const fs::path& dir, std::string_view prelude,
                                std::string_view plugin) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) return "can't create " + pathToUtf8Lossy(dir) + ": " + ec.message();
    if (std::string error = writeFile(dir / "imlui.lua", prelude); !error.empty()) return error;
    if (std::string error = writeFile(dir / "types.lua", luaTypeDefinitions(registry)); !error.empty()) return error;
    if (std::string error = writeFile(dir / "skin_tokens.lua", luaSkinTokenDefinitions(tokenSchemas())); !error.empty())
        return error;
    if (std::string error = writeFile(dir / "unlinked_features.lua", luaUnlinkedFeatureDefinitions(registry)); !error.empty())
        return error;
    if (std::string error = writeFile(dir / "own_names.txt", luaOwnFeatureNames(registry)); !error.empty())
        return error;
    return plugin.empty() ? std::string{} : writeFile(dir / "plugin.lua", plugin);
}

} // namespace imlui
