// Conversion between Lua theme tables and imlui::Theme / Scheme.
export module imlui.lua.theme_table;

import std;

import imgui;
import lua;
import lua.stack_guard;
import imlui.color;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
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
Theme themeFromTable(lua::State* state, int idx, std::string_view script = {});

/// Reads the `fonts` field of the theme table at `idx` into `fonts` (names only; nothing is loaded), reporting
/// malformed entries. A relative name (`fonts/Inter.ttf`) is resolved against the folder of `script`; full names are
/// normalized. A name that doesn't resolve (or any relative name without `script`) is kept as given, so loading it
/// reports it as invalid.
void readFonts(lua::State* state, int idx, FontSet& fonts, std::string_view script = {});

/// Pushes { primary = "#RRGGBB", ... } for `s`.
void pushScheme(lua::State* state, const Scheme& s);
/// pushScheme() of the current theme's scheme (`ui.scheme()`). The table is built once per theme
/// (themeGeneration()) and kept in the registry; each call pushes a copy of it, so a script that changes the table
/// it got changes nothing the next call returns.
void pushCurrentScheme(lua::State* state);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

/// A style value as a float for styleValueProblem(): narrowed by toFloat (a double beyond the float range would be
/// undefined behavior to cast; it clamps, so 1e300 is reported as too large rather than not finite), but NaN stays
/// NaN, to be reported (toFloat reads it as 0).
float styleFloat(double v) { return std::isnan(v) ? std::numeric_limits<float>::quiet_NaN() : toFloat(v); }

/// Reads field `k` of the table at `tbl` into `out` when it is a number in lo..hi; another value is reported
/// ("theme.<where><k>: ...") and `out` keeps its default.
void readNumber(lua::State* state, int tbl, const char* k, float& out, float lo, float hi, std::string_view where) {
    lua::Type type = lua::getfield(state, tbl, k);
    if (type == lua::Type::Number) {
        const double v = lua::tonumber(state, -1);
        if (v >= static_cast<double>(lo) && v <= static_cast<double>(hi))
            out = static_cast<float>(v); // not NaN
        else
            type = lua::Type::None;
    }
    if (type != lua::Type::Number && type != lua::Type::Nil)
        reportError("theme." + std::string{where} + k + ": expected a number in " + std::format("{}..{}", lo, hi));
    lua::pop(state);
}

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

/// Calls body(sectionIndex) with the section `key` of the theme table at `idx` (`colors`, `shape`, ...) when it is a
/// table. Absent is fine; another value is reported ("theme.<key>: expected a table").
template <class Body>
void withSection(lua::State* state, int idx, const char* key, const Body& body) {
    const lua::Type type = lua::getfield(state, idx, key);
    if (type == lua::Type::Table)
        body(lua::gettop(state));
    else if (type != lua::Type::Nil)
        reportError(std::format("theme.{}: expected a table", key));
    lua::pop(state);
}

/// withSection() over the section's entries: entry(name) for each one with a string key, with its value on top of
/// the stack (entry() leaves the stack as it found it). Another key is reported ("theme.<key>: keys must be
/// <keysAre>") and skipped.
template <class Entry>
void forEachEntry(lua::State* state, int idx, const char* key, std::string_view keysAre, const Entry& entry) {
    withSection(state, idx, key, [&](int section) {
        lua::pushnil(state);
        while (lua::next(state, section)) {
            // lua::tostring would convert a number key in place, which breaks lua::next.
            if (lua::type(state, -2) == lua::Type::String)
                entry(std::string{lua::tostring(state, -2)});
            else
                reportError(std::format("theme.{}: keys must be {}", key, keysAre));
            lua::pop(state);
        }
    });
}

