// The `imlui.native` Lua library: theme, colors, time, text metrics, window size classes, logging, memory stats
// (tooling), the renderer in use and app control (quit / reload / title / window size, through NativeHooks; the window's caption actions and
// state, through imlui.ui.window_controls).
export module imlui.lua.native;

import std;

import lua;
import imgui;
import imlui.log;
import imlui.color;
import imlui.color.oklch;
import imlui.color.tonal_palette;
import imlui.diag.memory_stats;
import imlui.theme.dpi;
import imlui.theme.font_face_scope;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.typography;
import imlui.theme.color_spec;
import imlui.theme.system_colors;
import imlui.theme.theme;
import imlui.theme.theme_for;
import imlui.lua.element_scope;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.design_table;
import imlui.lua.theme_table;
import imlui.lua.value;
import imlui.types.lua_convert;
import imlui.runtime.back_press;
import imlui.runtime.animation;
import imlui.runtime.clock;
import imlui.ui.culling;
import imlui.ui.enum_names;
import imlui.runtime.frame_request;
import imlui.runtime.layout_cache;
import imlui.runtime.safe_area;
import imlui.runtime.permissions;
import imlui.runtime.touch_scroll;
import imlui.skin.registry;
import imlui.app.permissions;
import imlui.features.linked;
import imlui.lua.storage;
import imlui.storage;
import imlui.types.future;
import imlui.calendar;
import imlui.calendar.locale;
import imlui.language;
import imlui.language.own_texts;
import imlui.types.calendar_convert;
import imlui.input.drop_input;
import imlui.input.keyboard;
import imlui.input.key_chord;
import imlui.input.key_label;
import imlui.input.pointer_input;
import imlui.platform.clipboard;
import imlui.platform.graphics_api;
import imlui.platform.host_loop;
import imlui.platform.injected_pointer;
import imlui.types.presence;
import imlui.types.script_object;
import imlui.ui.shortcuts;
import imlui.ui.size_class;
import imlui.types.transition;
import imlui.ui.window_controls;

export namespace imlui::luaui {

/// App-level actions the host provides to scripts. Empty functions are no-ops,
/// except the zoom hooks, which fall back to imlui.theme.dpi directly.
struct NativeHooks {
    std::function<void()> quit, reload;
    std::function<void(const std::string&)> setTitle;
    std::function<float()> zoom;        ///< current or pending zoom
    std::function<void(float)> setZoom; ///< schedules a zoom change for the next frame
    /// Resizes the native window to w x h dp (times the monitor content scale, not the zoom).
    std::function<void(int, int)> setWindowSize;
    /// native.injectLifecycle(event, seconds): simulates the OS's lifecycle event named `event` ("background",
    /// "foreground", "lowMemory", "terminating") after `seconds` (0: as soon as the current Lua call is over), for UI
    /// tests and tools. `state` is the calling thread. False for a name it doesn't know.
    std::function<bool(lua::State* state, std::string_view event, double seconds)> lifecycle;
    /// native.injectDeviceLoss(failures): loses the window's graphics device, as far as imlui is concerned, as soon as
    /// the current Lua call is over; the first `failures` tries to start the renderer again fail. Empty: no window.
    std::function<void(int failures)> deviceLoss;
    /// The renderer the window runs on (native.renderer()); empty, or nullopt, before the window opens and without
    /// one (the test harness): renderer() is nil then.
    std::function<std::optional<platform::RendererInfo>()> renderer;
    /// Whether scripts get the whole Lua `debug` library (EngineConfig::fullDebugLibrary); otherwise `debug.traceback`
    /// alone (the DSL keeps the whole library to itself). `imlui.native` passes it on to the DSL as `fullDebug`.
    bool fullDebug = false;
    /// The program's arguments for scripts (EngineConfig::scriptArguments): `imlui.native` passes them on as `args`.
    std::vector<std::string> args;
    /// What the app is shown in (the backend's name: "gui", "tui"); `imlui.native` passes it on as `backend`.
    std::string backend = "gui";
    /// native.screenshot(path): saves the window's next presented frame as a PNG at `path` (UTF-8). Returns the
    /// request's id, for screenshotResult; empty: no window (the test harness).
    std::function<std::int64_t(std::filesystem::path)> screenshot;
    /// native.screenshotResult(id): nullopt while the request is pending; then "" when the PNG was written, else why
    /// not. Once read, a result is forgotten.
    std::function<std::optional<std::string>(std::int64_t id)> screenshotResult;
};

/// Makes `require("imlui.native")` available in `state`. `hooks` is stored in
/// the registry and must outlive the state.
void registerNative(lua::State* state, NativeHooks* hooks);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

constexpr const char* hooksKey = "imlui.native.hooks";

NativeHooks& hostHooks(lua::State* state) {
    lua::getfield(state, lua::registryIndex, hooksKey);
    auto* h = static_cast<NativeHooks*>(lua::touserdata(state, -1));
    lua::pop(state);
    if (!h) lua::error(state, "imlui.native: no host hooks registered");
    return *h;
}

/// keyLabel(keys) and keyParts(keys)' chord read, or a script error naming `fn`; and the label options for where the app
/// runs: the terminal backend or a window on this OS.
std::pair<ShortcutInput, KeyLabelOptions> keyLabelArguments(lua::State* state, std::string_view fn) {
    if (lua::type(state, 1) != lua::Type::String)
        lua::error(state, std::format("{}: keys must be a string like \"Ctrl+S\"", fn));
    const std::string_view text = lua::tostring(state, 1);
    const auto input = tryParseShortcut(text);
    if (!input) lua::error(state, std::format("{}: '{}': {}", fn, text, input.error()));
    return {*input, currentKeyLabelOptions(hostHooks(state).backend == "tui")};
}

/// Main viewport size in dp (pixels / dpiScale()): last frame's size, or the display size before the first frame.
ImVec2 windowSizeDp() {
    ImVec2 px = ImGui::GetIO().DisplaySize;
    if (const ImGuiViewport* vp = ImGui::GetMainViewport(); vp && vp->Size.x > 0.0f) px = vp->Size;
    const float scale = dpiScale();
    return {px.x / scale, px.y / scale};
}

/// Case-insensitive ASCII comparison.
bool equalsIgnoringCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

/// A keyboard or gamepad key by its ImGui name ("Escape", "Enter", "Tab", "A", "0", "Equal", "Minus", "F5",
/// "LeftArrow", "Keypad1", ...) or a common alias ("Esc", "Return", "Left", "Ctrl", ...), ignoring case.
/// ImGuiKey_None when unknown. Mouse "keys" don't count: mouse input goes through injectMouse.
ImGuiKey keyFromName(std::string_view name) {
    constexpr std::pair<std::string_view, std::string_view> aliases[] = {
        {"Esc", "Escape"},      {"Return", "Enter"},     {"Left", "LeftArrow"},  {"Right", "RightArrow"},
        {"Up", "UpArrow"},      {"Down", "DownArrow"},   {"Del", "Delete"},      {"Ins", "Insert"},
        {"Ctrl", "LeftCtrl"},   {"Control", "LeftCtrl"}, {"Shift", "LeftShift"}, {"Alt", "LeftAlt"},
        {"Super", "LeftSuper"}, {"=", "Equal"},          {"-", "Minus"},         {",", "Comma"},
        {".", "Period"},        {"/", "Slash"},          {" ", "Space"},
    };
    for (const auto& [alias, key] : aliases)
        if (equalsIgnoringCase(name, alias)) {
            name = key;
            break;
        }
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_MouseLeft; ++k) {
        const auto key = static_cast<ImGuiKey>(k);
        if (equalsIgnoringCase(name, ImGui::GetKeyName(key))) return key;
    }
    return ImGuiKey_None;
}

Color argColor(lua::State* state, int idx) {
    if (lua::type(state, idx) == lua::Type::String) {
        const std::string_view spec = lua::tostring(state, idx);
        if (auto c = resolveColor(spec)) return *c;
        lua::error(state, "expected a color (hex string, role name or {r,g,b,a}), got " + colorSpecProblem(spec));
    }
    if (lua::istable(state, idx))
        if (auto c = Node::colorFromTable(state, idx)) return *c;
    lua::error(state, "expected a color (hex string, role name or {r,g,b,a})");
}

/// The level named by argument `idx` of log() and logEnabled(): "trace", "debug", "info", "warn", "error"; anything
/// else is info.
log::Level levelArg(lua::State* state, int idx) {
    const std::string_view lv = lua::tostring(state, idx);
    return lv == "trace"   ? log::Level::Trace
           : lv == "debug" ? log::Level::Debug
           : lv == "warn"  ? log::Level::Warn
           : lv == "error" ? log::Level::Error
                           : log::Level::Info;
}

/// Pushes nil and `message`, a failure the prelude raises at its caller's line. Returns 2.
int pushFailure(lua::State* state, std::string_view message) {
    lua::pushnil(state);
    lua::pushstring(state, message);
    return 2;
}

/// injectTouch's finger that moves the mouse, as SDL's first finger does (SDL_TOUCH_MOUSEID).
std::optional<std::uint64_t> touchMouseFinger;
/// injectPen's time stamps: each call is one pen update.
std::uint64_t penInjectTime = 0;
/// injectPen's pen, as the calls so far left it.
struct InjectedPen {
    bool down = false, eraser = false, barrel = false;
};
InjectedPen injectedPen;

/// Field `key` of the table at `idx` as a number, or `fallback` when it isn't one (or there is no table).
float numberField(lua::State* state, int idx, const char* key, float fallback) {
    if (!lua::istable(state, idx)) return fallback;
    lua::getfield(state, idx, key);
    const float v = lua::isnumber(state, -1) ? toFloat(lua::tonumber(state, -1)) : fallback;
    lua::pop(state);
    return v;
}

/// Field `key` of the table at `idx` as a boolean, or `fallback` when it is nil (or there is no table).
bool boolField(lua::State* state, int idx, const char* key, bool fallback) {
    if (!lua::istable(state, idx)) return fallback;
    lua::getfield(state, idx, key);
    const bool v = lua::isnoneornil(state, -1) ? fallback : lua::toboolean(state, -1);
    lua::pop(state);
    return v;
}

void setNumber(lua::State* state, const char* key, double v) {
    lua::pushnumber(state, v);
    lua::setfield(state, -2, key);
}

void setBool(lua::State* state, const char* key, bool v) {
    lua::pushboolean(state, v);
    lua::setfield(state, -2, key);
}

