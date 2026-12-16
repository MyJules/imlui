// Conversion between Lua theme tables and imlui::Theme / Scheme.
export module imlui.lua.theme_table;

import std;

import imgui;
import lua;
import lua.stack_guard;
import imlui.color;
import imlui.log;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.theme_for;
import imlui.theme.color_spec;
import imlui.theme.style_fields;
import imlui.theme.system_colors;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.resources.name;
import imlui.skin;
import imlui.types.lua_convert;
import imlui.ui.enum_names;

export namespace imlui::luaui {

/// Builds a Theme from a Lua table (see docs in src/resources/imlui/_dsl/scripts.lua `ui.theme`). Relative font names
/// resolve against the folder of `script` (a full resource name, the script that declared the theme; see readFonts()).
/// The theme starts from its design's starting values (imlui.theme.theme_for: its seed, mode, roles, ImGui colors,
/// shape and spacing), then takes the table's own.
Theme themeFromTable(lua::State* state, int idx, std::string_view script = {});

// The readers the theme table shares with a design table (imlui.lua.design_table). Each reads one field of the table at
// `idx` into its target, reporting what it can't take as "<where>.<field>...: why" (`where`: "theme",
// "registerDesign('ocean')") and leaving the target's value for it as it was. An absent field changes nothing.

/// The `fonts` field (names only; nothing is loaded), reporting malformed entries. A relative name (`fonts/Inter.ttf`)
/// is resolved against the folder of `script`; full names are normalized. A name that doesn't resolve (or any relative
/// name without `script`) is kept as given, so loading it reports it as invalid.
void readFonts(lua::State* state, int idx, FontSet& fonts, std::string_view script = {},
               std::string_view where = "theme");
/// Field `key` when it is a number in lo..hi.
void readNumber(lua::State* state, int idx, const char* key, float& out, float lo, float hi, std::string_view where);
/// `shape = { extraSmall = 4, ... }`: the radii it sets.
void readShape(lua::State* state, int idx, std::string_view where, Theme::Shape& shape);
/// `style = { FrameRounding = 6, ItemSpacing = { 8, 4 } }`, appended.
void readStyle(lua::State* state, int idx, std::string_view where, std::vector<Theme::StyleOverride>& style);
/// `tokens = { controlHeight = 40, neutralBackground1 = "#000000", ... }`, appended: each checked against the tokens
/// of `design` (the shared ones and its skin's, Design::skinTokens), named `designName` and drawn by skin `skinName` in
/// messages. A token another registered skin declares is reported as that skin's. A Color token's value is kept as its
/// color spec (a table {r, g, b, a} as hex), resolved when the theme is applied.
void readTokens(lua::State* state, int idx, std::string_view where, const Design& design, std::string_view designName,
                std::string_view skinName, std::vector<TokenOverride>& tokens);
/// `icons = { close = "dismiss" }`, appended.
void readIcons(lua::State* state, int idx, std::string_view where, std::vector<IconAlias>& icons);
/// Reports every key of the table at `idx` (an absolute index) that isn't in `known` ("<where>: unknown field 'x'
/// (known: ...)"), with `hint(key)` after the list when given.
void reportUnknownFields(lua::State* state, int idx, std::span<const std::string_view> known, std::string_view where,
                         std::string_view (*hint)(std::string_view) = nullptr);
/// "a, b, c".
[[nodiscard]] std::string joinedNames(std::span<const std::string_view> names);

/// What readColorSpecs() reads: color roles (`colors`) or raw ImGui colors (`imgui`).
enum class ColorSpecKind { Roles, Imgui };
/// `colors = { primary = "#FF5722" }` (Roles) or `imgui = { WindowBg = "surface" }` (Imgui) as color specs, appended:
/// a string that is a color spec as given, a table {r, g, b, a} as hex. An unknown role or ImGuiCol name, or a value
/// that isn't a color, is reported and skipped.
void readColorSpecs(lua::State* state, int idx, ColorSpecKind kind, std::string_view where,
                    std::vector<std::pair<std::string, std::string>>& specs);
/// The color spec at `i` as text (a hex color, a role, "role/alpha"; a table {r, g, b, a} as hex), or nothing, with
/// why in `problem` (": <why>", or "" when there's nothing to add).
std::optional<std::string> colorSpecAt(lua::State* state, int i, std::string& problem);

/// Pushes { primary = "#RRGGBB", ... } for `s`.
void pushScheme(lua::State* state, const Scheme& s);

/// Pushes the tokens design `design` (a registered one) takes, as `tokensOf(design)` gives them: the shared ones, then
/// its skin's (Design::skinTokens), then the linked features' (registerFeatureTokens()), each `{ name, kind = "number"
/// | "boolean" | "enum" | "color", skin = <the skin's name, nil for a shared one>, feature = <a feature token's>, min, max (a number's), choices (an enum's), doc, default = { light = v, dark = v },
/// value = v }`: `default` what a theme with the design and no `tokens` of its own has in each mode (themeFor()),
/// `value` the theme in effect's when its design is `design` (else nil). Colors as "#RRGGBBAA", an enum as its choice's
/// name.
void pushTokenList(lua::State* state, std::string_view design);
/// pushScheme() of the current theme's scheme (`ui.scheme()`). The table is built once per theme
/// (themeGeneration()) and kept in the registry; each call pushes a copy of it, so a script that changes the table
/// it got changes nothing the next call returns.
void pushCurrentScheme(lua::State* state);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

/// The fields a theme table takes, sorted (what reportUnknownFields() lists).
constexpr std::array<std::string_view, 16> themeFieldNames{
    "colors", "dark",  "design",  "dynamicColor",  "fontScale", "fonts", "highContrast", "icons",
    "imgui",  "preset", "reducedMotion", "seed", "shape", "spacing", "style", "tokens",
};

/// What an unknown field of a theme table may have meant: "" or "; ...".
std::string_view themeFieldHint(std::string_view key) {
    if (key == "base" || key == "label" || key == "modes" || key == "type")
        return "; it is a design's field: registerDesign takes it, and the theme names the design";
    return {};
}

/// A style value as a float for styleValueProblem(): narrowed by toFloat (a double beyond the float range would be
/// undefined behavior to cast; it clamps, so 1e300 is reported as too large rather than not finite), but NaN stays
/// NaN, to be reported (toFloat reads it as 0).
float styleFloat(double v) { return std::isnan(v) ? std::numeric_limits<float>::quiet_NaN() : toFloat(v); }

/// The color at `i`: a string may be hex, a role name or "role/alpha" (roles resolve against `scheme`); a table is
/// {r, g, b, a}.
std::optional<Color> schemeColorAt(lua::State* state, int i, const Scheme& scheme) {
    if (lua::type(state, i) == lua::Type::String) return resolveColor(lua::tostring(state, i), scheme);
    if (lua::type(state, i) == lua::Type::Table) return Node::colorFromTable(state, i);
    return std::nullopt;
}

/// ": <why>" for a string at `i` that isn't a color spec (colorSpecProblem), else nothing.
std::string problemOf(lua::State* state, int i) {
    if (lua::type(state, i) != lua::Type::String) return {};
    const std::string problem = colorSpecProblem(lua::tostring(state, i));
    return problem.empty() ? problem : ": " + problem;
}

/// Calls body(sectionIndex) with the section `key` of the table at `idx` (`colors`, `shape`, ...) when it is a table.
/// Absent is fine; another value is reported ("<where>.<key>: expected a table").
template <class Body>
void withSection(lua::State* state, int idx, const char* key, std::string_view where, const Body& body) {
    const lua::Type type = lua::getfield(state, idx, key);
    if (type == lua::Type::Table)
        body(lua::gettop(state));
    else if (type != lua::Type::Nil)
        reportError(std::format("{}.{}: expected a table", where, key));
    lua::pop(state);
}

/// withSection() over the section's entries: entry(name) for each one with a string key, with its value on top of
/// the stack (entry() leaves the stack as it found it). Another key is reported ("<where>.<key>: keys must be
/// <keysAre>") and skipped.
template <class Entry>
void forEachEntry(lua::State* state, int idx, const char* key, std::string_view where, std::string_view keysAre,
                  const Entry& entry) {
    withSection(state, idx, key, where, [&](int section) {
        lua::pushnil(state);
        while (lua::next(state, section)) {
            // lua::tostring would convert a number key in place, which breaks lua::next.
            if (lua::type(state, -2) == lua::Type::String)
                entry(std::string{lua::tostring(state, -2)});
            else
                reportError(std::format("{}.{}: keys must be {}", where, key, keysAre));
            lua::pop(state);
        }
    });
}

/// The quoted names, comma-separated: "'fluent', 'material'".
std::string quotedList(const std::vector<std::string>& names) {
    std::string out;
    for (const auto& name : names)
        out += (out.empty() ? "'" : ", '") + name + "'";
    return out;
}

/// Theme field `key`, a boolean, or "system" (the default): nothing then. Another value is reported.
std::optional<bool> readFollowing(lua::State* state, int idx, const char* key) {
    std::optional<bool> value;
    const lua::Type type = lua::getfield(state, idx, key);
    if (type == lua::Type::Boolean)
        value = lua::toboolean(state, -1);
    else if (type != lua::Type::Nil &&
             !(type == lua::Type::String && lua::tostring(state, -1) == std::string_view{"system"}))
        reportError(std::format("theme.{}: expected a boolean or \"system\", got '{}'", key, toDisplayString(state, -1)));
    lua::pop(state);
    return value;
}

/// design, preset, dark, reducedMotion, seed, dynamicColor, spacing and fontScale, then the scheme they make. The design's starting
/// values come first (its shape and spacing, its mode, its seed), the table's own over them.
void readBase(lua::State* state, int idx, Theme& t) {
    // A design names a registered skin (one the program's build chose, or the app's own) or a design built on one (a
    // Lua design, registerDesign); another one would draw the default design while the theme claims something else,
    // so it's reported and the theme keeps the default.
    if (lua::getfield(state, idx, "design") != lua::Type::Nil) {
        if (lua::type(state, -1) == lua::Type::String && skinOf(lua::tostring(state, -1))) {
            t.design = std::string{lua::tostring(state, -1)};
        } else if (hasAnySkin()) {
            std::vector<std::string> known;
            for (const DesignName& d : designNames())
                known.push_back(d.name);
            reportError("theme.design: unknown design '" + toDisplayString(state, -1) + "' (registered: " +
                        quotedList(known) +
                        "; the program's build links only the skins it chose, imlui_add_app's SKINS; register a Lua "
                        "design with registerDesign before the theme names it): using '" +
                        t.design + "'");
        }
    }
    lua::pop(state);
    // A preset is one of ImGui's style sources; another name would silently pick Material.
    if (lua::getfield(state, idx, "preset") != lua::Type::Nil) {
        if (LuaConvert<ThemePreset>::check(state, -1)) {
            t.preset = LuaConvert<ThemePreset>::get(state, -1);
        } else {
            std::string known;
            for (const auto& [value, name] : EnumNames<ThemePreset>::values)
                known += (known.empty() ? "'" : ", '") + std::string{name} + "'";
            reportError("theme.preset: unknown preset '" + toDisplayString(state, -1) + "' (one of: " + known + ")");
        }
    }
    lua::pop(state);
    const Design& design = designFor(t.design);
    applyDesignMetrics(t);
    // dark = "system": the OS's light or dark mode (dark when it doesn't say). Another string would be a typo that
    // toboolean() reads as dark. No `dark`: the design's default mode, if it has one.
    if (const lua::Type type = lua::getfield(state, idx, "dark"); type == lua::Type::String) {
        if (lua::tostring(state, -1) == std::string_view{"system"}) {
            t.systemDark = true;
            t.dark = systemColors().dark.value_or(true);
        } else {
            reportError("theme.dark: expected a boolean or \"system\", got '" + toDisplayString(state, -1) + "'");
        }
    } else if (type != lua::Type::Nil) {
        t.dark = lua::toboolean(state, -1);
    } else if (const std::optional<DesignDark> mode = designDark(design, systemColors().dark)) {
        t.dark = mode->dark;
        t.systemDark = mode->system;
    }
    lua::pop(state);
    // A design with a seed of its own starts from it (Fluent: its web brand, #0F6CBD, so its brand ramp is Fluent's),
    // its mode's when it has one for the theme's mode.
    if (const std::optional<Color> seed = designSeed(design, t.dark)) t.seed = *seed;
    // The seed has no scheme of its own yet, so its roles come from the current theme.
    if (lua::getfield(state, idx, "seed") != lua::Type::Nil) {
        if (auto c = schemeColorAt(state, lua::gettop(state), theme().scheme))
            t.seed = *c;
        else
            reportError("theme: invalid seed color '" + toDisplayString(state, -1) + "'" +
                        problemOf(state, lua::gettop(state)));
    }
    lua::pop(state);
    if (const std::optional<bool> reduced = readFollowing(state, idx, "reducedMotion")) t.reducedMotion = *reduced;
    if (const lua::Type type = lua::getfield(state, idx, "dynamicColor"); type == lua::Type::Boolean)
        t.dynamicColor = lua::toboolean(state, -1);
    else if (type != lua::Type::Nil)
        reportError("theme.dynamicColor: expected a boolean, got '" + toDisplayString(state, -1) + "'");
    lua::pop(state);
    readNumber(state, idx, "spacing", t.spacing, 0.0f, maxStyleValue, "theme");
    readNumber(state, idx, "fontScale", t.fontScale, minFontScale, maxFontScale, "theme");
    // Dynamic color where the OS has it: the system's palettes make the scheme, and its primary color (accent1 at
    // tone 40, light primary) is the seed, so a design that takes the seed (Fluent's brand) follows the system too.
    if (const auto& palettes = systemColors().palettes; t.dynamicColor && palettes) {
        t.seed = palettes->accent1.tone(40);
        t.scheme = schemeFromPalettes(*palettes, t.dark);
        t.dynamicPrimary = t.scheme.primary;
    } else {
        t.scheme = generateScheme(t.seed, t.dark);
    }
}

/// Role overrides: colors = { primary = "#...", surface = "#..." }. Role names in the values refer to `generated`.
void readColors(lua::State* state, int idx, Theme& t, const Scheme& generated) {
    forEachEntry(state, idx, "colors", "theme", "role names", [&](const std::string& role) {
        Color* target = findRole(t.scheme, role);
        auto c = schemeColorAt(state, lua::gettop(state), generated);
        if (!target)
            reportError("theme.colors: unknown role '" + role + "'");
        else if (!c)
            reportError("theme.colors." + role + ": invalid color" + problemOf(state, lua::gettop(state)));
        else
            *target = *c;
    });
}

/// Raw ImGui color overrides: imgui = { WindowBg = "#..." }. Role names in the values refer to `generated`.
void readImguiColors(lua::State* state, int idx, Theme& t, const Scheme& generated) {
    forEachEntry(state, idx, "imgui", "theme", "ImGuiCol names", [&](const std::string& name) {
        int ci = imguiColorIndex(name);
        auto c = schemeColorAt(state, lua::gettop(state), generated);
        if (ci < 0)
            reportError("theme.imgui: unknown ImGuiCol '" + name + "'");
        else if (!c)
            reportError("theme.imgui." + name + ": invalid color" + problemOf(state, lua::gettop(state)));
        else
            t.imguiColors.emplace_back(ci, *c);
    });
}

} // namespace

