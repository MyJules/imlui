// Designs from Lua: `registerDesign(name, { base = ..., ... })` (ui.registerDesign, src/resources/imlui/_dsl/scripts.lua)
// builds an imlui::Design on a registered one and registers it under its own name, drawn by its base's skin
// (imlui.skin.registry's registerSkinAlias()), so `theme { design = name }` takes it as it takes a skin's.
//
// A Lua design is a snapshot: its base's Design copied when it is registered, the table's values over it (maps per key,
// scalars replaced), so re-registering the base later changes nothing in it. It belongs to the script: the host's
// reload (imlui.app.host_settings) saves and clears the Lua designs with the theme before the script runs again
// (saveLuaDesigns(), clearLuaDesigns()), which registers them anew, and puts them back when the reload fails
// (restoreLuaDesigns()). Designs registered in C++ are never touched, and a Lua design can't take one's name.
//
// The table's fields are checked with the theme table's checks (imlui.lua.theme_table), each problem reported as
// "registerDesign('<name>').<field>...: why" and the field skipped, as `theme {}` does; a problem with the call itself
// (a bad name, not a table, an unknown base, a C++ design's name) registers nothing.
export module imlui.lua.design_table;

import std;

import lua;
import lua.stack_guard;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.skin_tokens;
import imlui.theme.style_fields;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.lua.errors;
import imlui.lua.theme_table;
import imlui.skin;