/// ImGui's mouse at window pixels (x, y), from `source`.
void mouseAt(ImGuiMouseSource source, float x, float y) {
    ImGuiIO& io = ImGui::GetIO();
    // Window pixels: ImGui's are screen coordinates with multi-viewports on (see injectMouse).
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    io.AddMouseSourceEvent(source);
    io.AddMousePosEvent(origin.x + x, origin.y + y);
    platform::pointerInjected(); // not overridden by the OS pointer until real input comes
}

/// ImGui's left button, from `source`.
void mouseButton(ImGuiMouseSource source, bool down) {
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(source);
    io.AddMouseButtonEvent(0, down);
}

void setString(lua::State* state, const char* key, std::string_view v) {
    lua::pushstring(state, v);
    lua::setfield(state, -2, key);
}

/// Pushes native.shortcuts()' list of `list`: a table per Shortcut whose element table is still there, { keys = { as
/// written }, hint, keyLabel, description (each nil when ""), priority, scope = "layer" | "app", hintOnly, element }.
void pushShortcuts(lua::State* state, const std::vector<const shortcuts::Entry*>& list) {
    lua::createtable(state, static_cast<int>(list.size()), 0);
    lua::Integer n = 0;
    for (const shortcuts::Entry* e : list) {
        const ScriptObject* object = shortcuts::find(e->element);
        if (object == nullptr) continue;
        lua::createtable(state, 0, 8);
        if (!object->pushSelf()) {
            lua::pop(state);
            continue;
        }
        lua::setfield(state, -2, "element");
        lua::createtable(state, static_cast<int>(e->keys.size()), 0);
        for (std::size_t i = 0; i < e->keys.size(); ++i) {
            lua::pushstring(state, e->keys[i]);
            lua::rawseti(state, -2, static_cast<lua::Integer>(i + 1));
        }
        lua::setfield(state, -2, "keys");
        if (!e->hint.empty()) setString(state, "hint", e->hint);
        if (!e->keyLabel.empty()) setString(state, "keyLabel", e->keyLabel);
        if (!e->description.empty()) setString(state, "description", e->description);
        setNumber(state, "priority", e->priority);
        setString(state, "scope", e->scope == shortcuts::Scope::App ? "app" : "layer");
        setBool(state, "hintOnly", e->hintOnly);
        lua::rawseti(state, -2, ++n);
    }
}

/// Pushes native.renderer()'s table for `info`: { api = "opengl" | "gpu", backend = "opengl" | "opengles" |
/// "direct3d12" | "vulkan" | "metal" | <another SDL_GPU driver>, version = string?, device = string?, requested =
/// <the `renderer` prop's value>, fallback = bool }.
void pushRendererInfo(lua::State* state, const platform::RendererInfo& info) {
    lua::createtable(state, 0, 6);
    const bool gpu = platform::isGpuApi(info.api);
    setString(state, "api", gpu ? "gpu" : "opengl");
    // An SDL_GPU driver by its SDL name (the `renderer` prop's value for it); OpenGL ES apart from desktop OpenGL.
    const std::string_view backend = gpu ? (info.driver.empty() ? platform::graphicsApiName(info.api)
                                                                : std::string_view{info.driver})
                                     : info.gles ? "opengles"
                                                 : "opengl";
    setString(state, "backend", backend);
    if (!info.version.empty()) setString(state, "version", info.version);
    if (!info.device.empty()) setString(state, "device", info.device);
    setString(state, "requested", platform::graphicsApiName(info.requested));
    setBool(state, "fallback", info.fallback);
}

/// The SystemColors fields a script sees as booleans, and a contrast theme's colors, by their Lua names.
constexpr std::array<std::pair<const char*, std::optional<bool> SystemColors::*>, 2> systemFlags{
    {{"highContrast", &SystemColors::highContrast}, {"reducedMotion", &SystemColors::reducedMotion}}};
constexpr std::array<std::pair<const char*, Color ContrastColors::*>, 6> contrastNames{
    {{"window", &ContrastColors::window},
     {"text", &ContrastColors::text},
     {"highlight", &ContrastColors::highlight},
     {"highlightText", &ContrastColors::highlightText},
     {"link", &ContrastColors::link},
     {"disabledText", &ContrastColors::disabledText}}};

/// SystemPalettes' members with their Lua names (Android's: system_accent1_*, ...).
constexpr std::array<std::pair<const char*, SystemPalette SystemPalettes::*>, 5> paletteNames{{
    {"accent1", &SystemPalettes::accent1},
    {"accent2", &SystemPalettes::accent2},
    {"accent3", &SystemPalettes::accent3},
    {"neutral1", &SystemPalettes::neutral1},
    {"neutral2", &SystemPalettes::neutral2},
}};

/// Pushes { dark = bool | nil, palettes = { accent1 = { [0] = "#RRGGBB", [10] = ..., [1000] = ... }, ... } | nil }.
void pushSystemColors(lua::State* state, const SystemColors& colors) {
    lua::createtable(state, 0, 2);
    if (colors.dark) {
        lua::pushboolean(state, *colors.dark);
        lua::setfield(state, -2, "dark");
    }
    if (colors.palettes) {
        lua::createtable(state, 0, static_cast<int>(paletteNames.size()));
        for (const auto& [name, member] : paletteNames) {
            const SystemPalette& palette = (*colors.palettes).*member;
            lua::createtable(state, 0, static_cast<int>(palette.stops.size()));
            for (std::size_t i = 0; i < palette.stops.size(); ++i) {
                lua::pushstring(state, toHex(palette.stops[i]));
                lua::rawseti(state, -2, SystemPalette::stopNames[i]);
            }
            lua::setfield(state, -2, name);
        }
        lua::setfield(state, -2, "palettes");
    }
    if (colors.contrast) {
        lua::createtable(state, 0, static_cast<int>(contrastNames.size()));
        for (const auto& [name, member] : contrastNames) {
            lua::pushstring(state, toHex((*colors.contrast).*member));
            lua::setfield(state, -2, name);
        }
        lua::setfield(state, -2, "contrast");
    }
    for (const auto& [name, member] : systemFlags) {
        if (!(colors.*member)) continue;
        lua::pushboolean(state, *(colors.*member));
        lua::setfield(state, -2, name);
    }
}

/// The SystemColors of the table at `idx`, in pushSystemColors()'s shape: every palette with all 13 stops. Raises an
/// error for anything else.
SystemColors systemColorsArg(lua::State* state, int idx) {
    idx = lua::absindex(state, idx);
    if (!lua::istable(state, idx)) lua::error(state, "injectSystemColors expects a table { dark =, palettes =, highContrast =, ... }");
    SystemColors colors;
    const lua::Type dark = lua::getfield(state, idx, "dark");
    if (dark == lua::Type::Boolean)
        colors.dark = lua::toboolean(state, -1);
    else if (dark != lua::Type::Nil)
        lua::error(state, "injectSystemColors: dark must be a boolean or nil");
    lua::pop(state);
    for (const auto& [name, member] : systemFlags) {
        const lua::Type flag = lua::getfield(state, idx, name);
        if (flag == lua::Type::Boolean)
            colors.*member = lua::toboolean(state, -1);
        else if (flag != lua::Type::Nil)
            lua::error(state, std::format("injectSystemColors: {} must be a boolean or nil", name));
        lua::pop(state);
    }
    const lua::Type contrast = lua::getfield(state, idx, "contrast");
    if (contrast == lua::Type::Table) {
        ContrastColors read;
        for (const auto& [name, member] : contrastNames) {
            const bool text = lua::getfield(state, -1, name) == lua::Type::String;
            const std::optional<Color> c = text ? parseHex(lua::tostring(state, -1)) : std::nullopt;
            if (!c) lua::error(state, std::format("injectSystemColors: contrast.{} must be a hex color", name));
            read.*member = clampColor(*c);
            lua::pop(state);
        }
        colors.contrast = read;
    } else if (contrast != lua::Type::Nil) {
        lua::error(state, "injectSystemColors: contrast must be a table or nil");
    }
    lua::pop(state);
    const lua::Type palettes = lua::getfield(state, idx, "palettes");
    if (palettes == lua::Type::Table) {
        SystemPalettes p;
        for (const auto& [name, member] : paletteNames) {
            if (lua::getfield(state, -1, name) != lua::Type::Table)
                lua::error(state, std::format("injectSystemColors: palettes.{} must be a table", name));
            SystemPalette& palette = p.*member;
            for (std::size_t i = 0; i < palette.stops.size(); ++i) {
                const int stop = SystemPalette::stopNames[i];
                lua::rawgeti(state, -1, stop);
                const std::optional<Color> c =
                    lua::type(state, -1) == lua::Type::String ? parseHex(lua::tostring(state, -1)) : std::nullopt;
                if (!c) lua::error(state, std::format("injectSystemColors: palettes.{}[{}] must be a hex color", name, stop));
                palette.stops[i] = clampColor(*c);
                lua::pop(state);
            }
            lua::pop(state);
        }
        colors.palettes = p;
    } else if (palettes != lua::Type::Nil) {
        lua::error(state, "injectSystemColors: palettes must be a table or nil");
    }
    lua::pop(state);
    return colors;
}

/// The DateLocale table at `idx`, checked; raises an error for another value, naming `who` and the field.
calendar::LocaleOptions localeArg(lua::State* state, int idx, std::string_view who) {
    std::optional<calendar::LocaleOptions> o = luaTryGet<calendar::LocaleOptions>(state, idx);
    if (!o) lua::error(state, luaMismatchAt(std::string{who}, luaMismatch<calendar::LocaleOptions>(state, idx)));
    if (const auto problems = calendar::problemsOf(*o); !problems.empty())
        lua::error(state, std::string{who} + "." + problems.front());
    return std::move(*o);
}

/// Pushes `values` as a list.
void pushStrings(lua::State* state, const std::ranges::sized_range auto& values) {
    lua::createtable(state, static_cast<int>(std::ranges::size(values)), 0);
    lua::Integer i = 0;
    for (const auto& value : values) {
        lua::pushstring(state, value);
        lua::rawseti(state, -2, ++i);
    }
}

struct NativeFn {
    const char* name;
    lua::CFunction fn;
};