void readNumber(lua::State* state, int idx, const char* key, float& out, float lo, float hi, std::string_view where) {
    lua::Type type = lua::getfield(state, idx, key);
    if (type == lua::Type::Number) {
        const double v = lua::tonumber(state, -1);
        if (v >= static_cast<double>(lo) && v <= static_cast<double>(hi))
            out = static_cast<float>(v); // not NaN
        else
            type = lua::Type::None;
    }
    if (type != lua::Type::Number && type != lua::Type::Nil)
        reportError(std::format("{}.{}: expected a number in {}..{}", where, key, lo, hi));
    lua::pop(state);
}

void readShape(lua::State* state, int idx, std::string_view where, Theme::Shape& shape) {
    const std::string at = std::format("{}.shape", where);
    withSection(state, idx, "shape", where, [&](int s) {
        for (auto [key, radius] : {std::pair{"extraSmall", &shape.extraSmall}, std::pair{"small", &shape.small},
                                   std::pair{"medium", &shape.medium}, std::pair{"large", &shape.large},
                                   std::pair{"extraLarge", &shape.extraLarge}})
            readNumber(state, s, key, *radius, 0.0f, maxStyleValue, at);
    });
}

void readStyle(lua::State* state, int idx, std::string_view where, std::vector<Theme::StyleOverride>& style) {
    forEachEntry(state, idx, "style", where, "ImGuiStyle field names", [&](const std::string& name) {
        // A number sets both components; a table needs both, {x, y} (a missing y used to become 0).
        std::optional<ImVec2> value;
        if (lua::type(state, -1) == lua::Type::Number) {
            const float v = styleFloat(lua::tonumber(state, -1));
            value = ImVec2{v, v};
        } else if (lua::istable(state, -1)) {
            const bool x = lua::rawgeti(state, -1, 1) == lua::Type::Number;
            const bool y = lua::rawgeti(state, -2, 2) == lua::Type::Number;
            if (x && y) value = ImVec2{styleFloat(lua::tonumber(state, -2)), styleFloat(lua::tonumber(state, -1))};
            lua::pop(state, 2);
        }
        if (!isStyleField(name)) {
            reportError(std::format("{}.style: unknown ImGuiStyle field '{}'", where, name));
        } else if (!value) {
            reportError(std::format("{}.style.{}: expected a number or {{x, y}}", where, name));
        } else if (const std::string problem = styleValueProblem(name, *value); !problem.empty()) {
            reportError(std::format("{}.style.{}: {}", where, name, problem));
        } else {
            style.push_back({name, *value});
        }
    });
}