/// design, preset, seed, dark, spacing and fontScale, then the scheme they make.
void readBase(lua::State* state, int idx, Theme& t) {
    // A design names a registered skin (one the program's build chose, or the app's own); another one would draw the
    // default design while the theme claims something else, so it's reported and the theme keeps the default.
    if (lua::getfield(state, idx, "design") != lua::Type::Nil) {
        if (lua::type(state, -1) == lua::Type::String && hasSkin(lua::tostring(state, -1))) {
            t.design = std::string{lua::tostring(state, -1)};
        } else if (hasAnySkin()) {
            std::string known;
            for (const auto& name : skinNames())
                known += (known.empty() ? "'" : ", '") + name + "'";
            reportError("theme.design: unknown design '" + toDisplayString(state, -1) + "' (registered: " + known +
                        "; the program's build links only the skins it chose, imlui_add_app's SKINS): using '" +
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
    // A design with a seed of its own starts from it (Fluent: its web brand, #0F6CBD, so its brand ramp is Fluent's).
    if (const std::optional<Color>& seed = designFor(t.design).seed) t.seed = *seed;
    // The seed has no scheme of its own yet, so its roles come from the current theme.
    if (lua::getfield(state, idx, "seed") != lua::Type::Nil) {
        if (auto c = schemeColorAt(state, lua::gettop(state), theme().scheme))
            t.seed = *c;
        else
            reportError("theme: invalid seed color '" + toDisplayString(state, -1) + "'" +
                        problemOf(state, lua::gettop(state)));
    }
    lua::pop(state);
    // dark = "system": the OS's light or dark mode (dark when it doesn't say). Another string would be a typo that
    // toboolean() reads as dark.
    if (const lua::Type type = lua::getfield(state, idx, "dark"); type == lua::Type::String) {
        if (lua::tostring(state, -1) == std::string_view{"system"}) {
            t.systemDark = true;
            t.dark = systemColors().dark.value_or(true);
        } else {
            reportError("theme.dark: expected a boolean or \"system\", got '" + toDisplayString(state, -1) + "'");
        }
    } else if (type != lua::Type::Nil) {
        t.dark = lua::toboolean(state, -1);
    }
    lua::pop(state);
    if (const lua::Type type = lua::getfield(state, idx, "dynamicColor"); type == lua::Type::Boolean)
        t.dynamicColor = lua::toboolean(state, -1);
    else if (type != lua::Type::Nil)
        reportError("theme.dynamicColor: expected a boolean, got '" + toDisplayString(state, -1) + "'");
    lua::pop(state);
    readNumber(state, idx, "spacing", t.spacing, 0.0f, maxStyleValue, "");
    readNumber(state, idx, "fontScale", t.fontScale, minFontScale, maxFontScale, "");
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

/// Corner radii: shape = { extraSmall = 4, small = 8, ... }
void readShape(lua::State* state, int idx, Theme& t) {
    withSection(state, idx, "shape", [&](int s) {
        for (auto [key, radius] : {std::pair{"extraSmall", &t.shape.extraSmall}, std::pair{"small", &t.shape.small},
                                   std::pair{"medium", &t.shape.medium}, std::pair{"large", &t.shape.large},
                                   std::pair{"extraLarge", &t.shape.extraLarge}})
            readNumber(state, s, key, *radius, 0.0f, maxStyleValue, "shape.");
    });
}

/// Role overrides: colors = { primary = "#...", surface = "#..." }. Role names in the values refer to `generated`.
void readColors(lua::State* state, int idx, Theme& t, const Scheme& generated) {
    forEachEntry(state, idx, "colors", "role names", [&](const std::string& role) {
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
    forEachEntry(state, idx, "imgui", "ImGuiCol names", [&](const std::string& name) {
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

/// Raw ImGuiStyle overrides: style = { FrameRounding = 6, ItemSpacing = {8, 4} }
void readStyle(lua::State* state, int idx, Theme& t) {
    forEachEntry(state, idx, "style", "ImGuiStyle field names", [&](const std::string& name) {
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
            reportError("theme.style: unknown ImGuiStyle field '" + name + "'");
        } else if (!value) {
            reportError("theme.style." + name + ": expected a number or {x, y}");
        } else if (const std::string problem = styleValueProblem(name, *value); !problem.empty()) {
            reportError("theme.style." + name + ": " + problem);
        } else {
            t.style.push_back({name, *value});
        }
    });
}

/// Token overrides: tokens = { controlHeight = 40, inputUnderline = false, buttonFill = "outline" }
void readTokens(lua::State* state, int idx, Theme& t) {
    forEachEntry(state, idx, "tokens", "token names", [&](const std::string& name) {
        // A value of another Lua type (a table, a function) reads as NaN, which every token rejects with what it
        // expects.
        TokenValue value = std::numeric_limits<float>::quiet_NaN();
        switch (lua::type(state, -1)) {
        case lua::Type::Number: value = styleFloat(lua::tonumber(state, -1)); break;
        case lua::Type::Boolean: value = lua::toboolean(state, -1); break;
        case lua::Type::String: value = std::string{lua::tostring(state, -1)}; break;
        default: break;
        }
        if (!findToken(name)) {
            std::string known;
            for (const TokenInfo& info : tokenInfos())
                known += (known.empty() ? "" : ", ") + std::string{info.name};
            reportError("theme.tokens: unknown token '" + name + "' (known: " + known + ")");
        } else if (const std::string problem = tokenProblem(name, value); !problem.empty()) {
            reportError("theme.tokens." + name + ": " + problem);
        } else {
            t.tokens.push_back({name, std::move(value)});
        }
    });
}

/// Icon aliases: icons = { close = "dismiss", back = "material:arrow_back" }. A key is a plain icon name, a value a
/// plain or a qualified one ("<pack>:<name>").
void readIcons(lua::State* state, int idx, Theme& t) {
    forEachEntry(state, idx, "icons", "icon names", [&](const std::string& name) {
        if (name.empty() || name.find(':') != std::string::npos) {
            reportError("theme.icons: '" + name + "' isn't a plain icon name (an alias can't name a pack)");
            return;
        }
        if (lua::type(state, -1) != lua::Type::String) {
            reportError("theme.icons." + name + ": expected an icon name such as \"dismiss\" or \"material:close\", got '" +
                        toDisplayString(state, -1) + "'");
            return;
        }
        std::string target{lua::tostring(state, -1)};
        const std::size_t colon = target.find(':');
        if (target.empty() ||
            (colon != std::string::npos && (colon == 0 || colon + 1 == target.size() ||
                                             target.find(':', colon + 1) != std::string::npos))) {
            reportError("theme.icons." + name + ": '" + target +
                        "' isn't an icon name (a name such as \"dismiss\", or \"<pack>:<name>\")");
            return;
        }
        t.icons.push_back({name, std::move(target)});
    });
}

} // namespace

Theme themeFromTable(lua::State* state, int idx, std::string_view script) {
    idx = lua::absindex(state, idx);
    lua::StackGuard guard{state};
    Theme t;
    readBase(state, idx, t);
    // `colors` / `imgui` role names refer to this table's generated scheme, before overrides.
    const Scheme generated = t.scheme;
    readShape(state, idx, t);
    readColors(state, idx, t, generated);
    readImguiColors(state, idx, t, generated);
    readStyle(state, idx, t);
    readTokens(state, idx, t);
    readFonts(state, idx, t.fonts, script);
    readIcons(state, idx, t);
    return t;
}

void readFonts(lua::State* state, int idx, FontSet& fonts, std::string_view script) {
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
        reportError("theme.fonts: expected a table");
        return;
    }
    const int ft = lua::gettop(state);
    lua::pushnil(state);
    while (lua::next(state, ft)) {
        if (lua::type(state, -2) != lua::Type::String) {
            reportError("theme.fonts: keys must be font names");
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
                        reportError("theme.fonts.fallback[" + std::to_string(i) + "]: expected a resource name");
                    lua::pop(state);
                }
            } else {
                reportError("theme.fonts.fallback: expected a resource name or a list of them");
            }
        } else if (!isName) {
            reportError("theme.fonts." + key + ": expected a resource name such as \"app:/fonts/Inter.ttf\"");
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