constexpr NativeFn nativeFns[] = {
    {"setTheme",
     [](lua::State* state) -> int {
         if (!lua::istable(state, 1)) lua::error(state, "setTheme expects a table");
         // Argument 2: the script that declared the theme, for relative font names.
         const std::string_view script = lua::type(state, 2) == lua::Type::String ? lua::tostring(state, 2) : "";
         // SKINS none: no design to apply, whatever the table says (the theme still applies, drawing nothing).
         // Only here, where a theme is set: schemeFor() only computes a scheme.
         if (!hasAnySkin()) reportError("theme: " + noSkinsError("a theme"));
         Theme t = themeFromTable(state, 1, script);
         // Loaded now, so a missing or broken font is reported with the script still running; the theme
         // switches to them when it is applied (between frames).
         for (const auto& e : loadFontSet(t.fonts))
             reportError("theme.fonts." + e);
         pushScheme(state, t.scheme);
         setTheme(std::move(t));
         return 1;
     }},
    {"schemeFor",
     [](lua::State* state) -> int {
         if (!lua::istable(state, 1)) lua::error(state, "schemeFor expects a table");
         pushScheme(state, themeFromTable(state, 1).scheme);
         return 1;
     }},
    {"scheme",
     [](lua::State* state) -> int {
         pushCurrentScheme(state);
         return 1;
     }},
    {"isDark",
     [](lua::State* state) -> int {
         lua::pushboolean(state, theme().dark);
         return 1;
     }},
    // isHighContrast(), isReducedMotion(): whether the theme in effect is a high-contrast one, and whether the UI moves
    // without animations: as the theme says, else the OS.
    {"isHighContrast",
     [](lua::State* state) -> int {
         lua::pushboolean(state, theme().contrast.has_value());
         return 1;
     }},
    {"isReducedMotion",
     [](lua::State* state) -> int {
         lua::pushboolean(state, motion::reduced());
         return 1;
     }},
    // refreshDefaultTheme(): the theme of a script that sets none is made again for the OS's contrast now (one the C++
    // host set itself stays).
    {"refreshDefaultTheme",
     [](lua::State*) -> int {
         if (theme().systemContrast) setTheme(defaultTheme());
         return 0;
     }},
    // skins() -> the registered skin names, sorted: what `theme { design = ... }` accepts (the skins the program's
    // build chose, the app's own).
    {"skins",
     [](lua::State* state) -> int {
         const std::vector<std::string> names = skinNames();
         lua::createtable(state, static_cast<int>(names.size()), 0);
         for (std::size_t i = 0; i < names.size(); ++i) {
             lua::pushstring(state, names[i]);
             lua::rawseti(state, -2, static_cast<lua::Integer>(i + 1));
         }
         return 1;
     }},
    // registerDesign(name, t, script, source) -> true, or false and the error of a call that registers nothing (a bad name,
    // not a table, an unknown base, a C++ design's name): a design built on a registered one, drawn by its base's skin
    // (imlui.lua.design_table). Argument 3: the script relative font names resolve against; 4: the script that
    // registered it (designs()' `source`), nil when not known. ui.registerDesign
    // raises the error at its caller and applies the theme again when it names the design.
    {"registerDesign",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String) lua::error(state, "registerDesign expects a design name");
         const std::string name{lua::tostring(state, 1)};
         const std::string_view script = lua::type(state, 3) == lua::Type::String ? lua::tostring(state, 3) : "";
         const std::string_view source = lua::type(state, 4) == lua::Type::String ? lua::tostring(state, 4) : "";
         if (!hasAnySkin()) {
             lua::pushboolean(state, false);
             lua::pushstring(state, std::format("registerDesign('{}'): {}", name, noSkinsError("a design")));
             return 2;
         }
         const std::expected<void, std::string> done = registerLuaDesign(state, 2, name, script, source);
         lua::pushboolean(state, done.has_value());
         if (done) return 1;
         lua::pushstring(state, done.error());
         return 2;
     }},
    // designs() -> { { name, label, base, skin, dark, source }, ... }, sorted by name: every name `theme { design = ... }`
    // accepts, the skins (no base) and the designs built on them (Lua's registerDesign). `dark`: the design's default
    // mode (true, false, "system"; nil: none); `source`: the script that registered a Lua design (nil: a C++ one).
    {"designs",
     [](lua::State* state) -> int {
         const std::vector<DesignName> names = designNames();
         lua::createtable(state, static_cast<int>(names.size()), 0);
         for (std::size_t i = 0; i < names.size(); ++i) {
             const DesignName& d = names[i];
             lua::createtable(state, 0, 6);
             lua::pushstring(state, d.name);
             lua::setfield(state, -2, "name");
             lua::pushstring(state, d.label);
             lua::setfield(state, -2, "label");
             if (!d.base.empty()) {
                 lua::pushstring(state, d.base);
                 lua::setfield(state, -2, "base");
             }
             lua::pushstring(state, d.skin);
             lua::setfield(state, -2, "skin");
             if (const std::optional<DesignMode> mode = hasDesign(d.name) ? designFor(d.name).mode : std::nullopt) {
                 if (*mode == DesignMode::System)
                     lua::pushstring(state, "system");
                 else
                     lua::pushboolean(state, *mode == DesignMode::Dark);
                 lua::setfield(state, -2, "dark");
             }
             if (const std::optional<std::string> source = luaDesignSource(d.name)) {
                 lua::pushstring(state, *source);
                 lua::setfield(state, -2, "source");
             }
             lua::rawseti(state, -2, static_cast<lua::Integer>(i + 1));
         }
         return 1;
     }},
    // tokensOf(design) -> { { name, kind, skin, min, max, choices, doc, default = { light, dark }, value }, ... }: the
    // tokens design `design` (nil: the theme's) takes, the shared ones then its skin's (imlui.lua.theme_table's
    // pushTokenList()).
    {"tokensOf",
     [](lua::State* state) -> int {
         const std::string design = lua::type(state, 1) == lua::Type::String ? std::string{lua::tostring(state, 1)}
                                    : lua::isnoneornil(state, 1)             ? theme().design
                                                                             : std::string{};
         if (design.empty() || !skinOf(design))
             lua::error(state, std::format("tokensOf: unknown design '{}'", toDisplayString(state, 1)));
         pushTokenList(state, design);
         return 1;
     }},
    // designFollowsSystem(name) -> whether design `name` (nil: the default design) gives a theme with no `dark` the
    // OS's mode (its default mode "system"): ui.__systemColors makes such a theme again when the OS's mode changes.
    {"designFollowsSystem",
     [](lua::State* state) -> int {
         const std::string_view name = lua::type(state, 1) == lua::Type::String ? lua::tostring(state, 1) : "";
         const Design& design = designFor(name.empty() ? defaultDesign() : name);
         lua::pushboolean(state, design.mode == DesignMode::System);
         return 1;
     }},
    // iconPacks() -> the linked icon packs' names, in the order a plain icon name tries them after the design's own
    // ("material", "fluent", an app's own): what `"<pack>:<name>"` accepts.
    {"iconPacks",
     [](lua::State* state) -> int {
         const std::vector<std::string> names = iconPackNames();
         lua::createtable(state, static_cast<int>(names.size()), 0);
         for (std::size_t i = 0; i < names.size(); ++i) {
             lua::pushstring(state, names[i]);
             lua::rawseti(state, -2, static_cast<lua::Integer>(i + 1));
         }
         return 1;
     }},
    // hasIcon(name) -> whether a linked icon pack draws `name` (plain or "<pack>:<name>"); a name it's false for draws
    // the missing-icon placeholder.
    {"hasIcon",
     [](lua::State* state) -> int {
         lua::pushboolean(state, lua::type(state, 1) == lua::Type::String && hasIcon(lua::tostring(state, 1)));
         return 1;
     }},
    {"systemColors",
     [](lua::State* state) -> int {
         pushSystemColors(state, systemColors());
         return 1;
     }},
    // injectSystemColors(t): sets the system colors as the OS would (for UI tests and tools); when they changed, the
    // script's theme follows them (ui.__systemColors) and a frame is asked for. Returns whether they changed.
    {"injectSystemColors",
     [](lua::State* state) -> int {
         const bool changed = setSystemColors(systemColorsArg(state, 1));
         if (changed) {
             constexpr std::string_view call =
                 R"(local f = require("imlui").__systemColors; if f then f() end)";
             if (lua::loadbuffer(state, call, "=imlui.systemColors") != lua::ok) lua::raise(state);
             lua::call(state, 0, 0);
             requestFrame();
         }
         lua::pushboolean(state, changed);
         return 1;
     }},
    // dateLocale(t): how the app writes dates and times (a DateLocale table, all of it: what it leaves out is the OS's
    // or English again). dateLocale() returns the locale in effect, every field set.
    {"dateLocale",
     [](lua::State* state) -> int {
         if (!lua::isnoneornil(state, 1)) {
             if (calendar::setAppLocale(localeArg(state, 1, "dateLocale"))) requestFrame();
             return 0;
         }
         const calendar::Locale& l = calendar::appLocale();
         const auto names = [](const auto& a) { return std::vector<std::string>(a.begin(), a.end()); };
         LuaConvert<calendar::LocaleOptions>::push(
             state, {.months = names(l.months),
                     .monthsShort = names(l.monthsShort),
                     .weekdays = names(l.weekdays),
                     .weekdaysShort = names(l.weekdaysShort),
                     .weekdaysNarrow = names(l.weekdaysNarrow),
                     .firstDayOfWeek = static_cast<calendar::Weekday>(l.firstDayOfWeek),
                     .dateFormat = l.dateFormat,
                     .monthFormat = l.monthFormat,
                     .hour24 = l.hour24,
                     .timeSeparator = l.timeSeparator,
                     .am = l.am,
                     .pm = l.pm,
                     .ok = l.ok,
                     .cancel = l.cancel,
                     .clear = l.clear,
                     .goToToday = l.goToToday,
                     .enterTime = l.enterTime,
                     .hour = l.hour,
                     .minute = l.minute,
                     .second = l.second});
         return 1;
     }},
    // injectDatePreferences(t): what the OS prefers, { firstDayOfWeek =, dateFormat =, hour24 = }, instead of the
    // platform's (for UI tests and tools); nil: the platform's again.
    {"injectDatePreferences",
     [](lua::State* state) -> int {
         std::optional<calendar::Preferences> p;
         if (!lua::isnoneornil(state, 1)) {
             calendar::LocaleOptions o = localeArg(state, 1, "injectDatePreferences");
             p = calendar::Preferences{o.firstDayOfWeek, std::move(o.dateFormat), o.hour24};
         }
         if (calendar::injectPreferences(std::move(p))) requestFrame();
         return 0;
     }},
    // The app's language (imlui:/imlui/_dsl/language.lua). systemLanguages() -> { "uk-UA", "en" }: the user's, best
    // first; injectSystemLanguages(list): these instead of the platform's (for UI tests and tools), nil: the
    // platform's again. languageChoice() -> the tag setLanguageChoice(tag, running) kept, nil
    // when none, and whether it was made while the app runs (language::Choice).
    {"systemLanguages",
     [](lua::State* state) -> int {
         pushStrings(state, language::systemLanguages());
         return 1;
     }},
    {"injectSystemLanguages",
     [](lua::State* state) -> int {
         std::optional<std::vector<std::string>> tags;
         if (!lua::isnoneornil(state, 1)) {
             tags = luaTryGet<std::vector<std::string>>(state, 1);
             if (!tags) lua::error(state, "injectSystemLanguages: a list of language tags expected");
         }
         if (!language::injectSystemLanguages(std::move(tags))) return 0;
         constexpr std::string_view call = R"(local f = require("imlui").__systemLanguages; if f then f() end)";
         if (lua::loadbuffer(state, call, "=imlui.systemLanguages") != lua::ok) lua::raise(state);
         lua::call(state, 0, 0);
         return 0;
     }},
    {"languageChoice",
     [](lua::State* state) -> int {
         if (language::choice().tag.empty())
             lua::pushnil(state);
         else
             lua::pushstring(state, language::choice().tag);
         lua::pushboolean(state, language::choice().running);
         return 2;
     }},
    {"setLanguageChoice",
     [](lua::State* state) -> int {
         language::setChoice({lua::isnoneornil(state, 1) ? std::string{} : std::string{lua::tostring(state, 1)},
                              lua::toboolean(state, 2)});
         return 0;
     }},
    // ownTexts() -> imlui's own texts in English; setOwnTranslations(t): what the app's translation file has of them.
    {"ownTexts",
     [](lua::State* state) -> int {
         pushStrings(state, language::ownTexts());
         return 1;
     }},
    {"setOwnTranslations",
     [](lua::State* state) -> int {
         language::OwnTranslations texts;
         for (const std::string_view english : language::ownTexts()) {
             lua::pushstring(state, english);
             if (lua::rawget(state, 1) == lua::Type::String)
                 texts.emplace(std::string{english}, std::string{lua::tostring(state, -1)});
             lua::pop(state);
         }
         language::setOwnTranslations(std::move(texts));
         calendar::languageChanged();
         requestFrame();
         return 0;
     }},
    {"color",
     [](lua::State* state) -> int {
         lua::pushstring(state, toHex(argColor(state, 1)));
         return 1;
     }},
    {"tone",
     [](lua::State* state) -> int {
         if (!lua::isnumber(state, 2)) lua::error(state, "tone expects a number (the tone, 0..100)");
         Oklch o = toOklch(argColor(state, 1));
         TonalPalette p{o.h, o.c};
         lua::pushstring(state, toHex(p.tone(toFloat(lua::tonumber(state, 2)))));
         return 1;
     }},
    {"mix",
     [](lua::State* state) -> int {
         if (!lua::isnumber(state, 3)) lua::error(state, "mix expects a number (the amount, 0..1)");
         lua::pushstring(
             state, toHex(mix(argColor(state, 1), argColor(state, 2), clampUnit(toFloat(lua::tonumber(state, 3))))));
         return 1;
     }},
    {"alpha",
     [](lua::State* state) -> int {
         if (!lua::isnumber(state, 2)) lua::error(state, "alpha expects a number (the alpha, 0..1)");
         lua::pushstring(state, toHex(argColor(state, 1).withAlpha(toFloat(lua::tonumber(state, 2)))));
         return 1;
     }},
    {"time",
     [](lua::State* state) -> int {
         lua::pushnumber(state, clockTime());
         return 1;
     }},
    {"deltaTime",
     [](lua::State* state) -> int {
         lua::pushnumber(state, static_cast<double>(ImGui::GetIO().DeltaTime));
         return 1;
     }},
    {"memoryStats",
     [](lua::State* state) -> int {
         pushMemoryStats(state, memoryStats(state));
         return 1;
     }},
    {"fps",
     [](lua::State* state) -> int {
         lua::pushnumber(state, static_cast<double>(ImGui::GetIO().Framerate));
         return 1;
     }},
    {"dpiScale",
     [](lua::State* state) -> int {
         lua::pushnumber(state, static_cast<double>(dpiScale()));
         return 1;
     }},
    {"contentScale",
     [](lua::State* state) -> int {
         lua::pushnumber(state, static_cast<double>(contentScale()));
         return 1;
     }},
    {"zoom",
     [](lua::State* state) -> int {
         auto& fn = hostHooks(state).zoom;
         lua::pushnumber(state, static_cast<double>(fn ? fn() : zoom()));
         return 1;
     }},
    {"setZoom",
     [](lua::State* state) -> int {
         if (!lua::isnumber(state, 1)) lua::error(state, "setZoom expects a number");
         const float z = toFloat(lua::tonumber(state, 1));
         if (auto& fn = hostHooks(state).setZoom)
             fn(z);
         else
             setZoom(z);
         return 0;
     }},
    // zoomBy(steps): `steps` presets (zoomStep) from the zoom as it will be, up or, when negative, down.
    {"zoomBy",
     [](lua::State* state) -> int {
         if (!lua::isinteger(state, 1)) lua::error(state, "zoomBy expects a whole number of steps");
         const NativeHooks& hooks = hostHooks(state);
         const auto steps = static_cast<int>(std::clamp<lua::Integer>(lua::tointeger(state, 1), -100, 100));
         const float z = zoomStep(hooks.zoom ? hooks.zoom() : zoom(), steps);
         if (hooks.setZoom)
             hooks.setZoom(z);
         else
             setZoom(z);
         return 0;
     }},
    // The Lua-side containers' exits (imlui.types.presence): presenceLeave(el) -> exits (the container took it out of its
    // children; true: keep rendering it until presenceGone(el)), presenceGone(el) -> its exit ended, and
    // presenceReturn(el) (it is back among the children). An argument that isn't a table does nothing (false, true).
    {"presenceLeave",
     [](lua::State* state) -> int {
         lua::pushboolean(state, lua::istable(state, 1) && presence::leave(Node{state, 1}));
         return 1;
     }},
    {"presenceGone",
     [](lua::State* state) -> int {
         lua::pushboolean(state, !lua::istable(state, 1) || presence::gone(Node{state, 1}));
         return 1;
     }},
    {"presenceReturn",
     [](lua::State* state) -> int {
         if (lua::istable(state, 1)) presence::comeBack(Node{state, 1});
         return 0;
     }},
    // lastIndex(t) -> n: where the DSL's walks over positional children end, as the renderer's (lua::lastIndex): the
    // largest positive integer key, so a nil among the children is skipped whatever border `#t` picks. 0 for a value
    // that isn't a table.
    {"lastIndex",
     [](lua::State* state) -> int {
         lua::pushinteger(state, lua::istable(state, 1) ? lua::lastIndex(state, 1) : 0);
         return 1;
     }},
    // setCulling(on): whether containers skip the children out of view (imlui.ui.culling). On by default and again
    // in every new Lua state (a reload).
    {"setCulling",
     [](lua::State* state) -> int {
         cull::setEnabled(lua::toboolean(state, 1));
         requestFrame();
         return 0;
     }},
    {"culling",
     [](lua::State* state) -> int {
         lua::pushboolean(state, cull::enabled());
         return 1;
     }},
    // windowSize() -> w, h: the main viewport in dp.
    {"windowSize",
     [](lua::State* state) -> int {
         const ImVec2 sz = windowSizeDp();
         lua::pushnumber(state, static_cast<double>(sz.x));
         lua::pushnumber(state, static_cast<double>(sz.y));
         return 2;
     }},
    // safeArea() -> {top, right, bottom, left}: the safe area's insets in dp (the system bars and the display cutout;
    // all 0 on a desktop), this frame's (imlui.runtime.safe_area).
    {"safeArea",
     [](lua::State* state) -> int {
         const SafeInsets in = safeAreaInsets();
         const double scale = static_cast<double>(dpiScale());
         lua::createtable(state, 0, 4);
         setNumber(state, "top", static_cast<double>(in.top) / scale);
         setNumber(state, "right", static_cast<double>(in.right) / scale);
         setNumber(state, "bottom", static_cast<double>(in.bottom) / scale);
         setNumber(state, "left", static_cast<double>(in.left) / scale);
         return 1;
     }},
    // injectSafeArea(top, right, bottom, left) — the safe area's insets in dp from the next frame on, in place of the
    // platform's (UI tests; a phone's layout previewed on a desktop); injectSafeArea(nil): the platform's again.
    {"injectSafeArea",
     [](lua::State* state) -> int {
         if (lua::isnoneornil(state, 1)) {
             injectSafeArea(std::nullopt);
         } else {
             const auto arg = [&](int i) {
                 if (!lua::isnumber(state, i))
                     lua::error(state, "injectSafeArea expects four insets in dp (top, right, bottom, left) or nil");
                 return std::max(0.0f, toFloat(lua::tonumber(state, i)));
             };
             injectSafeArea(SafeInsets{arg(1), arg(2), arg(3), arg(4)});
         }
         requestFrame();
         return 0;
     }},
    // keyboardInset() -> dp: how high the on-screen keyboard reaches over the window's bottom edge this frame (0 while
    // it is down, and on a desktop). The work rect already ends above it (imlui.input.keyboard,
    // imlui.runtime.safe_area).
    {"keyboardInset",
     [](lua::State* state) -> int {
         lua::pushnumber(state, static_cast<double>(keyboard::inset() / dpiScale()));
         return 1;
     }},
    // injectKeyboard(dp) — an on-screen keyboard `dp` high, shown, from the next frame on, in place of the platform's
    // (UI tests; a phone's layout previewed on a desktop); injectKeyboard(nil): the platform's again (none on a
    // desktop).
    {"injectKeyboard",
     [](lua::State* state) -> int {
         if (lua::isnoneornil(state, 1)) {
             keyboard::inject(std::nullopt);
         } else {
             if (!lua::isnumber(state, 1)) lua::error(state, "injectKeyboard expects a height in dp or nil");
             keyboard::inject(std::max(0.0f, toFloat(lua::tonumber(state, 1))));
         }
         requestFrame();
         return 0;
     }},
    // permission(name) -> status | nil, message: the runtime permission's status (imlui.app.permissions): "granted",
    // "prompt", "denied", "blocked" or "limited". nil and the message for a name it doesn't know or the app didn't
    // declare: the prelude's permission() raises it at the caller's line.
    {"permission",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String)
             return pushFailure(state,
                                "permission: a permission name expected, got " + std::string{lua::typeName(state, 1)});
         const auto s = permissions::status(lua::tostring(state, 1));
         if (!s) return pushFailure(state, s.error());
         lua::pushstring(state, permissions::statusName(*s));
         return 1;
     }},
    // requestPermission(name) -> future | nil, message: asks the user (the system's dialog, one at a time); the future
    // settles with the new status.
    {"requestPermission",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String)
             return pushFailure(state, "requestPermission: a permission name expected, got " +
                                           std::string{lua::typeName(state, 1)});
         const auto f = permissions::request(lua::tostring(state, 1));
         if (!f) return pushFailure(state, f.error());
         LuaConvert<Future<std::string>>::push(state, *f);
         return 1;
     }},
    // openAppSettings([name]) -> bool | nil, message: the system settings page where the user grants a permission.
    {"openAppSettings",
     [](lua::State* state) -> int {
         std::optional<std::string_view> name;
         if (!lua::isnoneornil(state, 1)) {
             if (lua::type(state, 1) != lua::Type::String)
                 return pushFailure(state, "openAppSettings: a permission name or nothing expected, got " +
                                               std::string{lua::typeName(state, 1)});
             name = lua::tostring(state, 1);
         }
         const auto opened = permissions::openSettings(name);
         if (!opened) return pushFailure(state, opened.error());
         lua::pushboolean(state, *opened);
         return 1;
     }},
    // injectPermission(name, status [, answer]) — permission(name) is `status` until injectPermission(name, nil); a
    // request settles at once with `answer` (default: the status), which becomes the status (UI tests).
    {"injectPermission",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String) lua::error(state, "injectPermission expects a permission name");
         const auto statusArg = [&](int i) -> std::optional<permissions::Status> {
             if (lua::isnoneornil(state, i)) return std::nullopt;
             const auto s = lua::type(state, i) == lua::Type::String ? permissions::statusNamed(lua::tostring(state, i))
                                                                     : std::nullopt;
             if (!s)
                 lua::error(state, "injectPermission: a status expected (granted, prompt, denied, blocked or limited), "
                                   "got " +
                                       std::string{lua::type(state, i) == lua::Type::String
                                                       ? lua::tostring(state, i)
                                                       : std::string{lua::typeName(state, i)}});
             return s;
         };
         const auto st = statusArg(2);
         const auto answer = statusArg(3);
         if (const auto r = permissions::inject(lua::tostring(state, 1), st, answer); !r)
             lua::error(state, "injectPermission: " + r.error());
         return 0;
     }},
    // injectOpenAppSettings(on): openAppSettings() records what it is asked for (openedAppSettings) and returns true,
    // opening nothing (UI tests), until injectOpenAppSettings(false) or a new Lua state. Either way the record starts
    // empty.
    {"injectOpenAppSettings",
     [](lua::State* state) -> int {
         permissions::injectSettings(lua::toboolean(state, 1));
         return 0;
     }},
    // openedAppSettings() -> { name or false, ... }: what openAppSettings() was asked for while injected, oldest first
    // (false: no name).
    {"openedAppSettings",
     [](lua::State* state) -> int {
         const std::vector<std::optional<std::string>> opened = permissions::openedSettings();
         lua::createtable(state, static_cast<int>(opened.size()), 0);
         lua::Integer i = 0;
         for (const std::optional<std::string>& name : opened) {
             if (name)
                 lua::pushstring(state, *name);
             else
                 lua::pushboolean(state, false);
             lua::rawseti(state, -2, ++i);
         }
         return 1;
     }},
    // features() -> { name, ... }, { [name] = true }: the optional features this program links (imlui_add_app's
    // FEATURES, imlui.features.linked), in its build's order, and those with files (a Lua part). The DSL runs each one's
    // part and passes the list on as features().
    {"features",
     [](lua::State* state) -> int {
         const std::span<const LinkedFeature> features = linkedFeatures();
         lua::createtable(state, static_cast<int>(features.size()), 0);
         lua::createtable(state, 0, 0);
         lua::Integer i = 0;
         for (const LinkedFeature& f : features) {
             lua::pushstring(state, f.name);
             lua::rawseti(state, -3, ++i);
             if (!f.packages) continue;
             lua::pushstring(state, f.name);
             lua::pushboolean(state, true);
             lua::rawset(state, -3);
         }
         return 2;
     }},
    // featureNames() -> { [luaName] = feature }: the Lua functions of every optional feature the build declared, linked
    // or not (imlui_feature's NAMES: declaredFeatureNames()), so the DSL gives a name whose feature this program doesn't
    // link a function that raises an error naming the feature.
    {"featureNames",
     [](lua::State* state) -> int {
         lua::createtable(state, 0, 0);
         for (const FeatureName& n : declaredFeatureNames()) {
             if (n.kind != FeatureName::Kind::Lua) continue;
             lua::pushstring(state, n.name);
             lua::pushstring(state, n.feature);
             lua::rawset(state, -3);
         }
         return 1;
     }},
    // clipboardText() -> string: the clipboard's text, "" when it has none (imlui.platform.clipboard).
    {"clipboardText",
     [](lua::State* state) -> int {
         lua::pushstring(state, platform::clipboardText());
         return 1;
     }},
    // setClipboardText(text) -> bool | nil, message: puts text on the clipboard, false when the system refuses. nil and
    // the message for a bad argument, which the prelude raises at its caller's line.
    {"setClipboardText",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String)
             return pushFailure(state, "setClipboardText: a string expected, got " +
                                           std::string{lua::typeName(state, 1)});
         const std::string text{lua::tostring(state, 1)};
         if (text.contains('\0')) return pushFailure(state, "setClipboardText: the text has a zero byte");
         lua::pushboolean(state, platform::setClipboardText(text));
         requestFrame(); // for what shows hasClipboardText()
         return 1;
     }},
    // hasClipboardText() -> bool: without reading it.
    {"hasClipboardText",
     [](lua::State* state) -> int {
         lua::pushboolean(state, platform::hasClipboardText());
         return 1;
     }},
    // injectClipboard(on): an in-memory clipboard, empty, in place of the system's (UI tests), for scripts and text
    // fields, until injectClipboard(false) or a new Lua state.
    {"injectClipboard",
     [](lua::State* state) -> int {
         platform::injectClipboard(lua::toboolean(state, 1));
         return 0;
     }},
    // sizeClass() -> "compact" | "medium" | "expanded" | "large" | "extraLarge", from windowSize()'s width.
    {"sizeClass",
     [](lua::State* state) -> int {
         lua::pushstring(state, sizeClassName(sizeClassForWidth(windowSizeDp().x)));
         return 1;
     }},
    // platform() -> "windows" | "macos" | "linux" | "android" | "ios" | "web" | "unknown": the OS this build targets,
    // known at compile time (a build runs on one OS only).
    {"platform",
     [](lua::State* state) -> int {
#if defined(_WIN32)
         lua::pushstring(state, "windows");
#elif defined(__EMSCRIPTEN__)
         lua::pushstring(state, "web");
#elif defined(__ANDROID__)
         lua::pushstring(state, "android");
#elif defined(__APPLE__) && defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) // clang's, no header needed
         lua::pushstring(state, "ios");
#elif defined(__APPLE__)
         lua::pushstring(state, "macos");
#elif defined(__linux__)
         lua::pushstring(state, "linux");
#else
         lua::pushstring(state, "unknown");
#endif
         return 1;
     }},
    // mobileBrowser() -> whether the app runs in a browser on a phone or a tablet.
    {"mobileBrowser",
     [](lua::State* state) -> int {
         lua::pushboolean(state, platform::mobileBrowser());
         return 1;
     }},
    // sizeClassFor(widthDp) -> name: the size class of any width.
    {"sizeClassFor",
     [](lua::State* state) -> int {
         if (!lua::isnumber(state, 1)) lua::error(state, "sizeClassFor expects a width in dp");
         lua::pushstring(state, sizeClassName(sizeClassForWidth(toFloat(lua::tonumber(state, 1)))));
         return 1;
     }},
    // setWindowSize(w, h): native window size in dp, applied after the current frame.
    {"setWindowSize",
     [](lua::State* state) -> int {
         if (!lua::isnumber(state, 1) || !lua::isnumber(state, 2))
             lua::error(state, "setWindowSize expects a width and a height in dp");
         const double w = lua::tonumber(state, 1), h = lua::tonumber(state, 2);
         if (!(w >= 1.0 && h >= 1.0 && w <= 100000.0 && h <= 100000.0))
             lua::error(state, "setWindowSize: width and height must be between 1 and 100000 dp");
         if (auto& fn = hostHooks(state).setWindowSize) fn(static_cast<int>(w + 0.5), static_cast<int>(h + 0.5));
         return 0;
     }},
    // injectLifecycle(event [, ms]) — the OS's lifecycle event (for UI tests and tools), after `ms` milliseconds.
    {"injectLifecycle",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String) lua::error(state, "injectLifecycle expects an event name");
         const std::string name{lua::tostring(state, 1)};
         const double ms = lua::isnumber(state, 2) ? lua::tonumber(state, 2) : 0.0;
         if (!(ms >= 0.0 && ms < 1e12)) lua::error(state, "injectLifecycle: the delay must be a finite number >= 0");
         auto& fn = hostHooks(state).lifecycle;
         if (!fn) lua::error(state, "injectLifecycle: this host doesn't simulate lifecycle events");
         if (!fn(state, name, ms / 1000.0))
             lua::error(state, "injectLifecycle: unknown event '" + name +
                                   "' (background, foreground, lowMemory or terminating)");
         return 0;
     }},
    // injectDeviceLoss([failures]): the graphics device lost and the renderer started again (for tests and tools).
    {"injectDeviceLoss",
     [](lua::State* state) -> int {
         const double failures = lua::isnumber(state, 1) ? lua::tonumber(state, 1) : 0.0;
         if (!(failures >= 0.0 && failures <= 1000.0))
             lua::error(state, "injectDeviceLoss: the number of failures must be between 0 and 1000");
         auto& fn = hostHooks(state).deviceLoss;
         if (!fn) lua::error(state, "injectDeviceLoss: this host has no window");
         fn(static_cast<int>(failures));
         return 0;
     }},
    // The window's caption actions (imlui.ui.window_controls): the host minimizes, maximizes and restores after the
    // current frame, and closes as the OS's close button does. windowMaximized() / windowFocused(): as the frame began.
    {"minimizeWindow",
     [](lua::State*) -> int {
         requestWindowAction(WindowAction::Minimize);
         return 0;
     }},
    {"maximizeWindow",
     [](lua::State*) -> int {
         requestWindowAction(WindowAction::Maximize);
         return 0;
     }},
    {"restoreWindow",
     [](lua::State*) -> int {
         requestWindowAction(WindowAction::Restore);
         return 0;
     }},
    {"toggleMaximizeWindow",
     [](lua::State*) -> int {
         requestWindowAction(WindowAction::ToggleMaximize);
         return 0;
     }},
    {"closeWindow",
     [](lua::State*) -> int {
         requestWindowAction(WindowAction::Close);
         return 0;
     }},
    // setFullscreen(on), toggleFullscreen(), windowFullscreen(): after the current frame, as the frame began.
    {"setFullscreen",
     [](lua::State* state) -> int {
         requestWindowAction(lua::toboolean(state, 1) ? WindowAction::EnterFullscreen : WindowAction::ExitFullscreen);
         return 0;
     }},
    {"toggleFullscreen",
     [](lua::State*) -> int {
         requestWindowAction(WindowAction::ToggleFullscreen);
         return 0;
     }},
    {"windowFullscreen",
     [](lua::State* state) -> int {
         lua::pushboolean(state, windowState().fullscreen);
         return 1;
     }},
    // windowNormalSize() -> w, h: the size a restore returns to, in dp at 100 % (ApplicationWindow's width/height),
    // as the frame began. Without a host (the test harness): the current size in those units.
    {"windowNormalSize",
     [](lua::State* state) -> int {
         const WindowState& ws = windowState();
         if (ws.normalWidth > 0 && ws.normalHeight > 0) {
             lua::pushinteger(state, ws.normalWidth);
             lua::pushinteger(state, ws.normalHeight);
             return 2;
         }
         const ImVec2 dp = windowSizeDp();
         const float toUnzoomed = dpiScale() / contentScale();
         lua::pushinteger(state, static_cast<lua::Integer>(std::lround(dp.x * toUnzoomed)));
         lua::pushinteger(state, static_cast<lua::Integer>(std::lround(dp.y * toUnzoomed)));
         return 2;
     }},
    // keyChord(text) -> chord, wheel: "Ctrl+Shift+S" read once (imlui.input.key_chord), an error when it isn't a chord.
    // `wheel` is nil, or for "Ctrl+WheelUp" 1 and "Ctrl+WheelDown" -1, `chord` then the modifiers: for wheelNotches().
    {"keyChord",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String)
             lua::error(state, "shortcut: keys must be a string like \"Ctrl+S\"");
         const std::string_view text = lua::tostring(state, 1);
         const auto input = tryParseShortcut(text);
         if (!input) lua::error(state, std::format("shortcut: '{}': {}", text, input.error()));
         lua::pushinteger(state, input->chord);
         if (input->wheel == 0) return 1;
         lua::pushinteger(state, input->wheel);
         return 2;
     }},
    // keyLabel(keys) -> "Ctrl+S": the chord as the user presses it where the app runs (imlui.input.key_label): "?"
    // for "Shift+Slash", in a terminal "r" for "R"; on a Mac "⌘S". An error when it isn't a chord.
    {"keyLabel",
     [](lua::State* state) -> int {
         const auto [input, options] = keyLabelArguments(state, "keyLabel");
         lua::pushstring(state, keyLabel(input, options));
         return 1;
     }},
    // keyParts(keys) -> { "Ctrl", "S" }: keyLabel()'s keys apart, one keycap each.
    {"keyParts",
     [](lua::State* state) -> int {
         const auto [input, options] = keyLabelArguments(state, "keyParts");
         const std::vector<std::string> parts = keyLabelParts(input, options);
         lua::createtable(state, static_cast<int>(parts.size()), 0);
         for (std::size_t i = 0; i < parts.size(); ++i) {
             lua::pushstring(state, parts[i]);
             lua::rawseti(state, -2, static_cast<lua::Integer>(i + 1));
         }
         return 1;
     }},
    // wheelNotches(modifiers) -> notches: how far the wheel turned with them held, up positive (touch::wheelNotches).
    {"wheelNotches",
     [](lua::State* state) -> int {
         if (!lua::isinteger(state, 1)) lua::error(state, "wheelNotches: the modifiers from keyChord() expected");
         lua::pushinteger(state, touch::wheelNotches(static_cast<ImGuiKeyChord>(lua::tointeger(state, 1))));
         return 1;
     }},
    // shortcutPressed(chord [, noPlain]) -> bool: pressed this frame (not a key repeat), routed as a global shortcut: a focused
    // window or an active item that claims the chord (a text field and its Ctrl+A, any plain key while typing) wins.
    // A shortcut on AppBack takes the Back press: imlui's own handling of Back (imlui.runtime.back_press) leaves it.
    // With `noPlain` true, a plain key (isPlainKey) isn't pressed for it: a dialog of imlui's own is up and has them.
    // `chord` is checked: ImGui asserts (an abort) on one that isn't a named key or a lone modifier.
    {"shortcutPressed",
     [](lua::State* state) -> int {
         if (!lua::isinteger(state, 1) || !isKeyChord(lua::tointeger(state, 1)))
             lua::error(state, std::format("shortcutPressed: a key chord from keyChord() expected, got {}",
                                           lua::toStringAny(state, 1)));
         const auto chord = static_cast<ImGuiKeyChord>(lua::tointeger(state, 1));
         const bool withheld = lua::toboolean(state, 2) && isPlainKey(chord);
         const bool pressed = !withheld && ImGui::Shortcut(chord, ImGuiInputFlags_RouteGlobal);
         if (pressed && chord == ImGuiKey_AppBack) back::take();
         lua::pushboolean(state, pressed);
         return 1;
     }},
    // shortcuts([element]) -> list: the Shortcut elements of the last frame rendered (imlui.ui.shortcuts), as
    // pushShortcuts() makes them: those that would fire now, or with an element, the enabled ones of the layer it
    // rendered in (empty until it rendered since it was first asked about).
    {"shortcuts",
     [](lua::State* state) -> int {
         if (lua::isnoneornil(state, 1)) {
             pushShortcuts(state, shortcuts::active());
             return 1;
         }
         if (!lua::istable(state, 1)) lua::error(state, "shortcuts: an element or nil expected");
         const std::uint64_t element = transition::elementKey(Node{state, 1});
         std::optional<std::vector<const shortcuts::Entry*>> list;
         if (element != 0) list = shortcuts::ofLayerOf(element);
         pushShortcuts(state, list.value_or(std::vector<const shortcuts::Entry*>{}));
         return 1;
     }},
    // runShortcut(element) -> bool: calls the Shortcut element's onActivated (ui.shortcuts()' `run`); false when it is
    // gone.
    {"runShortcut",
     [](lua::State* state) -> int {
         if (!lua::istable(state, 1)) lua::error(state, "runShortcut: a Shortcut element expected");
         const std::uint64_t element = transition::elementKey(Node{state, 1});
         lua::pushboolean(state, element != 0 && shortcuts::activate(element));
         return 1;
     }},
    {"windowMaximized",
     [](lua::State* state) -> int {
         lua::pushboolean(state, windowState().maximized);
         return 1;
     }},
    {"windowFocused",
     [](lua::State* state) -> int {
         lua::pushboolean(state, windowState().focused);
         return 1;
     }},
    // requestFrame([seconds]): render a frame now, or after `seconds` (a finite number).
    {"requestFrame",
     [](lua::State* state) -> int {
         const double seconds = lua::isnumber(state, 1) ? lua::tonumber(state, 1) : 0.0;
         if (!std::isfinite(seconds)) lua::error(state, "requestFrame: the delay must be a finite number");
         requestFrameAfter(seconds);
         return 0;
     }},
    {"textSize",
     [](lua::State* state) -> int {
         // Checked: a non-string has no text, and CalcTextSizeA would take a null range as a C string.
         if (!lua::isstring(state, 1)) lua::error(state, "textSize expects a string");
         std::string_view s = lua::tostring(state, 1);
         TextStyle st = TextStyle::BodyLarge;
         if (!lua::isnoneornil(state, 2)) {
             if (!LuaConvert<TextStyle>::check(state, 2))
                 lua::error(state, "textSize: style: " + LuaConvert<TextStyle>::mismatch(state, 2));
             st = LuaConvert<TextStyle>::get(state, 2);
         }
         const FontFaceScope face{lua::type(state, 3) == lua::Type::String ? lua::tostring(state, 3) : ""};
         ImVec2 sz = font(st)->CalcTextSizeA(fontPixels(st), 3.4e38f, 0.0f, s.data(), s.data() + s.size());
         lua::pushnumber(state, static_cast<double>(sz.x / dpiScale()));
         lua::pushnumber(state, static_cast<double>(sz.y / dpiScale()));
         return 2;
     }},
    // openUrl(url) -> whether the system took it: opened as Link opens its url, in the browser or the app for its scheme.
    {"openUrl",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String)
             lua::error(state, std::format("openUrl expects a string, got {}", lua::typeName(state, 1)));
         const std::string url{lua::tostring(state, 1)};
         if (url.empty() || url.contains('\0')) lua::error(state, "openUrl: not a URL");
         const auto open = ImGui::GetPlatformIO().Platform_OpenInShellFn;
         lua::pushboolean(state, open && open(ImGui::GetCurrentContext(), url.c_str()));
         return 1;
     }},
    {"setTitle",
     [](lua::State* state) -> int {
         std::string title{lua::tostring(state, 1)};
         if (auto& fn = hostHooks(state).setTitle) fn(title);
         return 0;
     }},
    {"quit",
     [](lua::State* state) -> int {
         if (auto& fn = hostHooks(state).quit) fn();
         return 0;
     }},
    {"reload",
     [](lua::State* state) -> int {
         if (auto& fn = hostHooks(state).reload) fn();
         return 0;
     }},
    {"imguiVersion",
     [](lua::State* state) -> int {
         lua::pushstring(state, ImGui::GetVersion());
         return 1;
     }},
    // renderer() -> { api, backend, version?, device?, requested, fallback } | nil: the renderer the window runs on
    // (pushRendererInfo), nil before the window opens and without one.
    {"renderer",
     [](lua::State* state) -> int {
         const auto& fn = hostHooks(state).renderer;
         const std::optional<platform::RendererInfo> info = fn ? fn() : std::nullopt;
         if (!info) {
             lua::pushnil(state);
             return 1;
         }
         pushRendererInfo(state, *info);
         return 1;
     }},
    // screenshot(path) -> id: saves the window's next presented frame as a PNG at `path` (screenshotResult).
    {"screenshot",
     [](lua::State* state) -> int {
         const std::string_view text = lua::type(state, 1) == lua::Type::String ? lua::tostring(state, 1) : "";
         if (text.empty() || text.contains('\0')) lua::error(state, "screenshot: the path must be a non-empty string");
         const auto& fn = hostHooks(state).screenshot;
         if (!fn) lua::error(state, "screenshot: this host has no window");
         lua::pushinteger(state, static_cast<lua::Integer>(fn(std::filesystem::path{
                                     std::u8string{reinterpret_cast<const char8_t*>(text.data()), text.size()}})));
         return 1;
     }},
    // screenshotResult(id) -> nil while pending, then true, or false and why.
    {"screenshotResult",
     [](lua::State* state) -> int {
         const auto& fn = hostHooks(state).screenshotResult;
         const std::optional<std::string> result =
             fn ? fn(static_cast<std::int64_t>(lua::tointeger(state, 1))) : std::optional<std::string>{"no window"};
         if (!result) return 0;
         lua::pushboolean(state, result->empty());
         if (result->empty()) return 1;
         lua::pushstring(state, *result);
         return 2;
     }},
    // log(level, message) — level: "trace" | "debug" | "info" | "warn" | "error". At a level that's off, `message`
    // isn't turned into a string: its __tostring doesn't run.
    {"log",
     [](lua::State* state) -> int {
         const log::Level l = levelArg(state, 1);
         if (log::enabled(l)) log::write(l, lua::toStringAny(state, 2), "lua");
         return 0;
     }},
    // logEnabled(level) -> bool — whether log(level, ...) logs: the DSL's log.* check it before string.format.
    {"logEnabled",
     [](lua::State* state) -> int {
         lua::pushboolean(state, log::enabled(levelArg(state, 1)));
         return 1;
     }},
    // setScopeHooks(scopes, callIn, stack?) — the DSL's element scopes, for C++ calls of element functions
    // (element_scope); `stack` holds the scope stack in use at [1].
    {"setScopeHooks",
     [](lua::State* state) -> int {
         if (!lua::istable(state, 1) || !lua::isfunction(state, 2))
             lua::error(state, "setScopeHooks expects a table and a function");
         const bool stack = lua::istable(state, 3);
         if (!stack && !lua::isnoneornil(state, 3)) lua::error(state, "setScopeHooks: the scope stack must be a table");
         luaui::setScopeHooks(state, 1, 2, stack ? 3 : 0);
         return 0;
     }},
    // reportError(message) — shows a script error in the error overlay (and logs it once).
    {"reportError",
     [](lua::State* state) -> int {
         luaui::reportError(lua::toStringAny(state, 1));
         return 0;
     }},
    // elementRect(element [, part]) -> x, y, width, height in dp from the window's top-left: where the element (a table)
    // was laid out on the last frame rendered (layout::elementRect), or shown when it isn't laid out (a Dialog, the
    // snackbar: Frame::recordRect), or nil when it wasn't on it (culled, hidden, not in the tree, a non-visual element
    // that records nothing, no instance). `part`: a piece of it an element records by name (the snackbar's "action").
    // For UI tests and tools: it walks the layout cache.
    {"elementRect",
     [](lua::State* state) -> int {
         if (!lua::istable(state, 1)) lua::error(state, "elementRect expects an element");
         if (!lua::isnoneornil(state, 2) && lua::type(state, 2) != lua::Type::String)
             lua::error(state, "elementRect: the part must be a string (\"action\") or nil");
         const std::uint32_t part = lua::isnoneornil(state, 2) ? 0u : layout::partHash(lua::tostring(state, 2));
         ImGuiContext* context = ImGui::GetCurrentContext();
         const std::optional<layout::ElementRect> r =
             context ? layout::elementRect(transition::elementKey(Node{state, 1}), part) : std::nullopt;
         // The last frame done: inside a frame (a timer, onFrame, a handler) the one before; its own records count too.
         const int last = ImGui::GetFrameCount() - (context && context->WithinFrameScope ? 1 : 0);
         if (!r || r->frame < last) {
             lua::pushnil(state);
             return 1;
         }
         const ImVec2 origin = ImGui::GetMainViewport()->Pos;
         const double scale = static_cast<double>(dpiScale());
         lua::pushnumber(state, static_cast<double>(r->min.x - origin.x) / scale);
         lua::pushnumber(state, static_cast<double>(r->min.y - origin.y) / scale);
         lua::pushnumber(state, static_cast<double>(r->size.x) / scale);
         lua::pushnumber(state, static_cast<double>(r->size.y) / scale);
         return 4;
     }},
    // injectMouse(x, y [, down]) — feeds ImGui a mouse event in window pixels (for UI tests).
    {"injectMouse",
     [](lua::State* state) -> int {
         ImGuiIO& io = ImGui::GetIO();
         // Window pixels: ImGui's are screen coordinates with multi-viewports on, where the app window is at the
         // main viewport's position (0, 0 without them).
         const ImVec2 origin = ImGui::GetMainViewport()->Pos;
         io.AddMouseSourceEvent(ImGuiMouseSource_Mouse); // also after a finger or a pen, as the backend tells it
         io.AddMousePosEvent(origin.x + toFloat(lua::tonumber(state, 1)), origin.y + toFloat(lua::tonumber(state, 2)));
         // The injected position stays ImGui's until real pointer input comes: the ImGui backend's own reading of
         // the OS pointer (where it is, which viewport it is over) is dropped meanwhile (imlui.platform.injected_pointer).
         platform::pointerInjected();
         if (!lua::isnoneornil(state, 3)) io.AddMouseButtonEvent(0, lua::toboolean(state, 3));
         if (lua::isnumber(state, 4)) io.AddMouseWheelEvent(0.0f, toFloat(lua::tonumber(state, 4)));
         requestFramesFor(0.3); // like real input: let the UI react and settle
         return 0;
     }},
    // injectDrop(phase, x, y [, content]) — something another program drags over the window, at window pixels (for UI
    // tests): `phase` is "over", "leave" (x and y aren't read) or "drop", with what was dropped, { files = { paths } }
    // or { text = "..." }.
    {"injectDrop",
     [](lua::State* state) -> int {
         const std::string_view phase = lua::type(state, 1) == lua::Type::String ? lua::tostring(state, 1) : "";
         if (phase == "leave") {
             drop::leave();
             requestFramesFor(0.3);
             return 0;
         }
         if (phase != "over" && phase != "drop")
             lua::error(state, "injectDrop expects a phase: \"over\", \"drop\" or \"leave\"");
         if (!lua::isnumber(state, 2) || !lua::isnumber(state, 3))
             lua::error(state, "injectDrop expects a position (x, y in window pixels)");
         const ImVec2 origin = ImGui::GetMainViewport()->Pos;
         const ImVec2 at{origin.x + toFloat(lua::tonumber(state, 2)), origin.y + toFloat(lua::tonumber(state, 3))};
         if (phase == "over") {
             drop::over(at);
         } else {
             drop::Content content;
             if (!lua::istable(state, 4))
                 lua::error(state, "injectDrop(\"drop\") expects { files = { paths } } or { text = \"...\" }");
             if (lua::getfield(state, 4, "files") == lua::Type::Table)
                 for (lua::Integer i = 1; lua::rawgeti(state, -1, i) == lua::Type::String; ++i, lua::pop(state))
                     content.files.emplace_back(lua::tostring(state, -1));
             if (lua::getfield(state, 4, "text") == lua::Type::String) content.text = lua::tostring(state, -1);
             if (content.files.empty() && lua::type(state, -1) != lua::Type::String)
                 lua::error(state, "injectDrop(\"drop\") expects { files = { paths } } or { text = \"...\" }");
             drop::dropped(at, std::move(content));
         }
         requestFramesFor(0.3); // like real input
         return 0;
     }},
    // injectTouch(id, phase, x, y [, pressure]) — feeds a finger event in window pixels (for UI tests), as SDL sends
    // one: `phase` is "down", "move", "up" or "cancel". The first finger down (while no other is) also moves ImGui's
    // mouse as a touch screen (ImGuiMouseSource_TouchScreen), like SDL's touch mouse; when it lifts, the mouse goes
    // away (no position: nothing stays hovered), as for a real finger.
    {"injectTouch",
     [](lua::State* state) -> int {
         if (!lua::isinteger(state, 1)) lua::error(state, "injectTouch expects a finger id (an integer)");
         if (lua::type(state, 2) != lua::Type::String)
             lua::error(state, "injectTouch expects a phase: \"down\", \"move\", \"up\" or \"cancel\"");
         if (!lua::isnumber(state, 3) || !lua::isnumber(state, 4))
             lua::error(state, "injectTouch expects a position (x, y in window pixels)");
         const auto id = static_cast<std::uint64_t>(lua::tointeger(state, 1));
         const std::string_view name = lua::tostring(state, 2);
         pointer::TouchPhase phase = pointer::TouchPhase::Move;
         if (name == "down")
             phase = pointer::TouchPhase::Down;
         else if (name == "up")
             phase = pointer::TouchPhase::Up;
         else if (name == "cancel")
             phase = pointer::TouchPhase::Cancel;
         else if (name != "move")
             lua::error(state, "injectTouch: unknown phase '" + std::string{name} + "' (down, move, up or cancel)");
         const float x = toFloat(lua::tonumber(state, 3)), y = toFloat(lua::tonumber(state, 4));
         const float pressure = lua::isnumber(state, 5) ? toFloat(lua::tonumber(state, 5)) : 1.0f;
         pointer::touch(phase, id, x, y, pressure);
         if (phase == pointer::TouchPhase::Down && !touchMouseFinger) {
             touchMouseFinger = id;
             mouseAt(ImGuiMouseSource_TouchScreen, x, y);
             mouseButton(ImGuiMouseSource_TouchScreen, true);
         } else if (touchMouseFinger == id) {
             mouseAt(ImGuiMouseSource_TouchScreen, x, y);
             if (phase == pointer::TouchPhase::Up || phase == pointer::TouchPhase::Cancel) {
                 mouseButton(ImGuiMouseSource_TouchScreen, false);
                 platform::touchMouseLifted(); // as SDL's touch mouse: nothing stays hovered
                 touchMouseFinger.reset();
             }
         }
         requestFramesFor(0.3); // like real input: let the UI react and settle
         return 0;
     }},
    // injectPen(x, y [, opts]) — feeds one pen update in window pixels (for UI tests), as SDL sends it, with the
    // pen's mouse (ImGuiMouseSource_Pen; the tip is the left button). `opts`: down, pressure, tiltX, tiltY, rotation,
    // distance, slider, tangentialPressure, eraser, barrel; a field left out keeps its last value (pressure: 1 while
    // down, 0 up). `proximity = false` takes the pen away (lifting it).
    {"injectPen",
     [](lua::State* state) -> int {
         if (!lua::isnumber(state, 1) || !lua::isnumber(state, 2))
             lua::error(state, "injectPen expects a position (x, y in window pixels)");
         if (!lua::isnoneornil(state, 3) && !lua::istable(state, 3))
             lua::error(state, "injectPen: the options must be a table");
         const float x = toFloat(lua::tonumber(state, 1)), y = toFloat(lua::tonumber(state, 2));
         const std::uint64_t time = ++penInjectTime;
         InjectedPen& pen = injectedPen;
         if (!boolField(state, 3, "proximity", true)) {
             if (pen.down) mouseButton(ImGuiMouseSource_Pen, false);
             pen = {};
             pointer::penProximity(false);
             requestFramesFor(0.3);
             return 0;
         }
         const bool down = boolField(state, 3, "down", pen.down);
         pen.eraser = boolField(state, 3, "eraser", pen.eraser);
         pen.barrel = boolField(state, 3, "barrel", pen.barrel);
         // SDL's order: a lift first, then the motion, buttons and axes, a contact last.
         if (pen.down && !down) {
             pointer::penTouch(false, pen.eraser, time);
             mouseButton(ImGuiMouseSource_Pen, false);
         }
         pointer::penMotion(x, y, time);
         mouseAt(ImGuiMouseSource_Pen, x, y);
         pointer::penButton(1, pen.barrel, time);
         const float pressure = numberField(state, 3, "pressure", -1.0f);
         if (pressure >= 0.0f || down != pen.down)
             pointer::penAxis(pointer::PenAxis::Pressure, pressure >= 0.0f ? pressure : down ? 1.0f : 0.0f, time);
         for (const auto& [key, axis] :
              {std::pair{"tiltX", pointer::PenAxis::TiltX}, std::pair{"tiltY", pointer::PenAxis::TiltY},
               std::pair{"rotation", pointer::PenAxis::Rotation}, std::pair{"distance", pointer::PenAxis::Distance},
               std::pair{"slider", pointer::PenAxis::Slider},
               std::pair{"tangentialPressure", pointer::PenAxis::TangentialPressure}}) {
             const float v = numberField(state, 3, key, std::numeric_limits<float>::quiet_NaN());
             if (!std::isnan(v)) pointer::penAxis(axis, v, time);
         }
         if (!pen.down && down) {
             pointer::penTouch(true, pen.eraser, time);
             mouseButton(ImGuiMouseSource_Pen, true);
         }
         pen.down = down;
         requestFramesFor(0.3); // like real input: let the UI react and settle
         return 0;
     }},
    // pen() -> {x, y, down, pressure, tiltX, tiltY, rotation, distance, slider, tangentialPressure, eraser, barrel} in
    // dp from the window's top-left, or nil when no pen is near the tablet: the pen as this frame's events left it.
    {"pen",
     [](lua::State* state) -> int {
         const pointer::PenState& p = pointer::pen();
         if (!p.inProximity) {
             lua::pushnil(state);
             return 1;
         }
         const double scale = static_cast<double>(dpiScale());
         lua::createtable(state, 0, 12);
         setNumber(state, "x", static_cast<double>(p.x) / scale);
         setNumber(state, "y", static_cast<double>(p.y) / scale);
         setBool(state, "down", p.down);
         setNumber(state, "pressure", static_cast<double>(p.pressure));
         setNumber(state, "tiltX", static_cast<double>(p.tiltX));
         setNumber(state, "tiltY", static_cast<double>(p.tiltY));
         setNumber(state, "rotation", static_cast<double>(p.rotation));
         setNumber(state, "distance", static_cast<double>(p.distance));
         setNumber(state, "slider", static_cast<double>(p.slider));
         setNumber(state, "tangentialPressure", static_cast<double>(p.tangentialPressure));
         setBool(state, "eraser", p.eraser);
         setBool(state, "barrel", (p.buttons & 1u) != 0);
         return 1;
     }},
    // touches() -> { {id, x, y, pressure}, ... }: the fingers on the screen after this frame's events, in dp from the
    // window's top-left, in the order they went down.
    {"touches",
     [](lua::State* state) -> int {
         const std::span<const pointer::Finger> fingers = pointer::fingers();
         const double scale = static_cast<double>(dpiScale());
         lua::createtable(state, static_cast<int>(fingers.size()), 0);
         lua::Integer i = 0;
         for (const pointer::Finger& f : fingers) {
             lua::createtable(state, 0, 4);
             lua::pushinteger(state, static_cast<lua::Integer>(f.id));
             lua::setfield(state, -2, "id");
             setNumber(state, "x", static_cast<double>(f.x) / scale);
             setNumber(state, "y", static_cast<double>(f.y) / scale);
             setNumber(state, "pressure", static_cast<double>(f.pressure));
             lua::rawseti(state, -2, ++i);
         }
         return 1;
     }},
    // injectKey(key, down [, ctrl, shift, alt]) — feeds ImGui a key event (for UI tests). `key` is a key
    // name ("Escape", "Enter", "Tab", "A", "0", "Equal", ...). The modifier states are sent first, so the key
    // sees them. A press and a release queued in the same frame are seen in consecutive frames.
    {"injectKey",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String) lua::error(state, "injectKey expects a key name");
         const ImGuiKey key = keyFromName(lua::tostring(state, 1));
         if (key == ImGuiKey_None)
             lua::error(state, "injectKey: unknown key '" + std::string{lua::tostring(state, 1)} + "'");
         ImGuiIO& io = ImGui::GetIO();
         io.AddKeyEvent(ImGuiMod_Ctrl, lua::toboolean(state, 3));
         io.AddKeyEvent(ImGuiMod_Shift, lua::toboolean(state, 4));
         io.AddKeyEvent(ImGuiMod_Alt, lua::toboolean(state, 5));
         io.AddKeyEvent(key, lua::toboolean(state, 2));
         requestFramesFor(0.3); // like real input: let the UI react and settle
         return 0;
     }},
    // injectText(text) — feeds ImGui typed characters (UTF-8, for UI tests), as a backend's text input event: the
    // focused text field inserts them on the next frame.
    {"injectText",
     [](lua::State* state) -> int {
         if (lua::type(state, 1) != lua::Type::String) lua::error(state, "injectText expects a string");
         const std::string text{lua::tostring(state, 1)};
         ImGui::GetIO().AddInputCharactersUTF8(text.c_str());
         requestFramesFor(0.3); // like real input: let the UI react and settle
         return 0;
     }},
};