void readTokens(lua::State* state, int idx, std::string_view where, const Design& design, std::string_view designName,
                std::string_view skinName, std::vector<TokenOverride>& tokens) {
    forEachEntry(state, idx, "tokens", where, "token names", [&](const std::string& name) {
        const TokenSpec* spec = findToken(design, name);
        if (!spec && isUnlinkedFeatureToken(name)) {
            // A feature this program doesn't link (a design shared with a program that does): ignored, said once.
            static std::set<std::string, std::less<>> warned;
            if (warned.insert(name).second)
                log::warn("{}.tokens: '{}' is a token of the feature '{}', which this program doesn't link: ignored",
                          where, name, name.substr(0, name.find('.')));
            return;
        }
        if (!spec) {
            // Another skin's token: say whose, rather than list this design's.
            for (const TokenSchema* schema : tokenSchemas())
                if (schema != design.skinTokens && findToken(schema->specs, name)) {
                    reportError(std::format("{}.tokens: unknown token '{}' for design '{}' (skin '{}'); it is a token "
                                            "of skin '{}'",
                                            where, name, designName, skinName, schema->skin));
                    return;
                }
            std::string known;
            for (const TokenSpec& s : sharedTokenSpecs())
                known += (known.empty() ? "" : ", ") + std::string{s.name};
            if (design.skinTokens)
                for (const TokenSpec& s : design.skinTokens->specs)
                    known += ", " + std::string{s.name};
            for (const FeatureTokens& f : featureTokens())
                for (const TokenSpec& s : f.specs)
                    known += ", " + std::string{s.name};
            reportError(std::format("{}.tokens: unknown token '{}' (known: {})", where, name, known));
            return;
        }
        // A value of another Lua type (a function, a table for a token that isn't a color) reads as NaN, which every
        // token rejects with what it expects.
        TokenValue value = std::numeric_limits<float>::quiet_NaN();
        std::string problem;
        switch (lua::type(state, -1)) {
        case lua::Type::Number: value = styleFloat(lua::tonumber(state, -1)); break;
        case lua::Type::Boolean: value = lua::toboolean(state, -1); break;
        case lua::Type::String: value = std::string{lua::tostring(state, -1)}; break;
        case lua::Type::Table:
            if (spec->kind == TokenKind::Color)
                if (const std::optional<std::string> hex = colorSpecAt(state, lua::gettop(state), problem))
                    value = *hex;
            break;
        default: break;
        }
        if (const std::string why = tokenValueProblem(*spec, value); !why.empty())
            reportError(std::format("{}.tokens.{}: {}", where, name, why));
        else
            tokens.push_back({name, std::move(value)});
    });
}