export namespace imlui::luaui {

/// The fields a design table takes, sorted (what an unknown field's error lists).
[[nodiscard]] std::span<const std::string_view> designFields();

/// Registers the design table at `idx` under `name` (the Lua `registerDesign(name, t)`): checks the call, builds the
/// Design on its base (designFromTable's rules, docs/theming.md "Designs from Lua"), registers it with the theme layer
/// (registerDesign()) and its base's skin under its name (registerSkinAlias()), and remembers it as the script's.
/// Relative font names resolve against the folder of `script`; `source` is the script that registered it
/// (luaDesignSource(); "": not known). A field's problem is reported (reportError()) and the
/// field skipped; the error of a problem with the call itself is returned, and nothing is registered.
std::expected<void, std::string> registerLuaDesign(lua::State* state, int idx, std::string_view name,
                                                   std::string_view script, std::string_view source);

/// Whether `name` is a design a script registered (registerLuaDesign()).
[[nodiscard]] bool isLuaDesign(std::string_view name);
/// The Lua designs' names, in the order they were first registered.
[[nodiscard]] std::vector<std::string> luaDesignNames();
/// The script that registered Lua design `name` (registerLuaDesign()'s `source`, a full resource name); none for a C++
/// design, an unknown name, or a design whose registering script isn't known.
[[nodiscard]] std::optional<std::string> luaDesignSource(std::string_view name);

/// The Lua designs, saved by saveLuaDesigns(): each one's name, Design and skin.
struct SavedLuaDesign {
    std::string name;
    Design design;
    std::string skin;
    std::string script; ///< luaDesignSource()
};
using SavedLuaDesigns = std::vector<SavedLuaDesign>;
/// A copy of every Lua design, to put back with restoreLuaDesigns().
[[nodiscard]] SavedLuaDesigns saveLuaDesigns();
/// Unregisters every Lua design (their Designs and skin aliases). C++ designs stay.
void clearLuaDesigns();
/// Clears the Lua designs, then registers `saved` as they were.
void restoreLuaDesigns(SavedLuaDesigns saved);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

constexpr std::array<std::string_view, 14> designFieldNames{
    "base",  "colors", "dark", "fonts", "icons",  "imgui",  "label",
    "modes", "seed",   "shape", "spacing", "style", "tokens", "type",
};
constexpr std::array<std::string_view, 2> modeNames{"dark", "light"};
constexpr std::array<std::string_view, 4> modeFieldNames{"colors", "imgui", "seed", "tokens"};
constexpr std::array<std::string_view, 3> typeFieldNames{"lineHeight", "size", "weight"};

/// The Lua designs' names, in the order they were first registered. A name C++ took since (registerSkin() of that
/// name, which drops its alias) is the C++ design's from then on, not the script's: dropped here, so a reload doesn't
/// unregister it.
std::vector<std::string>& luaDesignOrder() {
    static std::vector<std::string> order;
    std::erase_if(order, [](const std::string& name) { return hasSkin(name); });
    return order;
}

/// The script each Lua design was registered from, by name (luaDesignSource()): as many as the Lua designs, cleared
/// with them.
std::map<std::string, std::string, std::less<>>& luaDesignScripts() {
    static std::map<std::string, std::string, std::less<>> scripts;
    return scripts;
}

/// `base`'s chain of bases (`base`, its base, ...) names `name`: `name` built on `base` would be its own ancestor.
bool baseChainHas(std::string_view base, std::string_view name) {
    std::string at{base};
    for (std::size_t steps = 0; !at.empty() && steps < 1000; ++steps) {
        if (at == name) return true;
        at = hasDesign(at) ? designFor(at).base : std::string{};
    }
    return false;
}

/// "a, b, c".
std::string joinedNames(std::span<const std::string_view> names) {
    std::string out;
    for (const std::string_view n : names)
        out += (out.empty() ? "" : ", ") + std::string{n};
    return out;
}

/// `[%a][%w_-]*`: a letter, then letters, digits, '_' or '-'.
bool isDesignName(std::string_view name) {
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    if (name.empty() || !letter(name.front())) return false;
    return std::ranges::all_of(name.substr(1), [&](char c) {
        return letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

/// What an unknown field of a design table may have meant: "" or "; ...".
std::string_view designFieldHint(std::string_view key) {
    if (key == "light") return "; a mode's values go in modes = { light = { ... }, dark = { ... } }";
    if (key == "defaultDark") return "; the design's default mode is dark = true | false | \"system\"";
    return {};
}

/// Reports every key of the table at `idx` that isn't in `known` ("<where>: unknown field 'x' (known: ...)"), with
/// `hint(key)` after the list when given.
void reportUnknownFields(lua::State* state, int idx, std::span<const std::string_view> known, std::string_view where,
                         std::string_view (*hint)(std::string_view) = nullptr) {
    lua::pushnil(state);
    while (lua::next(state, idx)) {
        if (lua::type(state, -2) != lua::Type::String)
            reportError(std::format("{}: keys must be field names, got '{}'", where, toDisplayString(state, -2)));
        else if (const std::string_view key = lua::tostring(state, -2); !std::ranges::contains(known, key))
            reportError(std::format("{}: unknown field '{}' (known: {}){}", where, key, joinedNames(known),
                                    hint ? hint(key) : std::string_view{}));
        lua::pop(state);
    }
}

/// `entries` with `name` set to `value`, replacing an entry of that name.
template <class Value>
void setEntry(std::vector<std::pair<std::string, Value>>& entries, const std::string& name, Value value) {
    std::erase_if(entries, [&](const auto& e) { return e.first == name; });
    entries.emplace_back(name, std::move(value));
}

/// What a design table's tokens are checked against: the design being made (its skin's tokens), its name and skin's.
struct DesignTokenTarget {
    const Design& design;
    std::string_view name;
    std::string_view skin;
};

/// `seed`, `colors`, `imgui` and `tokens` of the table at `idx` (a design's own or a mode's section of its `modes`).
DesignSection readDesignSection(lua::State* state, int idx, std::string_view where, const DesignTokenTarget& target) {
    DesignSection out;
    if (lua::getfield(state, idx, "seed") != lua::Type::Nil) {
        std::string problem;
        if (const std::optional<std::string> spec = colorSpecAt(state, lua::gettop(state), problem))
            out.seed = *spec;
        else
            reportError(std::format("{}.seed: invalid color '{}'{}", where, toDisplayString(state, -1), problem));
    }
    lua::pop(state);
    readColorSpecs(state, idx, ColorSpecKind::Roles, where, out.roles);
    readColorSpecs(state, idx, ColorSpecKind::Imgui, where, out.imgui);
    readTokens(state, idx, where, target.design, target.name, target.skin, out.tokens);
    return out;
}

/// `over`'s entries set in `section`, and removed from `modes` (the base's mode sections): a value both modes share
/// wins over a mode's own of the base, as the design's both-mode value comes after the base's in the precedence.
void mergeDesignSection(DesignSection& section, const DesignSection& over,
                        std::initializer_list<DesignSection*> modes) {
    if (!over.seed.empty()) {
        section.seed = over.seed;
        for (DesignSection* m : modes)
            m->seed.clear();
    }
    for (const auto& [name, spec] : over.roles) {
        setEntry(section.roles, name, spec);
        for (DesignSection* m : modes)
            std::erase_if(m->roles, [&](const auto& e) { return e.first == name; });
    }
    for (const auto& [name, spec] : over.imgui) {
        setEntry(section.imgui, name, spec);
        for (DesignSection* m : modes)
            std::erase_if(m->imgui, [&](const auto& e) { return e.first == name; });
    }
    for (const TokenOverride& o : over.tokens) {
        std::erase_if(section.tokens, [&](const TokenOverride& e) { return e.name == o.name; });
        section.tokens.push_back(o);
        for (DesignSection* m : modes)
            std::erase_if(m->tokens, [&](const TokenOverride& e) { return e.name == o.name; });
    }
}

/// The section `key` ("light" or "dark") of the `modes` table at `idx`, over the design's section of that mode.
void readModeSection(lua::State* state, int idx, const char* key, std::string_view where,
                     const DesignTokenTarget& target, DesignSection& mode) {
    const std::string at = std::format("{}.modes.{}", where, key);
    const lua::Type type = lua::getfield(state, idx, key);
    if (type == lua::Type::Table) {
        const int section = lua::gettop(state);
        reportUnknownFields(state, section, modeFieldNames, at);
        mergeDesignSection(mode, readDesignSection(state, section, at, target), {});
    } else if (type != lua::Type::Nil) {
        reportError(std::format(
            "{}: expected a table {{ seed = ..., colors = {{ ... }}, imgui = {{ ... }}, tokens = {{ ... }} }}", at));
    }
    lua::pop(state);
}

/// `modes = { light = { ... }, dark = { ... } }`: each mode's own seed, colors, ImGui colors and tokens.
void readModes(lua::State* state, int idx, std::string_view where, const DesignTokenTarget& target, Design& d) {
    const lua::Type type = lua::getfield(state, idx, "modes");
    if (type == lua::Type::Table) {
        const int modes = lua::gettop(state);
        reportUnknownFields(state, modes, modeNames, std::format("{}.modes", where));
        readModeSection(state, modes, "light", where, target, d.light);
        readModeSection(state, modes, "dark", where, target, d.dark);
    } else if (type != lua::Type::Nil) {
        reportError(std::format("{}.modes: expected a table {{ light = {{ ... }}, dark = {{ ... }} }}, got '{}'", where,
                                toDisplayString(state, -1)));
    }
    lua::pop(state);
}

/// `dark = true | false | "system"`: the design's default mode, which a theme's `dark` overrides.
void readDefaultMode(lua::State* state, int idx, std::string_view where, Design& d) {
    const lua::Type type = lua::getfield(state, idx, "dark");
    if (type == lua::Type::Boolean)
        d.mode = lua::toboolean(state, -1) ? DesignMode::Dark : DesignMode::Light;
    else if (type == lua::Type::String && lua::tostring(state, -1) == std::string_view{"system"})
        d.mode = DesignMode::System;
    else if (type != lua::Type::Nil)
        reportError(std::format(
            "{}.dark: expected a boolean or \"system\" (the design's default mode), got {}", where,
            type == lua::Type::Table ? std::string{"a table; a mode's values go in modes = { dark = { ... } }"}
                                     : std::format("'{}'", toDisplayString(state, -1))));
    lua::pop(state);
}

/// `type = { bodyMedium = { size = 15, lineHeight = 22, weight = "medium" } }` over the base's ramp.
void readTypeScale(lua::State* state, int idx, std::string_view where, TypeScale& scale) {
    const lua::Type type = lua::getfield(state, idx, "type");
    if (type == lua::Type::Table) {
        const int section = lua::gettop(state);
        lua::pushnil(state);
        while (lua::next(state, section)) {
            const std::string name = lua::type(state, -2) == lua::Type::String ? std::string{lua::tostring(state, -2)}
                                                                              : std::string{};
            const std::optional<TextStyle> style = name.empty() ? std::nullopt : textStyleFromName(name);
            const std::string at = std::format("{}.type.{}", where, name);
            if (!style) {
                std::vector<std::string_view> styles;
                for (const TextStyleInfo& info : baseTypeScale())
                    styles.push_back(info.name);
                reportError(std::format("{}.type: unknown text style '{}' (known: {})", where,
                                        toDisplayString(state, -2), joinedNames(styles)));
            } else if (!lua::istable(state, -1)) {
                reportError(std::format("{}: expected a table {{ size = ..., lineHeight = ..., weight = ... }}", at));
            } else {
                const int entry = lua::gettop(state);
                reportUnknownFields(state, entry, typeFieldNames, at);
                TextStyleInfo& info = scale[static_cast<std::size_t>(*style)];
                readNumber(state, entry, "size", info.size, 1.0f, maxTextPixels, at);
                readNumber(state, entry, "lineHeight", info.lineHeight, 0.0f, 2.0f * maxTextPixels, at);
                if (lua::getfield(state, entry, "weight") != lua::Type::Nil) {
                    const std::string_view weight =
                        lua::type(state, -1) == lua::Type::String ? lua::tostring(state, -1) : std::string_view{};
                    if (weight == "regular")
                        info.weight = Weight::Regular;
                    else if (weight == "medium")
                        info.weight = Weight::Medium;
                    else
                        reportError(std::format("{}.weight: expected \"regular\" or \"medium\", got '{}'", at,
                                                toDisplayString(state, -1)));
                }
                lua::pop(state);
            }
            lua::pop(state);
        }
    } else if (type != lua::Type::Nil) {
        reportError(std::format("{}.type: expected a table", where));
    }
    lua::pop(state);
}

/// `fonts` over the base's: each face, fallback list and named font the table sets, if its file exists.
void readDesignFonts(lua::State* state, int idx, std::string_view where, std::string_view script, FontSet& fonts) {
    FontSet read;
    readFonts(state, idx, read, script, where);
    const auto exists = [&](const std::string& key, const std::string& file) {
        if (fontFileExists(file)) return true;
        reportError(std::format("{}.fonts.{}: no font file '{}'", where, key, file));
        return false;
    };
    if (!read.regular.empty() && exists("regular", read.regular)) fonts.regular = read.regular;
    if (!read.medium.empty() && exists("medium", read.medium)) fonts.medium = read.medium;
    if (!read.fallback.empty()) {
        std::vector<std::string> fallback;
        for (const std::string& file : read.fallback)
            if (exists("fallback", file)) fallback.push_back(file);
        if (!fallback.empty()) fonts.fallback = std::move(fallback); // none there: the base's stay
    }
    for (const auto& [key, file] : read.named)
        if (exists(key, file)) fonts.named.insert_or_assign(key, file);
}

/// The Design the table at `idx` makes on `base` (a copy of its Design), drawn by skin `skinName`.
Design designFromTable(lua::State* state, int idx, std::string_view name, const std::string& baseName,
                       std::string_view skinName, std::string_view script) {
    const std::string where = std::format("registerDesign('{}')", name);
    Design d = designFor(baseName);
    d.base = baseName;
    d.label = std::string{name};
    reportUnknownFields(state, idx, designFieldNames, where, designFieldHint);

    if (lua::getfield(state, idx, "label") == lua::Type::String)
        d.label = std::string{lua::tostring(state, -1)};
    else if (lua::type(state, -1) != lua::Type::Nil)
        reportError(std::format("{}.label: expected a string, got '{}'", where, toDisplayString(state, -1)));
    lua::pop(state);

    // Colors and tokens: both modes' over the base's (and over the base's mode sections), then each mode's section.
    // The tokens are checked against the base's skin's (the design draws with it); kept as data, over the base's
    // computed defaults (Design::tokens, its skin's TokenSchema), so the design can be listed (tokensOf()).
    const DesignTokenTarget target{d, name, skinName};
    mergeDesignSection(d.both, readDesignSection(state, idx, where, target), {&d.light, &d.dark});
    readModes(state, idx, where, target, d);
    readDefaultMode(state, idx, where, d);

    if (lua::getfield(state, idx, "shape") == lua::Type::Table) {
        Theme::Shape shape = d.shape.value_or(Theme::Shape{});
        readShape(state, idx, where, shape);
        d.shape = shape;
    } else if (lua::type(state, -1) != lua::Type::Nil) {
        reportError(std::format("{}.shape: expected a table", where));
    }
    lua::pop(state);
    float spacing = std::numeric_limits<float>::quiet_NaN();
    readNumber(state, idx, "spacing", spacing, 0.0f, maxStyleValue, where);
    if (!std::isnan(spacing)) d.spacing = spacing;

    readTypeScale(state, idx, where, d.typeScale);
    readDesignFonts(state, idx, where, script, d.fonts);

    std::vector<IconAlias> icons;
    readIcons(state, idx, where, icons);
    for (IconAlias& alias : icons) {
        std::erase_if(d.icons, [&](const IconAlias& a) { return a.name == alias.name; });
        d.icons.push_back(std::move(alias));
    }
    std::vector<Theme::StyleOverride> style;
    readStyle(state, idx, where, style);
    for (Theme::StyleOverride& o : style) {
        std::erase_if(d.style, [&](const Theme::StyleOverride& s) { return s.name == o.name; });
        d.style.push_back(std::move(o));
    }
    return d;
}

/// The quoted names `theme { design = ... }` accepts, for an error.
std::string knownDesigns() {
    std::string out;
    for (const DesignName& d : designNames())
        out += (out.empty() ? "'" : ", '") + d.name + "'";
    return out;
}

/// Registers a Lua design and its skin alias, remembering it and the script it came from.
void addLuaDesign(const std::string& name, Design design, std::string_view skinName, std::string_view script) {
    registerDesign(name, std::move(design));
    (void)registerSkinAlias(name, skinName);
    if (!std::ranges::contains(luaDesignOrder(), name)) luaDesignOrder().push_back(name);
    luaDesignScripts().insert_or_assign(name, std::string{script});
}

} // namespace

std::span<const std::string_view> designFields() { return designFieldNames; }

std::expected<void, std::string> registerLuaDesign(lua::State* state, int idx, std::string_view name,
                                                   std::string_view script, std::string_view source) {
    idx = lua::absindex(state, idx);
    lua::StackGuard guard{state};
    if (!isDesignName(name))
        return std::unexpected{std::format(
            "registerDesign: '{}' isn't a design name (a letter, then letters, digits, '_' or '-')", name)};
    const std::string where = std::format("registerDesign('{}')", name);
    if (!lua::istable(state, idx))
        return std::unexpected{
            std::format("{}: expected a table {{ base = ..., ... }}, got {}", where, toDisplayString(state, idx))};
    if (hasSkin(name) || (hasDesign(name) && !isLuaDesign(name)))
        return std::unexpected{
            std::format("{}: '{}' is a design registered in C++; a Lua design needs a name of its own", where, name)};
    std::string baseName;
    if (lua::getfield(state, idx, "base") == lua::Type::String) baseName = std::string{lua::tostring(state, -1)};
    const std::string given = toDisplayString(state, -1);
    lua::pop(state);
    const std::optional<std::string> skinName = baseName.empty() ? std::nullopt : skinOf(baseName);
    if (!skinName)
        return std::unexpected{std::format("{}.base: unknown design '{}' (registered: {}; a Lua design is built on a "
                                           "design registered before it)",
                                           where, given, knownDesigns())};
    if (baseChainHas(baseName, name))
        return std::unexpected{std::format("{}.base: '{}' {}; a design can't be its own ancestor", where, baseName,
                                           baseName == name ? "is this design" : std::format("is built on '{}'", name))};
    Design design = designFromTable(state, idx, name, baseName, *skinName, script);
    addLuaDesign(std::string{name}, std::move(design), *skinName, source);
    return {};
}

bool isLuaDesign(std::string_view name) { return std::ranges::contains(luaDesignOrder(), name); }

std::vector<std::string> luaDesignNames() { return luaDesignOrder(); }

std::optional<std::string> luaDesignSource(std::string_view name) {
    if (!isLuaDesign(name)) return std::nullopt;
    const auto& scripts = luaDesignScripts();
    const auto it = scripts.find(name);
    if (it == scripts.end() || it->second.empty()) return std::nullopt;
    return it->second;
}

SavedLuaDesigns saveLuaDesigns() {
    SavedLuaDesigns saved;
    for (const std::string& name : luaDesignOrder())
        if (hasDesign(name))
            saved.push_back({name, designFor(name), skinOf(name).value_or(std::string{}),
                             luaDesignSource(name).value_or(std::string{})});
    return saved;
}

void clearLuaDesigns() {
    for (const std::string& name : luaDesignOrder()) {
        (void)unregisterDesign(name);
        (void)removeSkinAlias(name);
    }
    luaDesignOrder().clear();
    luaDesignScripts().clear();
}

void restoreLuaDesigns(SavedLuaDesigns saved) {
    clearLuaDesigns();
    for (SavedLuaDesign& s : saved)
        if (!s.skin.empty() && hasSkin(s.skin)) addLuaDesign(s.name, std::move(s.design), s.skin, s.script);
}

} // namespace imlui::luaui