/// Upvalue 1: the index of the function in nativeFns. Runs it with C++ exceptions (from the host's NativeHooks, the
/// theme or font loading, ...) turned into Lua errors that name the function ("imlui.native.setTheme: what").
int callNative(lua::State* state) {
    const NativeFn& f = nativeFns[static_cast<std::size_t>(lua::tointeger(state, lua::upvalueindex(1)))];
    return catchCxx(state, [&] { return f.fn(state); }, "imlui.native.", f.name);
}

/// The functions of the linked feature `i`, or past those of their part `i` for a backend (linkedBackendParts()).
std::span<const FeatureFunction> featureFunctions(std::size_t i) {
    const std::span<const LinkedFeature> features = linkedFeatures();
    const auto functions =
        i < features.size() ? features[i].functions : linkedBackendParts()[i - features.size()].functions;
    return functions ? functions() : std::span<const FeatureFunction>{};
}

/// Upvalues 1 and 2: the argument of featureFunctions() and the function's index in it. As callNative, for a feature's
/// function.
int callFeatureFunction(lua::State* state) {
    const auto owner = static_cast<std::size_t>(lua::tointeger(state, lua::upvalueindex(1)));
    const FeatureFunction& f =
        featureFunctions(owner)[static_cast<std::size_t>(lua::tointeger(state, lua::upvalueindex(2)))];
    return catchCxx(state, [&] { return f.fn(state); }, "imlui.native.", f.name);
}