void readIcons(lua::State* state, int idx, std::string_view where, std::vector<IconAlias>& icons) {
    forEachEntry(state, idx, "icons", where, "icon names", [&](const std::string& name) {
        if (name.empty() || name.find(':') != std::string::npos) {
            reportError(std::format("{}.icons: '{}' isn't a plain icon name (an alias can't name a pack)", where, name));
            return;
        }
        if (lua::type(state, -1) != lua::Type::String) {
            reportError(std::format(
                "{}.icons.{}: expected an icon name such as \"dismiss\" or \"material:close\", got '{}'", where, name,
                toDisplayString(state, -1)));
            return;
        }
        std::string target{lua::tostring(state, -1)};
        const std::size_t colon = target.find(':');
        if (target.empty() ||
            (colon != std::string::npos && (colon == 0 || colon + 1 == target.size() ||
                                             target.find(':', colon + 1) != std::string::npos))) {
            reportError(std::format("{}.icons.{}: '{}' isn't an icon name (a name such as \"dismiss\", or "
                                    "\"<pack>:<name>\")",
                                    where, name, target));
            return;
        }
        icons.push_back({name, std::move(target)});
    });
}

std::optional<std::string> colorSpecAt(lua::State* state, int i, std::string& problem) {
    problem.clear();
    if (lua::type(state, i) == lua::Type::String) {
        const std::string_view spec = lua::tostring(state, i);
        if (const std::string why = colorSpecProblem(spec); !why.empty()) {
            problem = ": " + why;
            return std::nullopt;
        }
        return std::string{spec};
    }
    if (lua::type(state, i) == lua::Type::Table)
        if (const std::optional<Color> c = Node::colorFromTable(state, i)) return toHex(*c);
    return std::nullopt;
}