int openNative(lua::State* state) {
    lua::createtable(state, 0, static_cast<int>(std::size(nativeFns)) + 1);
    for (std::size_t i = 0; i < std::size(nativeFns); ++i) {
        lua::pushinteger(state, static_cast<lua::Integer>(i));
        lua::pushcclosure(state, &callNative, 1);
        lua::setfield(state, -2, nativeFns[i].name);
    }
    // The linked features' functions and their parts' (imlui.features.linked), next to the core's.
    for (std::size_t i = 0; i < linkedFeatures().size() + linkedBackendParts().size(); ++i) {
        const std::span<const FeatureFunction> functions = featureFunctions(i);
        for (std::size_t j = 0; j < functions.size(); ++j) {
            lua::pushinteger(state, static_cast<lua::Integer>(i));
            lua::pushinteger(state, static_cast<lua::Integer>(j));
            lua::pushcclosure(state, &callFeatureFunction, 2);
            lua::setfield(state, -2, functions[j].name);
        }
    }
    // Read once, by the DSL as it loads (before any script runs): a script that changes it later changes nothing.
    lua::pushboolean(state, hostHooks(state).fullDebug);
    lua::setfield(state, -2, "fullDebug");
    const std::vector<std::string>& args = hostHooks(state).args;
    lua::createtable(state, static_cast<int>(args.size()), 0);
    for (std::size_t i = 0; i < args.size(); ++i) {
        lua::pushstring(state, args[i]);
        lua::rawseti(state, -2, static_cast<lua::Integer>(i + 1));
    }
    lua::setfield(state, -2, "args");
    lua::pushstring(state, hostHooks(state).backend);
    lua::setfield(state, -2, "backend");
    return 1;
}

} // namespace

void registerNative(lua::State* state, NativeHooks* hooks) {
    cull::setEnabled(true); // a new state (a reload) starts with the default
    // And with no injected finger or pen held (a test's state doesn't reach the next one). What they pressed is let go:
    // when this state's load fails, the old one keeps running, and ImGui's left button mustn't stay down for it.
    if (ImGui::GetCurrentContext()) {
        if (touchMouseFinger) mouseButton(ImGuiMouseSource_TouchScreen, false);
        if (injectedPen.down) mouseButton(ImGuiMouseSource_Pen, false);
    }
    touchMouseFinger.reset();
    injectedPen = {};
    calendar::setAppLocale({});     // nor its date locale
    calendar::injectPreferences(std::nullopt);
    language::setOwnTranslations({}); // nor the texts its language translated
    calendar::languageChanged();
    language::injectSystemLanguages(std::nullopt);
    injectSafeArea(std::nullopt);   // nor its injected safe area
    permissions::clearInjected();   // nor its injected permissions
    featuresNewState();             // nor what the linked features set up for it (injected notifications, dialogs, ...)
    platform::injectClipboard(false); // nor its injected clipboard
    keyboard::inject(std::nullopt); // nor its injected keyboard
    drop::unwantDrops(); // until an element that takes them renders
    lua::pushlightuserdata(state, hooks);
    lua::setfield(state, lua::registryIndex, hooksKey);
    lua::getglobal(state, "package");
    lua::getfield(state, -1, "preload");
    lua::pushcfunction(state, &openNative);
    lua::setfield(state, -2, "imlui.native");
    lua::pop(state, 2);
}

} // namespace imlui::luaui