void readColorSpecs(lua::State* state, int idx, ColorSpecKind kind, std::string_view where,
                    std::vector<std::pair<std::string, std::string>>& specs) {
    const bool roles = kind == ColorSpecKind::Roles;
    const char* key = roles ? "colors" : "imgui";
    forEachEntry(state, idx, key, where, roles ? "role names" : "ImGuiCol names", [&](const std::string& name) {
        Scheme probe;
        std::string problem;
        const std::optional<std::string> spec = colorSpecAt(state, lua::gettop(state), problem);
        if (roles ? findRole(probe, name) == nullptr : imguiColorIndex(name) < 0) {
            reportError(std::format("{}.{}: unknown {} '{}'", where, key, roles ? "role" : "ImGuiCol", name));
        } else if (!spec) {
            reportError(std::format("{}.{}.{}: invalid color{}", where, key, name, problem));
        } else {
            std::erase_if(specs, [&](const auto& entry) { return entry.first == name; });
            specs.emplace_back(name, *spec);
        }
    });
}

Theme themeFromTable(lua::State* state, int idx, std::string_view script) {
    idx = lua::absindex(state, idx);
    lua::StackGuard guard{state};
    Theme t;
    reportUnknownFields(state, idx, themeFieldNames, "theme", themeFieldHint);
    readBase(state, idx, t);
    // `colors` / `imgui` role names refer to this table's generated scheme, before overrides: the design's first, then
    // the table's.
    const Scheme generated = t.scheme;
    applyDesignColors(t, generated);
    readShape(state, idx, "theme", t.shape);
    readColors(state, idx, t, generated);
    readImguiColors(state, idx, t, generated);
    readStyle(state, idx, "theme", t.style);
    readTokens(state, idx, "theme", designFor(t.design), t.design, skinOf(t.design).value_or(t.design), t.tokens);
    readFonts(state, idx, t.fonts, script);
    readIcons(state, idx, "theme", t.icons);
    const std::optional<bool> contrast = readFollowing(state, idx, "highContrast");
    applyContrast(t, !contrast ? ContrastChoice::System : *contrast ? ContrastChoice::On : ContrastChoice::Off);
    return t;
}

void reportUnknownFields(lua::State* state, int idx, std::span<const std::string_view> known, std::string_view where,
                         std::string_view (*hint)(std::string_view)) {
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

std::string joinedNames(std::span<const std::string_view> names) {
    std::string out;
    for (const std::string_view n : names)
        out += (out.empty() ? "" : ", ") + std::string{n};
    return out;
}

void readFonts(lua::State* state, int idx, FontSet& fonts, std::string_view script, std::string_view where) {
    idx = lua::absindex(state, idx);
    lua::StackGuard guard{state};
    const auto name = [&](int at) -> std::string {
        const std::string_view given = lua::tostring(state, at);
        if (const auto full = script.empty() ? normalizeName(given) : resolveName(script, given)) return *full;
        return std::string{given};
    };
    // fonts = { regular = "app:/...", medium = ..., fallback = { ... }, mono = "app:/..." }. Only the names are
    // read here; native.setTheme loads the fonts (loadFontSet()).
    const lua::Type type = lua::getfield(state, idx, "fonts");
    if (type == lua::Type::Nil) return;
    if (type != lua::Type::Table) {
        reportError(std::format("{}.fonts: expected a table", where));
        return;
    }
    const int ft = lua::gettop(state);
    lua::pushnil(state);
    while (lua::next(state, ft)) {
        if (lua::type(state, -2) != lua::Type::String) {
            reportError(std::format("{}.fonts: keys must be font names", where));
            lua::pop(state);
            continue;
        }
        std::string key{lua::tostring(state, -2)};
        const bool isName = lua::type(state, -1) == lua::Type::String;
        if (key == "fallback") {
            if (isName) {
                fonts.fallback.push_back(name(-1));
            } else if (lua::istable(state, -1)) {
                // To the largest index: a nil entry is reported, and the names after it still count.
                const lua::Integer n = lua::lastIndex(state, -1);
                for (lua::Integer i = 1; i <= n; ++i) {
                    if (lua::rawgeti(state, -1, i) == lua::Type::String)
                        fonts.fallback.push_back(name(-1));
                    else
                        reportError(std::format("{}.fonts.fallback[{}]: expected a resource name", where, i));
                    lua::pop(state);
                }
            } else {
                reportError(std::format("{}.fonts.fallback: expected a resource name or a list of them", where));
            }
        } else if (!isName) {
            reportError(
                std::format("{}.fonts.{}: expected a resource name such as \"app:/fonts/Inter.ttf\"", where, key));
        } else if (key == "regular") {
            fonts.regular = name(-1);
        } else if (key == "medium") {
            fonts.medium = name(-1);
        } else {
            fonts.named.insert_or_assign(std::move(key), name(-1));
        }
        lua::pop(state);
    }
}

void pushScheme(lua::State* state, const Scheme& s) {
    lua::createtable(state, 0, static_cast<int>(roles().size()));
    for (const auto& r : roles()) {
        lua::pushstring(state, r.name);
        lua::pushstring(state, toHex(s.*r.member));
        lua::rawset(state, -3);
    }
}

namespace {

/// The linked features' tokens with values (registerFeatureTokens()'s `values`), as pushTokenList() lists them.
std::vector<const FeatureTokens*> listedFeatures() {
    std::vector<const FeatureTokens*> out;
    for (const FeatureTokens& f : featureTokens())
        if (f.values) out.push_back(&f);
    return out;
}

/// The values of every token of `t`'s design, in pushTokenList()'s order: the shared ones (designTokens()), then its
/// skin's (resolveSkinTokens()), then the linked features' (each feature's look under `t`; a feature whose values
/// don't match its specs ends the list).
std::vector<TokenValue> listedTokenValues(const Theme& t, const TokenSchema* schema) {
    std::vector<TokenValue> out;
    const SkinTokens shared = designTokens(t);
    for (const TokenField<SkinTokens>& f : sharedTokenFields())
        out.push_back(tokenValueOf(f.spec, f.get(shared)));
    if (schema) {
        const std::vector<TokenResolved> values = resolveSkinTokens(t);
        for (std::size_t i = 0; i < schema->specs.size() && i < values.size(); ++i)
            out.push_back(tokenValueOf(schema->specs[i], values[i]));
        if (values.size() != schema->specs.size()) return out;
    }
    for (const FeatureTokens* f : listedFeatures()) {
        const std::vector<TokenResolved> values = f->values(t);
        if (values.size() != f->specs.size()) break;
        for (std::size_t i = 0; i < values.size(); ++i)
            out.push_back(tokenValueOf(f->specs[i], values[i]));
    }
    return out;
}

void pushTokenValue(lua::State* state, const TokenValue& v) {
    if (const float* f = std::get_if<float>(&v))
        lua::pushnumber(state, static_cast<double>(*f));
    else if (const bool* b = std::get_if<bool>(&v))
        lua::pushboolean(state, *b);
    else
        lua::pushstring(state, std::get<std::string>(v));
}

std::string_view tokenKindName(TokenKind kind) {
    switch (kind) {
    case TokenKind::Number: return "number";
    case TokenKind::Bool: return "boolean";
    case TokenKind::Enum: return "enum";
    case TokenKind::Color: return "color";
    }
    return "number";
}

} // namespace

void pushTokenList(lua::State* state, std::string_view design) {
    const Design& d = designFor(design);
    const TokenSchema* schema = d.skinTokens;
    std::vector<std::pair<const TokenSpec*, std::string_view>> specs; // each with its skin ("" shared)
    for (const TokenSpec& spec : sharedTokenSpecs())
        specs.emplace_back(&spec, std::string_view{});
    if (schema)
        for (const TokenSpec& spec : schema->specs)
            specs.emplace_back(&spec, schema->skin);
    const std::size_t skinEnd = specs.size(); // the features' after: `feature` names their feature
    for (const FeatureTokens* f : listedFeatures())
        for (const TokenSpec& spec : f->specs)
            specs.emplace_back(&spec, f->feature);
    const std::vector<TokenValue> light = listedTokenValues(themeFor(design, false), schema);
    const std::vector<TokenValue> dark = listedTokenValues(themeFor(design, true), schema);
    const bool current = theme().design == design;
    const std::vector<TokenValue> now = current ? listedTokenValues(theme(), schema) : std::vector<TokenValue>{};
    // A skin's tokens come with values only when its schema's defaults give one for each (resolveSkinTokens() gives
    // none otherwise, and the skin draws with its own): without values, they aren't listed.
    std::size_t listed = std::min({specs.size(), light.size(), dark.size()});
    if (current) listed = std::min(listed, now.size());
    if (listed < specs.size())
        log::warn("tokensOf('{}'): skin '{}' gives no values for its {} tokens (its TokenSchema's defaults are missing "
                  "or of another size); they aren't listed",
                  design, schema ? schema->skin : std::string_view{}, specs.size() - listed);
    lua::createtable(state, static_cast<int>(listed), 0);
    for (std::size_t i = 0; i < listed; ++i) {
        const auto& [spec, skin] = specs[i];
        lua::createtable(state, 0, 9);
        lua::pushstring(state, spec->name);
        lua::setfield(state, -2, "name");
        lua::pushstring(state, tokenKindName(spec->kind));
        lua::setfield(state, -2, "kind");
        if (!skin.empty()) {
            lua::pushstring(state, skin);
            lua::setfield(state, -2, i < skinEnd ? "skin" : "feature");
        }
        if (spec->kind == TokenKind::Number) {
            lua::pushnumber(state, static_cast<double>(spec->min));
            lua::setfield(state, -2, "min");
            lua::pushnumber(state, static_cast<double>(spec->max));
            lua::setfield(state, -2, "max");
        }
        if (spec->kind == TokenKind::Enum) {
            lua::createtable(state, static_cast<int>(spec->choices.size()), 0);
            for (std::size_t c = 0; c < spec->choices.size(); ++c) {
                lua::pushstring(state, spec->choices[c]);
                lua::rawseti(state, -2, static_cast<lua::Integer>(c + 1));
            }
            lua::setfield(state, -2, "choices");
        }
        lua::pushstring(state, spec->doc);
        lua::setfield(state, -2, "doc");
        lua::createtable(state, 0, 2);
        pushTokenValue(state, light[i]);
        lua::setfield(state, -2, "light");
        pushTokenValue(state, dark[i]);
        lua::setfield(state, -2, "dark");
        lua::setfield(state, -2, "default");
        if (current) {
            pushTokenValue(state, now[i]);
            lua::setfield(state, -2, "value");
        }
        lua::rawseti(state, -2, static_cast<lua::Integer>(i + 1));
    }
}

namespace {

/// Its address keys pushCurrentScheme()'s cache in the registry: { [1] = theme generation, [2] = scheme table }.
const char schemeCacheKey = 0;

} // namespace

void pushCurrentScheme(lua::State* state) {
    const auto generation = static_cast<lua::Integer>(themeGeneration());
    lua::rawgetp(state, lua::registryIndex, &schemeCacheKey);
    bool current = false;
    if (lua::istable(state, -1)) {
        current = lua::rawgeti(state, -1, 1) == lua::Type::Number && lua::tointeger(state, -1) == generation;
        lua::pop(state);
    }
    if (!current) {
        lua::pop(state);
        lua::createtable(state, 2, 0);
        lua::pushinteger(state, generation);
        lua::rawseti(state, -2, 1);
        pushScheme(state, theme().scheme);
        lua::rawseti(state, -2, 2);
        lua::pushvalue(state, -1);
        lua::rawsetp(state, lua::registryIndex, &schemeCacheKey);
    }
    lua::rawgeti(state, -1, 2);
    const int cached = lua::absindex(state, -1);
    // The copy: its strings are the cached table's, interned already, so it allocates the table only.
    lua::createtable(state, 0, static_cast<int>(roles().size()));
    const int copy = lua::absindex(state, -1);
    lua::pushnil(state);
    while (lua::next(state, cached) != 0) {
        lua::pushvalue(state, -2);
        lua::insert(state, -2);
        lua::rawset(state, copy);
    }
    lua::remove(state, cached); // the cache entry and the cached table go; the copy stays on top
    lua::remove(state, cached - 1);
}

} // namespace imlui::luaui
